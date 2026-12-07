#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/sdf.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

// HarfBuzz types, so that this header does not need hb.h.
struct hb_blob_t;
struct hb_face_t;
struct hb_font_t;
struct hb_buffer_t;

namespace rakit::ui {

// The vertical metrics of a font, in em: multiply by the font size for px.
// The descent is positive below the baseline.
struct FontMetrics {
    float ascent;
    float descent;
    float line_gap;
    // The average width of a character (xAvgCharWidth of the OS/2 table),
    // or 0 when the font has no valid one.
    float average_width;
    // The width of the bounding box of all glyphs (the head table).
    float bounding_width;
    // The advance of the digit zero, or 0 when the font has none.
    float zero_width;
};

// One glyph of shaped text.
struct ShapedGlyph {
    std::uint32_t glyph;
    // The byte offset in the text of the first character of the cluster of
    // the glyph.
    std::uint32_t cluster;
    // In em: multiply by the font size for px.
    float advance;
    float x_offset;
    float y_offset;
};

class TextEngine;
// The data of the code that reads glyph outlines, FreeType or stb_truetype
// (src/text/raster.hpp).
struct RasterLibrary;
struct RasterFace;

// One face of a TTF or OTF file, with its own copy of the file.
class Font {
  public:
    // Makes a font from the bytes of a file. Gives Error::parse when the
    // bytes are not a font that the library can use, and
    // Error::out_of_memory when the host has no memory.
    static std::expected<Font*, Error> create(TextEngine& engine,
                                              std::span<const unsigned char> bytes) noexcept;
    static void destroy(Font* font) noexcept;

    Font(TextEngine& engine, Array<unsigned char> bytes) noexcept
        : engine_(&engine), bytes_(std::move(bytes)) {}
    ~Font();
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;
    Font(Font&&) = delete;
    Font& operator=(Font&&) = delete;

    [[nodiscard]] const FontMetrics& metrics() const noexcept { return metrics_; }

    // The glyph of a character, or 0 (.notdef) when the font has none.
    [[nodiscard]] std::uint32_t glyph_of(char32_t character) const noexcept;

    // Shapes `length` bytes of UTF-8 `text` from `start`. The text around
    // the range is context for the shaping. Appends the glyphs to `out` in
    // visual order (left to right). With `ligatures` false, the font does not
    // join letters, as a browser does with letter-spacing. Gives
    // Error::out_of_memory when the host has no memory.
    std::expected<void, Error> shape(std::string_view text, std::size_t start, std::size_t length,
                                     bool ligatures, Array<ShapedGlyph>& out) const noexcept;

    // Makes the SDF image of `glyph` in `pixels`. A glyph with no outline,
    // such as a space, gives an empty image. Gives Error::out_of_memory when
    // the host has no memory.
    std::expected<GlyphImage, Error> render_sdf(std::uint32_t glyph,
                                                Array<unsigned char>& pixels) const noexcept;

    // Makes the coverage image of `glyph` at `em_size` px per em in
    // `pixels` (src/text/coverage.hpp), moved right by `x_offset` px, from 0
    // to 1. With `hinted`, FreeType gives light hinting. A glyph with no
    // outline gives an empty image. Gives Error::out_of_memory when the host
    // has no memory.
    std::expected<GlyphImage, Error> render_coverage(std::uint32_t glyph, float em_size,
                                                     float x_offset, bool hinted,
                                                     Array<unsigned char>& pixels) const noexcept;

  private:
    std::expected<void, Error> open() noexcept;

    TextEngine* engine_;
    Array<unsigned char> bytes_;
    hb_blob_t* blob_ = nullptr;
    hb_face_t* face_ = nullptr;
    hb_font_t* font_ = nullptr;
    RasterFace* raster_ = nullptr;
    float units_per_em_ = 1.0F;
    FontMetrics metrics_{.ascent = 0.0F,
                         .descent = 0.0F,
                         .line_gap = 0.0F,
                         .average_width = 0.0F,
                         .bounding_width = 0.0F,
                         .zero_width = 0.0F};
};

// The shared parts of the text code for one context: the memory, the glyph
// image library and a shaping buffer.
class TextEngine {
  public:
    static std::expected<TextEngine*, Error> create(const HostAllocator& allocator) noexcept;
    static void destroy(TextEngine* engine) noexcept;

    explicit TextEngine(const HostAllocator& allocator) noexcept
        : allocator_(allocator), edges_(allocator, RKUI_MEMORY_TAG_TEXT),
          crossings_(allocator, RKUI_MEMORY_TAG_TEXT), distances_(allocator, RKUI_MEMORY_TAG_TEXT) {
    }
    ~TextEngine();
    TextEngine(const TextEngine&) = delete;
    TextEngine& operator=(const TextEngine&) = delete;
    TextEngine(TextEngine&&) = delete;
    TextEngine& operator=(TextEngine&&) = delete;

    [[nodiscard]] const HostAllocator& allocator() const noexcept { return allocator_; }
    [[nodiscard]] hb_buffer_t* buffer() const noexcept { return buffer_; }
    [[nodiscard]] RasterLibrary* raster_library() const noexcept { return raster_library_; }
    // Buffers for the glyph images: the edges of an outline, the crossings
    // of a row, and the distances of the pixels of an SDF image or the
    // cells of a coverage image.
    [[nodiscard]] Array<OutlineEdge>& edges() noexcept { return edges_; }
    [[nodiscard]] Array<EdgeCrossing>& crossings() noexcept { return crossings_; }
    [[nodiscard]] Array<float>& distances() noexcept { return distances_; }

  private:
    HostAllocator allocator_;
    hb_buffer_t* buffer_ = nullptr;
    RasterLibrary* raster_library_ = nullptr;
    Array<OutlineEdge> edges_;
    Array<EdgeCrossing> crossings_;
    Array<float> distances_;
};

} // namespace rakit::ui
