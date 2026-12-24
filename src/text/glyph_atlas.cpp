#include "text/glyph_atlas.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "rakit_ui.h"
#include "text/coverage.hpp"
#include "text/font.hpp"
#include "text/sdf.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>

namespace rakit::ui {
namespace {

// The empty px between two coverage images, so that linear filtering of one
// image never reads the next one.
constexpr std::uint32_t coverage_gap = 1;
// The SDF shader compares pixels of the screen that are next to each other, so
// at the edge of a glyph it also reads the texture one screen pixel outside of
// the image. That is sdf_em_size / size px of the page: 1.5 px for text of 32
// device px, and 12 px for text of 4 device px. Text can be that small under a
// scale, or when the host turns coverage images off. Smaller text is not
// readable, so the gaps are large enough for 4 device px.
//
// The values of an SDF image are low near its edge, because the glyph is
// sdf_spread px away. So the shader can read a part of the next SDF image, and
// the gap between two SDF images is smaller than 12 px.
constexpr std::uint32_t sdf_gap = 8;
// A coverage image can have its full value at its edge, and the SDF shader
// would draw a part of it as a dot. So the gap between the SDF images and the
// coverage images of a page is 12 px, and 1 px for linear filtering.
constexpr std::uint32_t zone_gap = 13;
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

void GlyphAtlas::erase_rows(std::uint64_t texture, std::uint32_t top,
                            std::uint32_t height) const noexcept {
    // Small blocks from the stack: they need no memory of the host, so this
    // cannot fail.
    constexpr std::uint32_t block_size = 64;
    constexpr std::array<unsigned char, std::size_t{block_size} * block_size> zeros{};
    for (std::uint32_t row = 0; row < height; row += block_size) {
        for (std::uint32_t column = 0; column < page_size_; column += block_size) {
            textures_.update(textures_.user_data, texture, column, top + row,
                             std::min(block_size, page_size_ - column),
                             std::min(block_size, height - row), zeros.data(), block_size);
        }
    }
}

void GlyphAtlas::erase(Page& page) const noexcept {
    erase_rows(page.texture, 0, page.coverage.end());
    erase_rows(page.texture, page_size_ - page.sdf.end(), page.sdf.end());
    page = Page{.texture = page.texture};
}

GlyphAtlas::Spot GlyphAtlas::place_in(Page& page, std::uint32_t width, std::uint32_t height,
                                      bool sdf) const noexcept {
    Zone& zone = sdf ? page.sdf : page.coverage;
    const Zone& other = sdf ? page.coverage : page.sdf;
    const std::uint32_t gap = sdf ? sdf_gap : coverage_gap;
    Zone next = zone;
    if (next.row_x + width > page_size_) {
        // A new row after the current one.
        next = Zone{.row_y = zone.end() + gap, .row_height = 0, .row_x = 0};
    }
    const std::uint32_t other_part = other.end() == 0 ? 0 : other.end() + zone_gap;
    if (next.row_y + height + other_part > page_size_) {
        return Spot{.found = false, .texture = 0, .x = 0, .y = 0};
    }
    const Spot spot{
        .found = true,
        .texture = page.texture,
        .x = next.row_x,
        .y = sdf ? page_size_ - next.row_y - height : next.row_y,
    };
    next.row_x += width + gap;
    next.row_height = std::max(next.row_height, height);
    zone = next;
    return spot;
}

std::expected<GlyphAtlas::Spot, Error> GlyphAtlas::place(std::uint32_t width, std::uint32_t height,
                                                         bool sdf) noexcept {
    for (; current_ < pages_.size(); ++current_) {
        Page& page = pages_[current_];
        if (page.old_pixels) {
            erase(page);
        }
        if (const Spot spot = place_in(page, width, height, sdf); spot.found) {
            return spot;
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
    pages_.push_back_within_capacity(Page{.texture = texture});
    current_ = pages_.size() - 1;
    return place_in(pages_[current_], width, height, sdf);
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
        const std::expected<Spot, Error> spot = place(image->width, image->height, form.is_sdf());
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
    // The library updates textures only in rkui_update, and a document can go
    // at other times: place() removes the old pixels when it uses a page again.
    for (Page& page : pages_.span()) {
        page.old_pixels = true;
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
