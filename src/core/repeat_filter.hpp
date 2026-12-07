#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace rakit::ui {

// Passes on each diagnostic once: a diagnostic with the same severity,
// place and message as an earlier one does not go on. The copies of the
// elements of a template have the places of the template, so each problem
// in a template comes once, not once for each use.
class RepeatFilter {
  public:
    RepeatFilter(const DiagnosticSink& next, const HostAllocator& allocator) noexcept
        : next_(next), allocator_(allocator), slots_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    RepeatFilter(const RepeatFilter&) = delete;
    RepeatFilter& operator=(const RepeatFilter&) = delete;
    RepeatFilter(RepeatFilter&&) = delete;
    RepeatFilter& operator=(RepeatFilter&&) = delete;
    ~RepeatFilter() = default;

    // A sink that sends to this filter. The filter must live as long as it.
    [[nodiscard]] DiagnosticSink sink() noexcept { return {&report, this}; }

  private:
    // The key of no diagnostic: an empty place of the table.
    static constexpr std::uint64_t empty = 0;

    static void report(void* user_data, const Diagnostic& diagnostic) noexcept {
        auto* self = static_cast<RepeatFilter*>(user_data);
        // With no memory for the key, the diagnostic still goes on.
        if (self->insert(hash(diagnostic))) {
            self->next_.report(diagnostic.severity, diagnostic.position, diagnostic.message);
        }
    }

    // Adds `key` to the table. Gives false when the table has it already.
    bool insert(std::uint64_t key) noexcept {
        // At most half of the places are full, so that a search is short.
        if ((count_ + 1) * 2 > slots_.size() && !grow()) {
            return true;
        }
        std::uint64_t& place = find(key);
        if (place == key) {
            return false;
        }
        place = key;
        ++count_;
        return true;
    }

    // The place of `key` in the table, or the empty place where it goes.
    std::uint64_t& find(std::uint64_t key) noexcept {
        const std::size_t mask = slots_.size() - 1;
        std::size_t place = key & mask;
        while (slots_[place] != key && slots_[place] != empty) {
            place = (place + 1) & mask;
        }
        return slots_[place];
    }

    // Doubles the table. Gives false when the host has no memory.
    bool grow() noexcept {
        constexpr std::size_t first_size = 16;
        const std::size_t size = slots_.empty() ? first_size : slots_.size() * 2;
        Array<std::uint64_t> old = std::move(slots_);
        slots_ = Array<std::uint64_t>(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (!slots_.reserve(size)) {
            slots_ = std::move(old);
            return false;
        }
        for (std::size_t place = 0; place < size; ++place) {
            slots_.push_back_within_capacity(empty);
        }
        for (const std::uint64_t key : old.span()) {
            if (key != empty) {
                find(key) = key;
            }
        }
        return true;
    }

    // FNV-1a of the parts of a diagnostic, never `empty`.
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
        return value == empty ? 1 : value;
    }

    DiagnosticSink next_;
    HostAllocator allocator_;
    // An open address table of the keys of the diagnostics so far. Its size
    // is 0 or a power of two.
    Array<std::uint64_t> slots_;
    std::size_t count_ = 0;
};

} // namespace rakit::ui
