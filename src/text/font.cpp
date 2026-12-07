#include "text/font.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/coverage.hpp"
#include "text/memory.hpp"
#include "text/raster.hpp"
#include "text/sdf.hpp"

#include <hb.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// A feature that is off in all of the text.
constexpr hb_feature_t feature_off(std::string_view tag) noexcept {
    return hb_feature_t{
        .tag = HB_TAG(tag[0], tag[1], tag[2], tag[3]),
        .value = 0,
        .start = 0,
        .end = HB_FEATURE_GLOBAL_END,
    };
}

// The features that a browser turns off when letter-spacing is not 0, so
// that the spacing does not split ligatures.
constexpr std::array<hb_feature_t, 5> no_ligatures{
    feature_off("liga"), feature_off("clig"), feature_off("dlig"),
    feature_off("hlig"), feature_off("calt"),
};

// The big-endian int16 at `offset` in the table `tag` of a face, or 0 when
// the table is missing or too short.
std::int32_t read_table_int16(const hb_face_t* face, hb_tag_t tag, std::size_t offset) noexcept {
    hb_blob_t* blob = hb_face_reference_table(face, tag);
    unsigned int length = 0;
    const char* data = hb_blob_get_data(blob, &length);
    std::int32_t value = 0;
    if (data != nullptr && offset + 2 <= length) {
        constexpr unsigned int byte_bits = 8;
        const unsigned int high = static_cast<unsigned char>(data[offset]);
        const unsigned int low = static_cast<unsigned char>(data[offset + 1]);
        value = static_cast<std::int16_t>(static_cast<std::uint16_t>((high << byte_bits) | low));
    }
    hb_blob_destroy(blob);
    return value;
}

} // namespace

std::expected<TextEngine*, Error> TextEngine::create(const HostAllocator& allocator) noexcept {
    prepare_harfbuzz();
    const std::expected<TextEngine*, Error> engine =
        allocator.create<TextEngine>(RKUI_MEMORY_TAG_TEXT, allocator);
    if (!engine) {
        return engine;
    }
    {
        const HarfBuzzMemoryScope scope(allocator);
        (*engine)->buffer_ = hb_buffer_create();
    }
    if (hb_buffer_allocation_successful((*engine)->buffer_) == 0) {
        destroy(*engine);
        return std::unexpected(Error::out_of_memory);
    }
    const std::expected<RasterLibrary*, Error> library = create_raster_library(allocator);
    if (!library) {
        destroy(*engine);
        return std::unexpected(library.error());
    }
    (*engine)->raster_library_ = *library;
    return engine;
}

void TextEngine::destroy(TextEngine* engine) noexcept {
    engine->allocator_.destroy(engine, RKUI_MEMORY_TAG_TEXT);
}

TextEngine::~TextEngine() {
    if (buffer_ != nullptr) {
        const HarfBuzzMemoryScope scope(allocator_);
        hb_buffer_destroy(buffer_);
    }
    if (raster_library_ != nullptr) {
        destroy_raster_library(raster_library_);
    }
}

std::expected<Font*, Error> Font::create(TextEngine& engine,
                                         std::span<const unsigned char> bytes) noexcept {
    // HarfBuzz and FreeType take sizes as int and long.
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return std::unexpected(Error::parse);
    }
    Array<unsigned char> copy(engine.allocator(), RKUI_MEMORY_TAG_TEXT);
    if (const std::expected<void, Error> copied = copy.append(bytes); !copied) {
        return std::unexpected(copied.error());
    }
    const std::expected<Font*, Error> font =
        engine.allocator().create<Font>(RKUI_MEMORY_TAG_TEXT, engine, std::move(copy));
    if (!font) {
        return font;
    }
    if (const std::expected<void, Error> opened = (*font)->open(); !opened) {
        destroy(*font);
        return std::unexpected(opened.error());
    }
    return font;
}

void Font::destroy(Font* font) noexcept {
    font->engine_->allocator().destroy(font, RKUI_MEMORY_TAG_TEXT);
}

Font::~Font() {
    {
        const HarfBuzzMemoryScope scope(engine_->allocator());
        hb_font_destroy(font_);
        hb_face_destroy(face_);
        hb_blob_destroy(blob_);
    }
    if (raster_ != nullptr) {
        destroy_raster_face(raster_);
    }
}

std::expected<void, Error> Font::open() noexcept {
    const std::size_t failures = allocation_failures();
    const auto failure = [failures] noexcept {
        return std::unexpected(allocation_failures() != failures ? Error::out_of_memory
                                                                 : Error::parse);
    };
    const HarfBuzzMemoryScope scope(engine_->allocator());
    // On failure, HarfBuzz gives its empty objects, which are safe to
    // destroy.
    blob_ = hb_blob_create(reinterpret_cast<const char*>(bytes_.data()),
                           static_cast<unsigned int>(bytes_.size()), HB_MEMORY_MODE_READONLY,
                           nullptr, nullptr);
    if (blob_ == hb_blob_get_empty()) {
        return std::unexpected(Error::out_of_memory);
    }
    face_ = hb_face_create(blob_, 0);
    if (face_ == hb_face_get_empty()) {
        return std::unexpected(Error::out_of_memory);
    }
    font_ = hb_font_create(face_);
    if (font_ == hb_font_get_empty()) {
        return std::unexpected(Error::out_of_memory);
    }
    const unsigned int units = hb_face_get_upem(face_);
    hb_font_extents_t extents{};
    if (hb_face_get_glyph_count(face_) == 0 || units == 0 ||
        hb_font_get_h_extents(font_, &extents) == 0) {
        return failure();
    }
    units_per_em_ = static_cast<float>(units);
    // A text input of a browser gets its width from these.
    constexpr hb_tag_t os2_tag = HB_TAG('O', 'S', '/', '2');
    constexpr hb_tag_t head_tag = HB_TAG('h', 'e', 'a', 'd');
    constexpr std::size_t average_offset = 2;
    constexpr std::size_t x_min_offset = 36;
    constexpr std::size_t x_max_offset = 40;
    const std::int32_t average = read_table_int16(face_, os2_tag, average_offset);
    const std::int32_t x_min = read_table_int16(face_, head_tag, x_min_offset);
    const std::int32_t x_max = read_table_int16(face_, head_tag, x_max_offset);
    hb_codepoint_t zero = 0;
    const float zero_advance =
        hb_font_get_nominal_glyph(font_, U'0', &zero) != 0
            ? static_cast<float>(hb_font_get_glyph_h_advance(font_, zero)) / units_per_em_
            : 0.0F;
    metrics_ = FontMetrics{
        .ascent = static_cast<float>(extents.ascender) / units_per_em_,
        .descent = -static_cast<float>(extents.descender) / units_per_em_,
        .line_gap = static_cast<float>(extents.line_gap) / units_per_em_,
        .average_width = average > 0 ? static_cast<float>(average) / units_per_em_ : 0.0F,
        .bounding_width = static_cast<float>(x_max - x_min) / units_per_em_,
        .zero_width = zero_advance,
    };
    const std::expected<RasterFace*, Error> raster =
        create_raster_face(engine_->raster_library(), engine_->allocator(), bytes_.span());
    if (!raster) {
        return allocation_failures() != failures ? std::unexpected(Error::out_of_memory)
                                                 : std::unexpected(raster.error());
    }
    raster_ = *raster;
    // HarfBuzz loads the tables of a font on first use, and keeps an empty
    // table when it has no memory for one. Shape a sample now, so that each
    // table loads here, where a failure stops the load of the font.
    Array<ShapedGlyph> sample(engine_->allocator(), RKUI_MEMORY_TAG_TEXT);
    constexpr std::string_view sample_text = "fi AV";
    if (!shape(sample_text, 0, sample_text.size(), true, sample) ||
        !shape(sample_text, 0, sample_text.size(), false, sample) ||
        allocation_failures() != failures) {
        return std::unexpected(Error::out_of_memory);
    }
    return {};
}

std::uint32_t Font::glyph_of(char32_t character) const noexcept {
    hb_codepoint_t glyph = 0;
    const HarfBuzzMemoryScope scope(engine_->allocator());
    return hb_font_get_nominal_glyph(font_, character, &glyph) != 0 ? glyph : 0;
}

std::expected<void, Error> Font::shape(std::string_view text, std::size_t start, std::size_t length,
                                       bool ligatures, Array<ShapedGlyph>& out) const noexcept {
    if (length == 0) {
        return {};
    }
    const std::size_t failures = allocation_failures();
    const HarfBuzzMemoryScope scope(engine_->allocator());
    hb_buffer_t* buffer = engine_->buffer();
    hb_buffer_clear_contents(buffer);
    hb_buffer_add_utf8(buffer, text.data(), static_cast<int>(text.size()),
                       static_cast<unsigned int>(start), static_cast<int>(length));
    hb_buffer_guess_segment_properties(buffer);
    // Milestone 1 lays out Latin text from left to right only.
    hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
    hb_shape(font_, buffer, ligatures ? nullptr : no_ligatures.data(),
             ligatures ? 0 : static_cast<unsigned int>(no_ligatures.size()));
    if (hb_buffer_allocation_successful(buffer) == 0 || allocation_failures() != failures) {
        return std::unexpected(Error::out_of_memory);
    }
    unsigned int count = 0;
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, nullptr);
    const std::span<const hb_glyph_info_t> info_span(infos, count);
    const std::span<const hb_glyph_position_t> position_span(positions, count);
    if (const std::expected<void, Error> reserved = out.reserve(out.size() + count); !reserved) {
        return reserved;
    }
    for (std::size_t index = 0; index < count; ++index) {
        out.push_back_within_capacity(ShapedGlyph{
            .glyph = info_span[index].codepoint,
            .cluster = info_span[index].cluster,
            .advance = static_cast<float>(position_span[index].x_advance) / units_per_em_,
            .x_offset = static_cast<float>(position_span[index].x_offset) / units_per_em_,
            .y_offset = static_cast<float>(position_span[index].y_offset) / units_per_em_,
        });
    }
    return {};
}

std::expected<GlyphImage, Error> Font::render_sdf(std::uint32_t glyph,
                                                  Array<unsigned char>& pixels) const noexcept {
    const std::size_t failures = allocation_failures();
    Array<OutlineEdge>& edges = engine_->edges();
    edges.clear();
    OutlineSink sink(edges);
    if (const std::expected<void, Error> outlined =
            raster_outline(raster_, glyph, sdf_em_size, false, sink);
        !outlined || allocation_failures() != failures) {
        return std::unexpected(Error::out_of_memory);
    }
    return make_sdf(edges.span(), engine_->crossings(), engine_->distances(), pixels);
}

std::expected<GlyphImage, Error>
Font::render_coverage(std::uint32_t glyph, float em_size, float x_offset, bool hinted,
                      Array<unsigned char>& pixels) const noexcept {
    const std::size_t failures = allocation_failures();
    Array<OutlineEdge>& edges = engine_->edges();
    edges.clear();
    OutlineSink sink(edges);
    if (const std::expected<void, Error> outlined =
            raster_outline(raster_, glyph, em_size, hinted, sink);
        !outlined || allocation_failures() != failures) {
        return std::unexpected(Error::out_of_memory);
    }
    return make_coverage(edges.span(), x_offset, engine_->distances(), pixels);
}

} // namespace rakit::ui
