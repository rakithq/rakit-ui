#include "core/shape_cache.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// FNV-1a over the bytes, then the other parts of the key.
std::uint64_t hash_of(const Font* font, std::string_view text, std::size_t start,
                      std::size_t length, bool ligatures) noexcept {
    constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
    constexpr std::uint64_t prime = 0x100000001B3U;
    std::uint64_t hash = offset_basis;
    const auto mix = [&hash](std::uint64_t value) noexcept { hash = (hash ^ value) * prime; };
    for (const char character : text) {
        mix(static_cast<unsigned char>(character));
    }
    mix(reinterpret_cast<std::uintptr_t>(font));
    mix(start);
    mix(length);
    mix(ligatures ? 1U : 0U);
    return hash;
}

// Mixes the bits of a hash into its low bits, for the place in the table.
std::size_t spread(std::uint64_t hash) noexcept {
    constexpr unsigned shift = 31;
    return static_cast<std::size_t>(hash ^ (hash >> shift));
}

} // namespace

void ShapeCache::start() noexcept {
    limit_ = std::max(minimum_limit, 2 * std::span(generations_)[current_].entries.size());
    roll();
}

void ShapeCache::roll() noexcept {
    current_ = 1 - current_;
    Generation& fresh = std::span(generations_)[current_];
    fresh.entries.clear();
    fresh.text.clear();
    fresh.glyphs.clear();
    for (std::uint32_t& slot : fresh.slots.span()) {
        slot = 0;
    }
}

const ShapeCache::Entry* ShapeCache::find(const Generation& generation,
                                          const Request& request) noexcept {
    if (generation.slots.empty()) {
        return nullptr;
    }
    const std::size_t mask = generation.slots.size() - 1;
    for (std::size_t place = spread(request.hash) & mask; generation.slots[place] != 0;
         place = (place + 1) & mask) {
        const Entry& entry = generation.entries[generation.slots[place] - 1];
        if (entry.hash == request.hash && entry.font == request.font &&
            entry.start == request.start && entry.length == request.length &&
            entry.ligatures == request.ligatures &&
            std::string_view(generation.text.data() + entry.text_offset, entry.text_size) ==
                request.text) {
            return &entry;
        }
    }
    return nullptr;
}

void ShapeCache::keep(const Request& request, std::span<const ShapedGlyph> glyphs) noexcept {
    // A roll in a build keeps the limit of the last full build, so that a long
    // series of builds of changed text does not make the generations larger.
    if (std::span(generations_)[current_].entries.size() >= limit_) {
        roll();
    }
    Generation& generation = std::span(generations_)[current_];
    // At most half of the places are full, so that a search is short.
    if ((generation.entries.size() + 1) * 2 > generation.slots.size()) {
        constexpr std::size_t first_size = 64;
        const std::size_t size =
            generation.slots.empty() ? first_size : generation.slots.size() * 2;
        Array<std::uint32_t> slots(allocator_, RKUI_MEMORY_TAG_TEXT);
        if (!slots.reserve(size)) {
            return;
        }
        for (std::size_t place = 0; place < size; ++place) {
            slots.push_back_within_capacity(0);
        }
        const std::size_t mask = size - 1;
        for (std::uint32_t number = 0; number < generation.entries.size(); ++number) {
            std::size_t place = spread(generation.entries[number].hash) & mask;
            while (slots[place] != 0) {
                place = (place + 1) & mask;
            }
            slots[place] = number + 1;
        }
        generation.slots = std::move(slots);
    }
    if (!generation.entries.reserve_one_more()) {
        return;
    }
    const auto text_offset = static_cast<std::uint32_t>(generation.text.size());
    const auto first_glyph = static_cast<std::uint32_t>(generation.glyphs.size());
    if (!generation.text.append(std::span<const char>(request.text.data(), request.text.size()))) {
        return;
    }
    if (!generation.glyphs.append(glyphs)) {
        generation.text.truncate(text_offset);
        return;
    }
    generation.entries.push_back_within_capacity(Entry{
        .hash = request.hash,
        .font = request.font,
        .text_offset = text_offset,
        .text_size = static_cast<std::uint32_t>(request.text.size()),
        .start = static_cast<std::uint32_t>(request.start),
        .length = static_cast<std::uint32_t>(request.length),
        .first_glyph = first_glyph,
        .glyph_count = static_cast<std::uint32_t>(glyphs.size()),
        .ligatures = request.ligatures,
    });
    const std::size_t mask = generation.slots.size() - 1;
    std::size_t place = spread(request.hash) & mask;
    while (generation.slots[place] != 0) {
        place = (place + 1) & mask;
    }
    generation.slots[place] = static_cast<std::uint32_t>(generation.entries.size());
}

std::expected<void, Error> ShapeCache::shape(const Font& font, std::string_view text,
                                             std::size_t start, std::size_t length, bool ligatures,
                                             Array<ShapedGlyph>& out) noexcept {
    const Request request{
        .hash = hash_of(&font, text, start, length, ligatures),
        .font = &font,
        .text = text,
        .start = start,
        .length = length,
        .ligatures = ligatures,
    };
    const Generation& fresh = std::span(generations_)[current_];
    if (const Entry* entry = find(fresh, request); entry != nullptr) {
        return out.append(fresh.glyphs.span().subspan(entry->first_glyph, entry->glyph_count));
    }
    const std::size_t first = out.size();
    const Generation& old = std::span(generations_)[1 - current_];
    if (const Entry* entry = find(old, request); entry != nullptr) {
        if (const std::expected<void, Error> appended =
                out.append(old.glyphs.span().subspan(entry->first_glyph, entry->glyph_count));
            !appended) {
            return appended;
        }
        // From `out`: keep() can start a new generation, which clears the
        // old one.
        keep(request, out.span().subspan(first));
        return {};
    }
    if (const std::expected<void, Error> shaped = font.shape(text, start, length, ligatures, out);
        !shaped) {
        return shaped;
    }
    keep(request, out.span().subspan(first));
    return {};
}

} // namespace rakit::ui
