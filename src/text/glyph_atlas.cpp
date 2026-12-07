#include "text/glyph_atlas.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "rakit_ui.h"
#include "text/coverage.hpp"
#include "text/font.hpp"
#include "text/sdf.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>

namespace rakit::ui {
namespace {

// The empty px between two images, so that linear filtering of one image
// never reads the next one.
constexpr std::uint32_t gap = 1;
constexpr std::size_t first_table_capacity = 64;

} // namespace

GlyphAtlas::~GlyphAtlas() {
    for (const Page& page : pages_.span()) {
        textures_.destroy(textures_.user_data, page.texture);
    }
}

std::size_t GlyphAtlas::slot_of(const Font* font, std::uint32_t glyph,
                                GlyphForm form) const noexcept {
    // Mixes the address of the font, the glyph and the form (Fibonacci
    // hashing).
    constexpr std::uint64_t multiplier = 0x9E3779B97F4A7C15U;
    constexpr unsigned address_shift = 4;
    constexpr unsigned half_shift = 32;
    constexpr unsigned size_shift = 2;
    const std::uint64_t key =
        (static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(font)) >> address_shift) ^
        (std::uint64_t{glyph} << half_shift) ^
        (((std::uint64_t{form.size} << size_shift) | form.step) * multiplier) ^
        (std::uint64_t{form.blur} << half_shift >> size_shift);
    return static_cast<std::size_t>((key * multiplier) >> half_shift) & (table_.size() - 1);
}

std::expected<void, Error> GlyphAtlas::grow() noexcept {
    const std::size_t capacity = table_.empty() ? first_table_capacity : table_.size() * 2;
    Array<Entry> old = std::move(table_);
    table_ = Array<Entry>(allocator_, RKUI_MEMORY_TAG_TEXT);
    if (const std::expected<void, Error> reserved = table_.reserve(capacity); !reserved) {
        table_ = std::move(old);
        return reserved;
    }
    for (std::size_t index = 0; index < capacity; ++index) {
        table_.push_back_within_capacity(
            Entry{.font = nullptr, .glyph = 0, .form = GlyphForm(), .place = AtlasGlyph()});
    }
    for (const Entry& entry : old.span()) {
        if (entry.font == nullptr) {
            continue;
        }
        std::size_t slot = slot_of(entry.font, entry.glyph, entry.form);
        while (table_[slot].font != nullptr) {
            slot = (slot + 1) & (table_.size() - 1);
        }
        table_[slot] = entry;
    }
    return {};
}

std::expected<GlyphAtlas::Spot, Error> GlyphAtlas::place(std::uint32_t width,
                                                         std::uint32_t height) noexcept {
    while (current_ < pages_.size()) {
        Page& page = pages_[current_];
        if (page.row_x + width > page_size_) {
            // A new row under the current one.
            page.row_y += page.row_height + gap;
            page.row_x = 0;
            page.row_height = 0;
        }
        if (page.row_y + height <= page_size_) {
            const Spot spot{
                .found = true,
                .texture = page.texture,
                .x = page.row_x,
                .y = page.row_y,
            };
            page.row_x += width + gap;
            page.row_height = page.row_height > height ? page.row_height : height;
            return spot;
        }
        // A page after the current one holds no glyphs: it is empty again.
        if (++current_ < pages_.size()) {
            pages_[current_].clear();
        }
    }
    const Spot none{.found = false, .texture = 0, .x = 0, .y = 0};
    if (no_pages_) {
        return none;
    }
    if (pages_.size() >= max_pages_) {
        full_ = true;
        return none;
    }
    if (const std::expected<void, Error> reserved = pages_.reserve_one_more(); !reserved) {
        return std::unexpected(reserved.error());
    }
    std::uint64_t texture = 0;
    if (textures_.create(textures_.user_data, page_size_, page_size_, RKUI_TEXTURE_FORMAT_R8,
                         &texture) != RKUI_OK ||
        texture == 0) {
        no_pages_ = true;
        return none;
    }
    pages_.push_back_within_capacity(
        Page{.texture = texture, .row_y = 0, .row_height = height, .row_x = width + gap});
    current_ = pages_.size() - 1;
    return Spot{.found = true, .texture = texture, .x = 0, .y = 0};
}

std::expected<AtlasGlyph, Error> GlyphAtlas::find(const Font& font, std::uint32_t glyph,
                                                  GlyphForm form) noexcept {
    // The table keeps at most half of its entries used.
    if ((count_ + 1) * 2 > table_.size()) {
        if (const std::expected<void, Error> grown = grow(); !grown) {
            return std::unexpected(grown.error());
        }
    }
    std::size_t slot = slot_of(&font, glyph, form);
    while (table_[slot].font != nullptr) {
        const Entry& entry = table_[slot];
        if (entry.font == &font && entry.glyph == glyph && entry.form.size == form.size &&
            entry.form.step == form.step && entry.form.blur == form.blur) {
            return entry.place;
        }
        slot = (slot + 1) & (table_.size() - 1);
    }
    std::expected<GlyphImage, Error> image =
        form.is_sdf() ? font.render_sdf(glyph, pixels_)
                      : font.render_coverage(glyph, form.em_size(), form.x_offset(), true, pixels_);
    if (image && form.blur != 0 && !form.is_sdf()) {
        image = blur_coverage(*image, static_cast<float>(form.blur) / GlyphForm::blur_units,
                              blur_work_, pixels_);
    }
    if (!image) {
        return std::unexpected(image.error());
    }
    AtlasGlyph result{
        .texture = 0,
        .x = 0,
        .y = 0,
        .width = image->width,
        .height = image->height,
        .left = image->left,
        .top = image->top,
    };
    if (image->width != 0 && image->width <= page_size_ && image->height <= page_size_) {
        const std::expected<Spot, Error> spot = place(image->width, image->height);
        if (!spot) {
            return std::unexpected(spot.error());
        }
        if (!spot->found && full_) {
            // The glyph gets an image after the next clear: do not keep this.
            return result;
        }
        if (spot->found) {
            result.texture = spot->texture;
            result.x = spot->x;
            result.y = spot->y;
            textures_.update(textures_.user_data, result.texture, result.x, result.y, image->width,
                             image->height, pixels_.data(), image->width);
        }
    }
    table_[slot] = Entry{.font = &font, .glyph = glyph, .form = form, .place = result};
    ++count_;
    return result;
}

void GlyphAtlas::clear() noexcept {
    for (Entry& entry : table_.span()) {
        entry.font = nullptr;
    }
    count_ = 0;
    current_ = 0;
    if (!pages_.empty()) {
        pages_[0].clear();
    }
    full_ = false;
}

void GlyphAtlas::forget(const Font& font) noexcept {
    bool found = false;
    for (Entry& entry : table_.span()) {
        if (entry.font == &font) {
            entry.font = nullptr;
            --count_;
            found = true;
        }
    }
    if (!found) {
        return;
    }
    if (count_ == 0) {
        clear();
        return;
    }
    // Put the other entries again, so that no free entry breaks a chain of
    // the open address table.
    for (std::size_t index = 0; index < table_.size(); ++index) {
        const Entry entry = table_[index];
        if (entry.font == nullptr) {
            continue;
        }
        table_[index].font = nullptr;
        std::size_t slot = slot_of(entry.font, entry.glyph, entry.form);
        while (table_[slot].font != nullptr) {
            slot = (slot + 1) & (table_.size() - 1);
        }
        table_[slot] = entry;
    }
}

} // namespace rakit::ui
