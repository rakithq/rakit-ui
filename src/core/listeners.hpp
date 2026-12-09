#pragma once

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>

namespace rakit::ui {

// The event listeners of a context (see rkui_element_add_listener). A
// listener belongs to an element of the source tree of a document.
class ListenerStore {
  public:
    // The most listeners: the index plus one of a handle has 16 bits.
    static constexpr std::size_t max_listeners = 0xFFFF;

    struct Listener {
        rkui_listener_function function;
        void* user_data;
        // The slot of the document and the source node of the element.
        std::uint32_t slot;
        NodeIndex node;
        rkui_event_type type;
        // The number of the add, from 1: the order of the calls. 0 for a
        // free entry.
        std::uint64_t serial;
        // Counts the uses of the entry, so that the handle of a removed
        // listener does not find a new one. Never 0 in a handle.
        std::uint32_t generation;
    };

    explicit ListenerStore(const HostAllocator& allocator) noexcept
        : listeners_(allocator, RKUI_MEMORY_TAG_CONTEXT),
          order_(allocator, RKUI_MEMORY_TAG_CONTEXT) {}

    // Adds a listener and gives its handle, with `tag` in it. Gives
    // Error::out_of_memory when the host has no memory or the store is
    // full.
    std::expected<std::uint64_t, Error> add(const Listener& listener, std::uint16_t tag) noexcept;
    // Removes the listener of a handle. Gives Error::invalid_handle for a
    // handle that is not a listener of the store.
    std::expected<void, Error> remove(std::uint64_t handle, std::uint16_t tag) noexcept;
    // Removes the listeners for which `drop` gives true.
    template <class Drop> void remove_if(Drop drop) noexcept {
        std::size_t kept = 0;
        for (const std::uint32_t index : order_.span()) {
            Listener& listener = listeners_[index];
            if (drop(listener)) {
                listener.serial = 0;
                ++free_entries_;
            } else {
                order_[kept++] = index;
            }
        }
        order_.truncate(kept);
    }

    // The serial number of the next add. A dispatch calls only the
    // listeners with a smaller serial number, so that a listener that an
    // event adds gets only the next events.
    [[nodiscard]] std::uint64_t next_serial() const noexcept { return next_serial_; }

    // True when a listener of `type` on an element of the document in
    // `slot` exists.
    [[nodiscard]] bool has_type(std::uint32_t slot, rkui_event_type type) const noexcept {
        return std::ranges::any_of(order_.span(), [&](std::uint32_t index) noexcept {
            return listeners_[index].slot == slot && listeners_[index].type == type;
        });
    }

    // The listener of `type` on the element (`slot`, `node`) with the
    // smallest serial number after `after` and before `before`, or null.
    [[nodiscard]] const Listener* next(std::uint32_t slot, NodeIndex node, rkui_event_type type,
                                       std::uint64_t after, std::uint64_t before) const noexcept;

  private:
    // The place in order_ of the first listener with a serial number after
    // `serial`.
    [[nodiscard]] std::size_t first_after(std::uint64_t serial) const noexcept;

    Array<Listener> listeners_;
    // The entries of the listeners, in the order of their serial numbers.
    Array<std::uint32_t> order_;
    // The entries with no listener, so that an add looks for one only when
    // there is one.
    std::size_t free_entries_ = 0;
    std::uint64_t next_serial_ = 1;
};

} // namespace rakit::ui
