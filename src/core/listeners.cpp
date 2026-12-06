#include "core/listeners.hpp"

#include "core/dom.hpp"
#include "core/error.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>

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
    std::size_t index = 0;
    while (index < listeners_.size() && listeners_[index].serial != 0) {
        ++index;
    }
    if (index == listeners_.size()) {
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
    return (std::uint64_t{generation} << generation_shift) | (std::uint64_t{tag} << tag_shift) |
           (std::uint64_t{index} + 1);
}

std::expected<void, Error> ListenerStore::remove(std::uint64_t handle, std::uint16_t tag) noexcept {
    const std::uint64_t index_plus_one = handle & index_mask;
    if (((handle >> tag_shift) & tag_mask) != tag || index_plus_one == 0 ||
        index_plus_one > listeners_.size()) {
        return std::unexpected(Error::invalid_handle);
    }
    Listener& entry = listeners_[index_plus_one - 1];
    if (entry.serial == 0 ||
        entry.generation != static_cast<std::uint32_t>(handle >> generation_shift)) {
        return std::unexpected(Error::invalid_handle);
    }
    entry.serial = 0;
    return {};
}

const ListenerStore::Listener* ListenerStore::next(std::uint32_t slot, NodeIndex node,
                                                   rkui_event_type type, std::uint64_t after,
                                                   std::uint64_t before) const noexcept {
    const Listener* found = nullptr;
    for (const Listener& listener : listeners_.span()) {
        if (listener.serial > after && listener.serial < before && listener.slot == slot &&
            listener.node == node && listener.type == type &&
            (found == nullptr || listener.serial < found->serial)) {
            found = &listener;
        }
    }
    return found;
}

} // namespace rakit::ui
