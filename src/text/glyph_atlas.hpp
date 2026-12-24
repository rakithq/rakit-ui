#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>

namespace rakit::ui {

class Font;

// The number of subpixel x places of a coverage image: its origin can be 0,
// 1/4, 2/4 or 3/4 px right of a whole px.
constexpr std::uint32_t subpixel_steps = 4;

// The kind of image of a glyph in the atlas.
struct GlyphForm {
    // The units of `size` in one px.
    static constexpr float size_units = 64.0F;

    // The em size of a coverage image in 1/64 px, or 0 for the SDF image at
    // sdf_em_size.
    std::uint32_t size = 0;
    // The subpixel x place of a coverage image, from 0 to
    // subpixel_steps - 1: the image moves right by step / subpixel_steps px.
    std::uint32_t step = 0;
    // The standard deviation of the Gaussian blur of a coverage image, in
    // 1/blur_units px, or 0 for no blur. Text shadows use it.
    std::uint32_t blur = 0;

    // The units of `blur` in one px.
    static constexpr float blur_units = 16.0F;

    [[nodiscard]] bool is_sdf() const noexcept { return size == 0; }
    // The em size of a coverage image in px.
    [[nodiscard]] float em_size() const noexcept { return static_cast<float>(size) / size_units; }
    // The x offset of a coverage image in px, from 0 to 1.
    [[nodiscard]] float x_offset() const noexcept {
        return static_cast<float>(step) / static_cast<float>(subpixel_steps);
    }
};

// The place of the image of a glyph in the atlas.
struct AtlasGlyph {
    // The atlas page, or 0 for a glyph with no image, such as a space, or
    // one that the atlas cannot hold.
    std::uint64_t texture;
    // The rectangle of the image in the page, in px.
    std::uint32_t x;
    std::uint32_t y;
    std::uint32_t width;
    std::uint32_t height;
    // The place of the image from the origin of the glyph, in px of the
    // image, as in GlyphImage.
    std::int32_t left;
    std::int32_t top;
};

// The size of each square page of the atlas, in px.
constexpr std::uint32_t atlas_page_size = 1024;
// The most pages of the atlas: 8 MB at 1024 px. Text in many sizes, for
// example text sized in vw while a window changes its width, makes new
// images at each size.
constexpr std::size_t max_atlas_pages = 8;

// The SDF and coverage images of glyphs in R8 textures of the host. Each
// glyph gets an image for each form once, at its first use, and keeps its
// place until the atlas is destroyed, its font goes or the atlas is cleared.
// A page has coverage images in rows from its top down, and SDF images in rows
// from its bottom up, because an SDF image must be far from a coverage image
// (see zone_gap in the .cpp file). A page is full when its rows meet; then the
// atlas makes a new page, up to its budget of pages. When an image does not fit in
// the budget, the atlas is full: the glyph gets no image this time, and the
// owner clears the atlas before its next draw list.
class GlyphAtlas {
  public:
    // `page_size` is the size of each page and `max_pages` the budget of
    // pages; tests use small values.
    GlyphAtlas(const HostAllocator& allocator, const rkui_texture_interface& textures,
               std::uint32_t page_size = atlas_page_size,
               std::size_t max_pages = max_atlas_pages) noexcept
        : allocator_(allocator), textures_(textures), page_size_(page_size), max_pages_(max_pages),
          pages_(allocator, RKUI_MEMORY_TAG_TEXT), table_(allocator, RKUI_MEMORY_TAG_TEXT),
          pixels_(allocator, RKUI_MEMORY_TAG_TEXT), blur_work_(allocator, RKUI_MEMORY_TAG_TEXT) {}
    ~GlyphAtlas();
    GlyphAtlas(const GlyphAtlas&) = delete;
    GlyphAtlas& operator=(const GlyphAtlas&) = delete;
    GlyphAtlas(GlyphAtlas&&) = delete;
    GlyphAtlas& operator=(GlyphAtlas&&) = delete;

    // Gives the place of the image of a glyph of a font in a form, and makes
    // the image and sends it to a page on first use. A coverage image has
    // light hinting with FreeType. Gives Error::out_of_memory when the host
    // has no memory. When the host cannot make a page, the glyph has
    // texture 0.
    std::expected<AtlasGlyph, Error> find(const Font& font, std::uint32_t glyph,
                                          GlyphForm form = {}) noexcept;

    // Forgets the glyphs of a font that goes. Their places in the pages stay
    // used until no glyph is left: then the atlas uses its pages again from
    // the start.
    void forget(const Font& font) noexcept;

    // Forgets all glyphs and uses the pages again from the start. The pages
    // stay.
    void clear() noexcept;
    // True when an image did not fit in the budget of pages after the last
    // clear.
    [[nodiscard]] bool full() const noexcept { return full_; }

    [[nodiscard]] std::uint32_t page_size() const noexcept { return page_size_; }
    // The pages that the atlas made, for tests.
    [[nodiscard]] std::size_t page_count() const noexcept { return pages_.size(); }

  private:
    // The rows of images of one kind in a page. All y values are distances
    // from the edge of the page where the first row starts.
    struct Zone {
        // The current row: its start, its height and the left side of its
        // free part.
        std::uint32_t row_y = 0;
        std::uint32_t row_height = 0;
        std::uint32_t row_x = 0;

        // The end of the last row, or 0 when the zone has no images.
        [[nodiscard]] std::uint32_t end() const noexcept { return row_y + row_height; }
    };

    struct Page {
        std::uint64_t texture = 0;
        Zone coverage{};
        Zone sdf{};
        // True when the glyphs of the page are gone, but their pixels are
        // still in the texture.
        bool old_pixels = false;
    };

    struct Entry {
        // Null for a free entry.
        const Font* font = nullptr;
        std::uint32_t glyph = 0;
        GlyphForm form;
        AtlasGlyph place{};
    };

    // The place of an image in a page.
    struct Spot {
        // False when there is no room for the image.
        bool found;
        std::uint64_t texture;
        std::uint32_t x;
        std::uint32_t y;
    };

    [[nodiscard]] std::size_t slot_of(const Font* font, std::uint32_t glyph,
                                      GlyphForm form) const noexcept;
    std::expected<void, Error> grow() noexcept;
    // Finds room for an image in the current page or the pages after it, and
    // makes a new page when no page has room.
    std::expected<Spot, Error> place(std::uint32_t width, std::uint32_t height, bool sdf) noexcept;
    // Finds room for an image in `page`.
    [[nodiscard]] Spot place_in(Page& page, std::uint32_t width, std::uint32_t height,
                                bool sdf) const noexcept;
    // Makes a page empty: all its pixels are 0 again.
    void erase(Page& page) const noexcept;
    // Sets `height` rows of a texture from row `top` to 0.
    void erase_rows(std::uint64_t texture, std::uint32_t top, std::uint32_t height) const noexcept;

    HostAllocator allocator_;
    rkui_texture_interface textures_;
    std::uint32_t page_size_;
    std::size_t max_pages_;
    Array<Page> pages_;
    // The page that gets the next images. The pages before it are full.
    std::size_t current_ = 0;
    // An open address table of the glyphs, with a capacity that is a power
    // of two.
    Array<Entry> table_;
    std::size_t count_ = 0;
    Array<unsigned char> pixels_;
    // The work buffer of blurred images.
    Array<float> blur_work_;
    // True when the host could not make a page: the atlas tries no more.
    bool no_pages_ = false;
    bool full_ = false;
};

} // namespace rakit::ui
