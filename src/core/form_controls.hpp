#pragma once

#include "core/dom.hpp"

#include <cstdint>

namespace rakit::ui {

// The kinds of form controls that the library supports.
enum class ControlType : std::uint8_t {
    // Not a form control that has a value.
    none,
    checkbox,
    range,
    text,
};

// The control type of a node: for an input element, the type from its type
// attribute in any ASCII case. An input with no type, or with a type that
// the library does not know, is a text input, as in HTML.
ControlType control_type(const Dom& dom, const Node& node) noexcept;

// The state of a form control that its attributes do not give.
struct ControlState {
    // The player changed the check of a checkbox that has no data-value:
    // the checked attribute does not give it any more, as in HTML.
    bool dirty = false;
    // A warning told the host that the player cannot change the bound
    // value.
    bool reported_write = false;
};

} // namespace rakit::ui
