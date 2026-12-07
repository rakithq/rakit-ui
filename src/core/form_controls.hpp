#pragma once

#include "core/dom.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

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

// The value rules of a range from its min, max and step attributes, as in
// HTML: min 0, max 100 and step 1 when an attribute is missing or not a
// valid number, max at least min, and a step that is not above 0 is 1.
struct RangeRules {
    double min;
    double max;
    // 0 for step="any": no steps.
    double step;

    static RangeRules of(const Dom& dom, const Node& node) noexcept;

    // The nearest value that the rules allow: in [min, max] and on a step
    // from min, the larger one of two at the same distance.
    [[nodiscard]] double sanitize(double value) const noexcept;
    // The value of the value attribute, or the middle of the range when it
    // is missing or not a valid number.
    [[nodiscard]] double default_value(const Dom& dom, const Node& node) const noexcept;
};

// The width of the thumb of a range in px, as in Chrome: the center of the
// thumb moves from half of it to the width of the range minus half of it.
constexpr float range_thumb_width = 16.0F;

// The number of a valid floating-point number of HTML, such as "-1.5e3",
// or no value.
std::optional<double> parse_html_number(std::string_view text) noexcept;

// The state of a form control that its attributes do not give.
struct ControlState {
    // The player changed the check of a checkbox that has no data-value:
    // the checked attribute does not give it any more, as in HTML.
    bool dirty = false;
    // The player changed the value of a control with data-value, and the
    // next update reads the host value again. Until then the control shows
    // the change.
    bool pending = false;
    // The value of a range that the player changed, when `dirty` or
    // `pending`.
    double number = 0.0;
    // A warning told the host that the player cannot change the bound
    // value.
    bool reported_write = false;
};

} // namespace rakit::ui
