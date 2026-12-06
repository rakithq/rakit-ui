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

// The place of the SDF image of a glyph in the atlas.
struct AtlasGlyph {
    // The atlas page, or 0 for a glyph with no image, such as a space, or
    // one that the atlas cannot hold.
    std::uint64_t texture;
    // The rectangle of the image in the page, in px.
    std::uint32_t x;
    std::uint32_t y;
    std::uint32_t width;
    std::uint32_t height;
    // The place of the image from the origin of the glyph at sdf_em_size, as
    // in GlyphImage.
    std::int32_t left;
    std::int32_t top;
};

// The size of each square page of the atlas, in px.
constexpr std::uint32_t atlas_page_size = 1024;

// The SDF images of glyphs in R8 textures of the host. Each glyph gets its
// image once, at its first use, and keeps its place until the atlas is
// destroyed or its font goes. A page is full when its rows of glyphs reach
// its bottom; then the atlas makes a new page.
class GlyphAtlas {
  public:
    // `page_size` is the size of each page; tests use small pages.
    GlyphAtlas(const HostAllocator& allocator, const rkui_texture_interface& textures,
               std::uint32_t page_size = atlas_page_size) noexcept
        : allocator_(allocator), textures_(textures), page_size_(page_size),
          pages_(allocator, RKUI_MEMORY_TAG_TEXT), table_(allocator, RKUI_MEMORY_TAG_TEXT),
          pixels_(allocator, RKUI_MEMORY_TAG_TEXT) {}
    ~GlyphAtlas();
    GlyphAtlas(const GlyphAtlas&) = delete;
    GlyphAtlas& operator=(const GlyphAtlas&) = delete;
    GlyphAtlas(GlyphAtlas&&) = delete;
    GlyphAtlas& operator=(GlyphAtlas&&) = delete;

    // Gives the place of a glyph of a font, and makes its image and sends it
    // to a page on first use. Gives Error::out_of_memory when the host has
    // no memory. When the host cannot make a page, the glyph has texture 0.
    std::expected<AtlasGlyph, Error> find(const Font& font, std::uint32_t glyph) noexcept;

    // Forgets the glyphs of a font that goes. Their places in the pages stay
    // used until no glyph is left: then the atlas uses its pages again from
    // the start.
    void forget(const Font& font) noexcept;

    [[nodiscard]] std::uint32_t page_size() const noexcept { return page_size_; }
    // The pages that the atlas made, for tests.
    [[nodiscard]] std::size_t page_count() const noexcept { return pages_.size(); }

  private:
    struct Page {
        std::uint64_t texture;
        // The current row of glyphs: its top, its height and the left side
        // of its free part.
        std::uint32_t row_y;
        std::uint32_t row_height;
        std::uint32_t row_x;

        // Makes the page empty: the next image goes to its top left.
        void clear() noexcept {
            row_y = 0;
            row_height = 0;
            row_x = 0;
        }
    };

    struct Entry {
        // Null for a free entry.
        const Font* font;
        std::uint32_t glyph;
        AtlasGlyph place;
    };

    // The place of an image in a page.
    struct Spot {
        // False when the host cannot make a page.
        bool found;
        std::uint64_t texture;
        std::uint32_t x;
        std::uint32_t y;
    };

    [[nodiscard]] std::size_t slot_of(const Font* font, std::uint32_t glyph) const noexcept;
    std::expected<void, Error> grow() noexcept;
    // Finds room for an image in the current page or the pages after it, and
    // makes a new page when no page has room.
    std::expected<Spot, Error> place(std::uint32_t width, std::uint32_t height) noexcept;

    HostAllocator allocator_;
    rkui_texture_interface textures_;
    std::uint32_t page_size_;
    Array<Page> pages_;
    // The page that gets the next images. The pages before it are full.
    std::size_t current_ = 0;
    // An open address table of the glyphs, with a capacity that is a power
    // of two.
    Array<Entry> table_;
    std::size_t count_ = 0;
    Array<unsigned char> pixels_;
    // True when the host could not make a page: the atlas tries no more.
    bool no_pages_ = false;
};

} // namespace rakit::ui
