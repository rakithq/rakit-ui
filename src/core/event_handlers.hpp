#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// The event of a handler attribute.
enum class HandlerEvent : std::uint8_t {
    // data-on-click: a click with the pointer or the accept key.
    click,
    // data-on-back: the back key.
    back,
};

// A call of a host function in a handler attribute of an element, such as
// data-on-click="start('level 1', 2)".
struct HandlerCall {
    NodeIndex node;
    HandlerEvent event;
    std::string_view name;
    // The arguments, in the argument list of the handlers.
    std::uint32_t first_argument;
    std::uint32_t argument_count;
    // The place of the attribute value.
    SourcePosition position;
};

// The data-on-click and data-on-back calls of the elements of a DOM.
class EventHandlers {
  public:
    // Reads the data-on-click and data-on-back attributes of each element.
    // An attribute that is not a valid call, or a data-on-click on html or
    // body, gives a warning and no call. Gives Error::out_of_memory when the
    // host has no memory.
    static std::expected<EventHandlers, Error> create(const Dom& dom,
                                                      const HostAllocator& allocator,
                                                      const DiagnosticSink& diagnostics) noexcept;

    EventHandlers(Array<HandlerCall> calls, Array<rkui_value> arguments) noexcept
        : calls_(std::move(calls)), arguments_(std::move(arguments)) {}

    // The call of `node` for `event`, or null.
    [[nodiscard]] const HandlerCall* find(NodeIndex node, HandlerEvent event) const noexcept;
    // The click call of `node`, or null.
    [[nodiscard]] const HandlerCall* find_click(NodeIndex node) const noexcept {
        return find(node, HandlerEvent::click);
    }

    // The arguments of a call. A text argument points into the DOM text.
    [[nodiscard]] std::span<const rkui_value> arguments(const HandlerCall& call) const noexcept {
        return arguments_.span().subspan(call.first_argument, call.argument_count);
    }

  private:
    // In document order, and the click before the back call of a node, so
    // that find() can search it.
    Array<HandlerCall> calls_;
    Array<rkui_value> arguments_;
};

} // namespace rakit::ui
