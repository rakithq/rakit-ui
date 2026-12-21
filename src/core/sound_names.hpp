#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// Why SoundNames::add() did not add a name.
enum class SoundNameFailure : std::uint8_t {
    out_of_memory,
    // The name does not fit in the max_bytes of text of the table.
    full,
};

// The sound names of the -rk-sound-* properties of one cascade: a copy of
// each different name, once. A style keeps the number of its name (see
// Style::sounds), so that a style stays small and the names do not depend on
// the life of the style sheets.
class SoundNames {
  public:
    // The limit of the text of one table. A number must fit in 16 bits, and 0
    // means no sound: 64 KiB hold at most 256 names of one byte and 32640
    // names of two bytes, so the numbers fit.
    static constexpr std::size_t max_bytes = 65536;

    explicit SoundNames(const HostAllocator& allocator) noexcept
        : allocator_(allocator), text_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          names_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          places_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Gives the number of `name` (1 or more), and adds a copy of the name
    // when the table does not have it. `name` is not empty.
    std::expected<std::uint16_t, SoundNameFailure> add(std::string_view name) noexcept {
        if (!places_.empty()) {
            if (const std::uint16_t found = places_[find(name)]; found != 0) {
                return found;
            }
        }
        if (name.size() > max_bytes - text_.size()) {
            return std::unexpected(SoundNameFailure::full);
        }
        // At most half of the places are full, so that a search is short.
        if ((names_.size() + 1) * 2 > places_.size()) {
            if (const std::expected<void, Error> grown = grow(); !grown) {
                return std::unexpected(SoundNameFailure::out_of_memory);
            }
        }
        if (!names_.reserve_one_more() || !text_.append(std::span(name.data(), name.size()))) {
            return std::unexpected(SoundNameFailure::out_of_memory);
        }
        names_.push_back_within_capacity(Entry{
            .first = static_cast<std::uint32_t>(text_.size() - name.size()),
            .size = static_cast<std::uint32_t>(name.size()),
        });
        const auto number = static_cast<std::uint16_t>(names_.size());
        places_[find(name)] = number;
        return number;
    }

    // The name with the number `number` from add(). Valid until the next
    // add().
    [[nodiscard]] std::string_view name(std::uint16_t number) const noexcept {
        const Entry& entry = names_[number - 1U];
        return {text_.data() + entry.first, entry.size};
    }

    [[nodiscard]] std::size_t size() const noexcept { return names_.size(); }

  private:
    struct Entry {
        std::uint32_t first;
        std::uint32_t size;
    };

    // FNV-1a, then the end of SplitMix64, so that names that differ only at
    // the end do not start at near places.
    static std::size_t hash(std::string_view name) noexcept {
        constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
        constexpr std::uint64_t prime = 0x100000001B3U;
        std::uint64_t key = offset_basis;
        for (const char character : name) {
            key = (key ^ static_cast<unsigned char>(character)) * prime;
        }
        constexpr std::uint64_t first = 0xBF58476D1CE4E5B9U;
        constexpr std::uint64_t second = 0x94D049BB133111EBU;
        constexpr unsigned shift_one = 30;
        constexpr unsigned shift_two = 27;
        constexpr unsigned shift_three = 31;
        key = (key ^ (key >> shift_one)) * first;
        key = (key ^ (key >> shift_two)) * second;
        return static_cast<std::size_t>(key ^ (key >> shift_three));
    }

    // The place of `name` in the table, or the empty place where it goes.
    // The table is not empty.
    [[nodiscard]] std::size_t find(std::string_view name) const noexcept {
        const std::size_t mask = places_.size() - 1;
        std::size_t place = hash(name) & mask;
        while (places_[place] != 0 && this->name(places_[place]) != name) {
            place = (place + 1) & mask;
        }
        return place;
    }

    // Doubles the table of places, and puts each name in its new place.
    std::expected<void, Error> grow() noexcept {
        constexpr std::size_t first_size = 16;
        const std::size_t size = places_.empty() ? first_size : places_.size() * 2;
        Array<std::uint16_t> old = std::move(places_);
        places_ = Array<std::uint16_t>(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> reserved = places_.reserve(size); !reserved) {
            places_ = std::move(old);
            return reserved;
        }
        for (std::size_t index = 0; index < size; ++index) {
            places_.push_back_within_capacity(0);
        }
        for (std::size_t number = 1; number <= names_.size(); ++number) {
            places_[find(name(static_cast<std::uint16_t>(number)))] =
                static_cast<std::uint16_t>(number);
        }
        return {};
    }

    HostAllocator allocator_;
    Array<char> text_;
    Array<Entry> names_;
    // An open address table of the numbers of the names. 0 is an empty
    // place.
    Array<std::uint16_t> places_;
};

} // namespace rakit::ui
