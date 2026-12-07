#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>

namespace rakit::ui {

// A set of 64-bit keys in an open address table. The key 0 cannot be in the
// set.
class KeySet {
  public:
    explicit KeySet(const HostAllocator& allocator) noexcept
        : allocator_(allocator), slots_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Adds `key`. Gives false when the set has it already, and
    // Error::out_of_memory when the host has no memory.
    std::expected<bool, Error> insert(std::uint64_t key) noexcept {
        // At most half of the places are full, so that a search is short.
        if ((count_ + 1) * 2 > slots_.size()) {
            if (const std::expected<void, Error> grown = grow(); !grown) {
                return std::unexpected(grown.error());
            }
        }
        std::uint64_t& place = find(key);
        if (place == key) {
            return false;
        }
        place = key;
        ++count_;
        return true;
    }

    [[nodiscard]] bool contains(std::uint64_t key) const noexcept {
        if (slots_.empty()) {
            return false;
        }
        const std::size_t mask = slots_.size() - 1;
        std::size_t place = spread(key) & mask;
        while (slots_[place] != empty) {
            if (slots_[place] == key) {
                return true;
            }
            place = (place + 1) & mask;
        }
        return false;
    }

  private:
    // The key of no entry: an empty place of the table.
    static constexpr std::uint64_t empty = 0;

    // Mixes all bits of `key` into its low bits (the end of SplitMix64), so
    // that keys that differ only in their high bits do not all start at the
    // same place.
    static std::size_t spread(std::uint64_t key) noexcept {
        constexpr std::uint64_t first = 0xBF58476D1CE4E5B9U;
        constexpr std::uint64_t second = 0x94D049BB133111EBU;
        constexpr unsigned shift_one = 30;
        constexpr unsigned shift_two = 27;
        constexpr unsigned shift_three = 31;
        key = (key ^ (key >> shift_one)) * first;
        key = (key ^ (key >> shift_two)) * second;
        return static_cast<std::size_t>(key ^ (key >> shift_three));
    }

    // The place of `key` in the table, or the empty place where it goes.
    std::uint64_t& find(std::uint64_t key) noexcept {
        const std::size_t mask = slots_.size() - 1;
        std::size_t place = spread(key) & mask;
        while (slots_[place] != key && slots_[place] != empty) {
            place = (place + 1) & mask;
        }
        return slots_[place];
    }

    // Doubles the table.
    std::expected<void, Error> grow() noexcept {
        constexpr std::size_t first_size = 16;
        const std::size_t size = slots_.empty() ? first_size : slots_.size() * 2;
        Array<std::uint64_t> old = std::move(slots_);
        slots_ = Array<std::uint64_t>(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> reserved = slots_.reserve(size); !reserved) {
            slots_ = std::move(old);
            return reserved;
        }
        for (std::size_t place = 0; place < size; ++place) {
            slots_.push_back_within_capacity(empty);
        }
        for (const std::uint64_t key : old.span()) {
            if (key != empty) {
                find(key) = key;
            }
        }
        return {};
    }

    HostAllocator allocator_;
    // Its size is 0 or a power of two.
    Array<std::uint64_t> slots_;
    std::size_t count_ = 0;
};

// Passes on each diagnostic once: a diagnostic with the same severity,
// place and message as an earlier one does not go on. The copies of the
// elements of a template have the places of the template, so each problem
// in a template comes once, not once for each use.
class RepeatFilter {
  public:
    RepeatFilter(const DiagnosticSink& next, const HostAllocator& allocator) noexcept
        : next_(next), seen_(allocator) {}

    RepeatFilter(const RepeatFilter&) = delete;
    RepeatFilter& operator=(const RepeatFilter&) = delete;
    RepeatFilter(RepeatFilter&&) = delete;
    RepeatFilter& operator=(RepeatFilter&&) = delete;
    ~RepeatFilter() = default;

    // A sink that sends to this filter. The filter must live as long as it.
    [[nodiscard]] DiagnosticSink sink() noexcept { return {&report, this}; }

  private:
    static void report(void* user_data, const Diagnostic& diagnostic) noexcept {
        auto* self = static_cast<RepeatFilter*>(user_data);
        // With no memory for the key, the diagnostic still goes on.
        if (self->seen_.insert(hash(diagnostic)).value_or(true)) {
            self->next_.report(diagnostic.severity, diagnostic.position, diagnostic.message);
        }
    }

    // FNV-1a of the parts of a diagnostic, never 0.
    static std::uint64_t hash(const Diagnostic& diagnostic) noexcept {
        constexpr std::uint64_t prime = 0x100000001B3U;
        constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
        std::uint64_t value = offset_basis;
        const auto add = [&value](std::uint64_t part) noexcept { value = (value ^ part) * prime; };
        add(static_cast<std::uint64_t>(diagnostic.severity));
        add(diagnostic.position.line);
        add(diagnostic.position.column);
        for (const char character : diagnostic.message) {
            add(static_cast<unsigned char>(character));
        }
        return value == 0 ? 1 : value;
    }

    DiagnosticSink next_;
    KeySet seen_;
};

} // namespace rakit::ui
