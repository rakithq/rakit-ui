#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// Keeps the shaped glyphs of the text of the inline content, so that a new
// build of the inline content shapes only text that changed: shaping with
// HarfBuzz is the slowest step of a build.
//
// The cache has two generations: the shapes of the build now, and of the
// build before it. A shape found in the old generation moves to the new
// one, and start() drops the shapes that the last build did not use. So the
// cache holds the shapes of at most two builds.
class ShapeCache {
  public:
    explicit ShapeCache(const HostAllocator& allocator) noexcept
        : generations_{{Generation(allocator), Generation(allocator)}}, allocator_(allocator) {}

    // Starts a new build. A build that keeps the generation (it shapes only
    // changed text) can call shape() many times: when the new generation
    // gets too large, shape() starts a new one by itself.
    void start() noexcept;

    // Appends the glyphs of `length` bytes of `text` from `start`, as
    // Font::shape() gives them, to `out`: from the cache, or from the font.
    // The cache keys on all of `text`, because the text around the range is
    // context for the shaping. Gives Error::out_of_memory when the host has
    // no memory.
    std::expected<void, Error> shape(const Font& font, std::string_view text, std::size_t start,
                                     std::size_t length, bool ligatures,
                                     Array<ShapedGlyph>& out) noexcept;

  private:
    struct Entry {
        std::uint64_t hash;
        const Font* font;
        std::uint32_t text_offset;
        std::uint32_t text_size;
        std::uint32_t start;
        std::uint32_t length;
        std::uint32_t first_glyph;
        std::uint32_t glyph_count;
        bool ligatures;
    };

    struct Generation {
        explicit Generation(const HostAllocator& allocator) noexcept
            : slots(allocator, RKUI_MEMORY_TAG_TEXT), entries(allocator, RKUI_MEMORY_TAG_TEXT),
              text(allocator, RKUI_MEMORY_TAG_TEXT), glyphs(allocator, RKUI_MEMORY_TAG_TEXT) {}

        // An open-addressing table of indices into `entries` plus 1, or 0.
        // Its size is 0 or a power of two.
        Array<std::uint32_t> slots;
        Array<Entry> entries;
        Array<char> text;
        Array<ShapedGlyph> glyphs;
    };

    // The key of a shape request.
    struct Request {
        std::uint64_t hash;
        const Font* font;
        std::string_view text;
        std::size_t start;
        std::size_t length;
        bool ligatures;
    };

    // The entry of `generation` for the request, or null.
    [[nodiscard]] static const Entry* find(const Generation& generation,
                                           const Request& request) noexcept;
    // Makes the new generation the old one, and starts an empty new one.
    void roll() noexcept;
    // Adds the glyphs to the new generation under the request. Without
    // memory, it keeps nothing: the shape is still right, and a later build
    // shapes the text again.
    void keep(const Request& request, std::span<const ShapedGlyph> glyphs) noexcept;

    // The new generation is generations_[current_].
    std::array<Generation, 2> generations_;
    std::size_t current_ = 0;
    // The size of the new generation that starts a newer one: twice the
    // size of the generation before the last start(), at least. A roll in a
    // build keeps it.
    std::size_t limit_ = minimum_limit;
    static constexpr std::size_t minimum_limit = 1024;
    HostAllocator allocator_;
};

} // namespace rakit::ui
