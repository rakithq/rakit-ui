#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/length.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>

namespace rakit::ui {

// How the author wrote the size of a column or a row.
enum class TrackSizeKind : std::uint8_t {
    // One size, such as 100px, 1fr or auto: `min` and `max` are the same.
    single,
    minmax,
    // fit-content() with the limit in `max`. `min` is auto.
    fit_content,
};

// The size of a column or a row of a grid ("track" in CSS).
struct TrackSize {
    TrackSizeKind kind = TrackSizeKind::single;
    Length min = keyword_length(LengthType::auto_value);
    Length max = keyword_length(LengthType::auto_value);

    bool operator==(const TrackSize&) const = default;
};

// The values of TrackListItem::repeat_count for repeat(auto-fill, ...) and
// repeat(auto-fit, ...): the layout finds how many times they repeat.
constexpr std::uint16_t repeat_auto_fill = 0xFFFE;
constexpr std::uint16_t repeat_auto_fit = 0xFFFF;

// One item of a list such as "100px repeat(3, 1fr 2fr)", which has 3 items.
struct TrackListItem {
    TrackSize size;
    // In the first item of a repeat(): how many times it repeats, or
    // repeat_auto_fill or repeat_auto_fit, and how many items it has. 0 in all
    // other items.
    std::uint16_t repeat_count = 0;
    std::uint16_t repeat_size = 0;

    [[nodiscard]] bool repeats_to_fit() const noexcept { return repeat_count >= repeat_auto_fill; }

    bool operator==(const TrackListItem&) const = default;
};

// Why TrackLists did not keep a list.
enum class TrackListFailure : std::uint8_t {
    out_of_memory,
    // Each number has a list.
    full,
};

// The lists of columns and rows of the grids of one document, each different
// one once. A style keeps the number of its list, so that a style stays small
// and two styles with the same list have the same number. The number stays
// until a sweep finds no style that uses it, as in LengthFormulas.
class TrackLists {
  public:
    explicit TrackLists(const HostAllocator& allocator) noexcept
        : items_(allocator, RKUI_MEMORY_TAG_DOCUMENT), lists_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          order_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Starts a new list. A list that finish() did not end goes away.
    void start() noexcept { items_.truncate(finished_items_); }
    // Adds an item to the new list.
    std::expected<void, Error> add(const TrackListItem& item) noexcept {
        return items_.push_back(item);
    }
    // The items of the new list.
    [[nodiscard]] std::span<TrackListItem> pending() noexcept {
        return items_.span().subspan(finished_items_);
    }
    // Ends the new list, which is not empty, and gives its number (1 or more).
    std::expected<std::uint16_t, TrackListFailure> finish() noexcept;

    // The items of a list. None for the number 0.
    [[nodiscard]] std::span<const TrackListItem> items(std::uint16_t number) const noexcept {
        if (number == 0 || number > lists_.size()) {
            return {};
        }
        const List& list = lists_[number - std::size_t{1}];
        return items_.span().subspan(list.first, list.count);
    }

    // True when the table grew so much after the last sweep that a sweep is
    // useful.
    [[nodiscard]] bool wants_sweep() const noexcept {
        return used_ >= next_sweep_ || finished_items_ >= next_sweep_items_;
    }

    // A sweep: start_sweep(), then keep() with the number of each style that
    // lives, then finish_sweep(), which removes the other lists. keep() gives
    // true the first time that it gets a number.
    void start_sweep() noexcept;
    bool keep(std::uint16_t number) noexcept;
    void finish_sweep() noexcept;

    // The number of lists in the table.
    [[nodiscard]] std::size_t size() const noexcept { return used_; }

  private:
    // The list with the number of its index plus one. A place with no items is
    // free.
    struct List {
        std::uint32_t first;
        std::uint32_t count;
        std::uint32_t hash;
        bool kept;
    };

    static constexpr std::size_t max_lists = std::numeric_limits<std::uint16_t>::max();
    // The table keeps at least this many lists and items before a sweep.
    static constexpr std::size_t min_sweep = 256;
    static constexpr std::size_t min_sweep_items = 4096;

    // The items of all lists, and after finished_items_ those of the new list.
    Array<TrackListItem> items_;
    Array<List> lists_;
    // During a sweep: the places of the lists that stay.
    Array<std::uint16_t> order_;
    std::size_t finished_items_ = 0;
    std::size_t used_ = 0;
    std::size_t next_sweep_ = min_sweep;
    std::size_t next_sweep_items_ = min_sweep_items;
};

} // namespace rakit::ui
