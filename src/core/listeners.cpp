#include "core/listeners.hpp"

#include "core/dom.hpp"
#include "core/error.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

namespace {

// A listener handle has the generation of its entry in bits 32 to 63, the
// tag in bits 16 to 31, and the entry index plus one in bits 0 to 15, as a
// document handle.
constexpr unsigned generation_shift = 32;
constexpr unsigned tag_shift = 16;
constexpr std::uint64_t tag_mask = 0xFFFFU;
constexpr std::uint64_t index_mask = 0xFFFFU;

} // namespace

std::expected<std::uint64_t, Error> ListenerStore::add(const Listener& listener,
                                                       std::uint16_t tag) noexcept {
    // Get all memory first, so that a failure changes nothing.
    if (const std::expected<void, Error> reserved = order_.reserve_one_more(); !reserved) {
        return std::unexpected(reserved.error());
    }
    std::size_t index = free_entries_ == 0 ? listeners_.size() : 0;
    while (index < listeners_.size() && listeners_[index].serial != 0) {
        ++index;
    }
    if (index < listeners_.size()) {
        --free_entries_;
    } else {
        if (index == max_listeners) {
            return std::unexpected(Error::out_of_memory);
        }
        if (const std::expected<void, Error> added = listeners_.push_back(Listener{
                .function = nullptr,
                .user_data = nullptr,
                .slot = 0,
                .node = no_node,
                .type = 0,
                .serial = 0,
                .generation = 0,
            });
            !added) {
            return std::unexpected(added.error());
        }
    }
    Listener& entry = listeners_[index];
    const std::uint32_t generation = entry.generation + 1 == 0 ? 1 : entry.generation + 1;
    entry = listener;
    entry.generation = generation;
    entry.serial = next_serial_++;
    // The serial number is the largest, so the entry goes at the end.
    order_.push_back_within_capacity(static_cast<std::uint32_t>(index));
    return (std::uint64_t{generation} << generation_shift) | (std::uint64_t{tag} << tag_shift) |
           (std::uint64_t{index} + 1);
}

std::expected<void, Error> ListenerStore::remove(std::uint64_t handle, std::uint16_t tag) noexcept {
    const std::uint64_t index_plus_one = handle & index_mask;
    if (((handle >> tag_shift) & tag_mask) != tag || index_plus_one == 0 ||
        index_plus_one > listeners_.size()) {
        return std::unexpected(Error::invalid_handle);
    }
    Listener& entry = listeners_[static_cast<std::size_t>(index_plus_one - 1)];
    if (entry.serial == 0 ||
        entry.generation != static_cast<std::uint32_t>(handle >> generation_shift)) {
        return std::unexpected(Error::invalid_handle);
    }
    const std::span<std::uint32_t> order = order_.span();
    const auto place = first_after(entry.serial - 1);
    std::ranges::copy(order.subspan(place + 1), order.subspan(place).begin());
    order_.truncate(order.size() - 1);
    entry.serial = 0;
    ++free_entries_;
    return {};
}

std::size_t ListenerStore::first_after(std::uint64_t serial) const noexcept {
    const std::span<const std::uint32_t> order = order_.span();
    const auto found =
        std::ranges::upper_bound(order, serial, {}, [this](std::uint32_t index) noexcept {
            return listeners_[index].serial;
        });
    return static_cast<std::size_t>(found - order.begin());
}

const ListenerStore::Listener* ListenerStore::next(std::uint32_t slot, NodeIndex node,
                                                   rkui_event_type type, std::uint64_t after,
                                                   std::uint64_t before) const noexcept {
    const std::span<const std::uint32_t> order = order_.span();
    for (std::size_t place = first_after(after); place < order.size(); ++place) {
        const Listener& listener = listeners_[order[place]];
        if (listener.serial >= before) {
            return nullptr;
        }
        if (listener.slot == slot && listener.node == node && listener.type == type) {
            return &listener;
        }
    }
    return nullptr;
}

} // namespace rakit::ui
