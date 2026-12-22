#include "core/track_lists.hpp"

#include "core/length.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {
namespace {

// FNV-1a over the parts of the items.
std::uint32_t hash_of(std::span<const TrackListItem> items) noexcept {
    constexpr std::uint32_t start = 0x811C9DC5U;
    constexpr std::uint32_t prime = 0x01000193U;
    std::uint32_t key = start;
    const auto add = [&key](std::uint32_t part) noexcept { key = (key ^ part) * prime; };
    const auto add_length = [&add](const Length& length) noexcept {
        add(static_cast<std::uint32_t>(length.type));
        add(std::bit_cast<std::uint32_t>(length.value));
        add(std::bit_cast<std::uint32_t>(length.percent));
        add(length.formula);
    };
    for (const TrackListItem& item : items) {
        add(static_cast<std::uint32_t>(item.size.kind));
        add_length(item.size.min);
        add_length(item.size.max);
        add(item.repeat_count);
        add(item.repeat_size);
    }
    return key;
}

} // namespace

std::expected<std::uint16_t, TrackListFailure> TrackLists::finish() noexcept {
    const std::span<const TrackListItem> added = pending();
    const std::uint32_t hash = hash_of(added);
    std::size_t place = lists_.size();
    for (std::size_t index = 0; index < lists_.size(); ++index) {
        const List& list = lists_[index];
        if (list.count == 0) {
            place = std::min(place, index);
        } else if (list.hash == hash &&
                   std::ranges::equal(items_.span().subspan(list.first, list.count), added)) {
            start();
            return static_cast<std::uint16_t>(index + 1);
        }
    }
    if (place >= max_lists) {
        start();
        return std::unexpected(TrackListFailure::full);
    }
    const List list{
        .first = static_cast<std::uint32_t>(finished_items_),
        .count = static_cast<std::uint32_t>(added.size()),
        .hash = hash,
        .kept = false,
    };
    if (place < lists_.size()) {
        lists_[place] = list;
    } else if (!lists_.push_back(list)) {
        start();
        return std::unexpected(TrackListFailure::out_of_memory);
    }
    finished_items_ = items_.size();
    ++used_;
    return static_cast<std::uint16_t>(place + 1);
}

void TrackLists::start_sweep() noexcept {
    for (List& list : lists_.span()) {
        list.kept = false;
    }
}

bool TrackLists::keep(std::uint16_t number) noexcept {
    if (number == 0 || number > lists_.size() || lists_[number - std::size_t{1}].kept) {
        return false;
    }
    lists_[number - std::size_t{1}].kept = true;
    return true;
}

void TrackLists::finish_sweep() noexcept {
    start();
    order_.clear();
    if (!order_.reserve(lists_.size())) {
        // With no memory, all lists stay until the next sweep.
        next_sweep_ = std::min(used_ * 2, max_lists);
        next_sweep_items_ = items_.size() * 2;
        return;
    }
    for (std::size_t index = 0; index < lists_.size(); ++index) {
        if (lists_[index].kept) {
            order_.push_back_within_capacity(static_cast<std::uint16_t>(index));
        } else {
            lists_[index] = List{.first = 0, .count = 0, .hash = 0, .kept = false};
        }
    }
    // The items of the lists that stay move to the start, in the order that
    // they have there.
    std::ranges::sort(order_.span(), {},
                      [this](std::uint16_t index) noexcept { return lists_[index].first; });
    std::size_t end = 0;
    for (const std::uint16_t index : order_.span()) {
        List& list = lists_[index];
        std::ranges::copy(items_.span().subspan(list.first, list.count),
                          items_.span().subspan(end).begin());
        list.first = static_cast<std::uint32_t>(end);
        end += list.count;
    }
    items_.truncate(end);
    finished_items_ = end;
    used_ = order_.size();
    next_sweep_ = std::clamp(used_ * 2, min_sweep, max_lists);
    next_sweep_items_ = std::max(min_sweep_items, end * 2);
}

} // namespace rakit::ui
