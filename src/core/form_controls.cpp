#include "core/form_controls.hpp"

#include "core/decimal.hpp"
#include "core/dom.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace rakit::ui {

ControlType control_type(const Dom& dom, const Node& node) noexcept {
    if (node.kind != NodeKind::element || node.name_or_text != "input") {
        return ControlType::none;
    }
    const Attribute* type = dom.find_attribute(node, "type");
    if (type != nullptr && equals_ignoring_ascii_case(type->value, "checkbox")) {
        return ControlType::checkbox;
    }
    if (type != nullptr && equals_ignoring_ascii_case(type->value, "range")) {
        return ControlType::range;
    }
    return ControlType::text;
}

std::optional<double> parse_html_number(std::string_view text) noexcept {
    std::size_t index = 0;
    const bool negative = !text.empty() && text[0] == '-';
    if (negative) {
        ++index;
    }
    const std::size_t start = index;
    const auto digits = [&] noexcept {
        const std::size_t first = index;
        while (index < text.size() && is_ascii_digit(text[index])) {
            ++index;
        }
        return index - first;
    };
    const std::size_t whole = digits();
    if (index < text.size() && text[index] == '.') {
        ++index;
        if (digits() == 0) {
            return std::nullopt;
        }
    } else if (whole == 0) {
        return std::nullopt;
    }
    if (index < text.size() && (text[index] == 'e' || text[index] == 'E')) {
        ++index;
        if (index < text.size() && (text[index] == '-' || text[index] == '+')) {
            ++index;
        }
        if (digits() == 0) {
            return std::nullopt;
        }
    }
    if (index != text.size()) {
        return std::nullopt;
    }
    const double value = decimal_to_double(text.substr(start));
    if (value > std::numeric_limits<double>::max()) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

namespace {

// The largest whole number at or below `value`. The core has no <cmath>.
// Doubles from 2^52 up have no fraction, so they stay as they are, and NaN
// stays NaN.
double floor_number(double value) noexcept {
    constexpr double no_fraction = 4503599627370496.0;
    if (!(value > -no_fraction && value < no_fraction)) {
        return value;
    }
    const auto truncated = static_cast<double>(static_cast<std::int64_t>(value));
    return truncated > value ? truncated - 1.0 : truncated;
}

// The number of an attribute, or `fallback`.
double attribute_number(const Dom& dom, const Node& node, std::string_view name,
                        double fallback) noexcept {
    const Attribute* attribute = dom.find_attribute(node, name);
    if (attribute == nullptr) {
        return fallback;
    }
    return parse_html_number(attribute->value).value_or(fallback);
}

} // namespace

RangeRules RangeRules::of(const Dom& dom, const Node& node) noexcept {
    constexpr double default_max = 100.0;
    RangeRules rules{
        .min = attribute_number(dom, node, "min", 0.0),
        .max = attribute_number(dom, node, "max", default_max),
        .step = 1.0,
    };
    rules.max = std::max(rules.max, rules.min);
    if (const Attribute* step = dom.find_attribute(node, "step"); step != nullptr) {
        if (equals_ignoring_ascii_case(step->value, "any")) {
            rules.step = 0.0;
        } else if (const std::optional<double> number = parse_html_number(step->value);
                   number && *number > 0.0) {
            rules.step = *number;
        }
    }
    return rules;
}

double RangeRules::sanitize(double value) const noexcept {
    const double clamped = std::clamp(value, min, max);
    if (step <= 0.0) {
        return clamped;
    }
    // Round half up to the nearest step from min, then step down when the
    // step is above max.
    const double steps = floor_number(((clamped - min) / step) + 0.5);
    double stepped = min + (steps * step);
    if (stepped > max) {
        stepped -= step;
    }
    return stepped;
}

double RangeRules::default_value(const Dom& dom, const Node& node) const noexcept {
    return sanitize(attribute_number(dom, node, "value", min + ((max - min) / 2.0)));
}

} // namespace rakit::ui
