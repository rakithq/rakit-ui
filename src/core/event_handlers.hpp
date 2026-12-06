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

// A call of a host function in the data-on-click attribute of an element,
// such as data-on-click="start('level 1', 2)".
struct HandlerCall {
    NodeIndex node;
    std::string_view name;
    // The arguments, in the argument list of the handlers.
    std::uint32_t first_argument;
    std::uint32_t argument_count;
    // The place of the attribute value.
    SourcePosition position;
};

// The data-on-click calls of the elements of a DOM.
class EventHandlers {
  public:
    // Reads the data-on-click attribute of each element. An attribute that is
    // not a valid call, or that is on html or body, gives a warning and no
    // call. Gives Error::out_of_memory when the host has no memory.
    static std::expected<EventHandlers, Error> create(const Dom& dom,
                                                      const HostAllocator& allocator,
                                                      const DiagnosticSink& diagnostics) noexcept;

    EventHandlers(Array<HandlerCall> calls, Array<rkui_value> arguments) noexcept
        : calls_(std::move(calls)), arguments_(std::move(arguments)) {}

    // The click call of `node`, or null.
    [[nodiscard]] const HandlerCall* find_click(NodeIndex node) const noexcept;

    // The arguments of a call. A text argument points into the DOM text.
    [[nodiscard]] std::span<const rkui_value> arguments(const HandlerCall& call) const noexcept {
        return arguments_.span().subspan(call.first_argument, call.argument_count);
    }

  private:
    // In document order, so that find_click() can search it.
    Array<HandlerCall> calls_;
    Array<rkui_value> arguments_;
};

} // namespace rakit::ui
