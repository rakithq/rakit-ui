#pragma once

#include "core/css_tokenizer.hpp"
#include "core/text_writer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha;
};

// A width or a height: a length in pixels, or auto.
struct Size {
    // 0 for auto: the layout has no auto size yet.
    float pixels;
    bool is_auto;
};

// The properties that the library supports, other than custom properties.
enum class Property : std::uint8_t {
    width,
    height,
    background_color,
    rk_nav_up,
    rk_nav_down,
    rk_nav_left,
    rk_nav_right,
};

constexpr std::size_t property_count = 7;
constexpr std::size_t nav_direction_count = 4;

// The computed values of an element. A value that the cascade does not set
// has its initial value.
struct Style {
    Size width{.pixels = 0.0F, .is_auto = true};
    Size height{.pixels = 0.0F, .is_auto = true};
    Color background_color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    // The id of the element that gamepad focus moves to in each direction
    // (up, down, left, right), with no '#'. Empty for auto.
    std::array<std::string_view, nav_direction_count> nav{};
    // The custom properties of the element: a range in the custom property
    // list of the computed styles.
    std::uint32_t first_custom = 0;
    std::uint32_t custom_count = 0;
};

// Why the cascade does not use a value.
enum class ValueResult : std::uint8_t {
    invalid,
    too_large,
    unknown_property,
};

// Finds a property by its name, in any ASCII case. Gives
// ValueResult::unknown_property for a name that the library does not
// support.
std::expected<Property, ValueResult> find_property(std::string_view name) noexcept;

// What a valid value of `property` looks like, for a warning.
std::string_view expected_value(Property property) noexcept;

// Sets `property` of `style` from the tokens of a value: no white space at
// the start or the end, no var() and no CSS-wide keyword.
std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             Style& style) noexcept;

// Copies the value of `property` from one style to another.
void copy_value(Property property, const Style& from, Style& target) noexcept;

// The target id of a -rk-nav-* property.
inline std::string_view& nav_target(Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

inline std::string_view nav_target(const Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

// The largest length in pixels. Each integer up to it has an exact float, and
// a sum of a few such lengths stays finite.
constexpr float max_length = 16777216.0F;

namespace detail {

template <class Writer> void write_length(Writer& writer, float pixels) noexcept {
    // Six significant digits, as a browser gives them. A length is never
    // negative and never larger than max_length.
    constexpr int significant_digits = 6;
    constexpr int max_decimals = 12;
    constexpr std::uint64_t integer_base = 10;
    constexpr double base = 10.0;
    constexpr double half = 0.5;
    const auto value = static_cast<double>(pixels);
    int decimals = significant_digits;
    for (auto rest = static_cast<std::uint64_t>(value); rest != 0 && decimals > 0;
         rest /= integer_base) {
        --decimals;
    }
    // Zeros after the point are not significant digits.
    double small = value;
    while (small != 0.0 && small < 1.0 / base && decimals < max_decimals) {
        small *= base;
        ++decimals;
    }
    std::uint64_t scale = 1;
    for (int index = 0; index < decimals; ++index) {
        scale *= integer_base;
    }
    const double scaled = value * static_cast<double>(scale);
    auto total = static_cast<std::uint64_t>(scaled);
    if (scaled - static_cast<double>(total) >= half) {
        ++total;
    }
    write_decimal(writer, total / scale, total % scale, static_cast<std::uint32_t>(decimals));
    writer.append("px");
}

template <class Writer> void write_byte(Writer& writer, std::uint8_t value) noexcept {
    write_decimal(writer, value, 0, 0);
}

// Writes a color as a browser computes it: rgb(r, g, b), or rgba(r, g, b, a)
// when it is not opaque. The alpha has 2 decimals, or 3 when 2 do not give
// the same byte back (CSS Color 4, section 15.2).
template <class Writer> void write_color(Writer& writer, Color color) noexcept {
    constexpr std::uint8_t opaque = 0xFF;
    writer.append(color.alpha == opaque ? "rgb(" : "rgba(");
    write_byte(writer, color.red);
    writer.append(", ");
    write_byte(writer, color.green);
    writer.append(", ");
    write_byte(writer, color.blue);
    if (color.alpha != opaque) {
        constexpr std::uint32_t hundred = 100;
        constexpr std::uint32_t thousand = 1000;
        constexpr std::uint32_t max_byte = 255;
        // Rounds alpha / 255 to `scale` and gives the result as an integer.
        const auto rounded = [&](std::uint32_t scale) noexcept {
            return ((color.alpha * scale) + (max_byte / 2)) / max_byte;
        };
        writer.append(", ");
        const std::uint32_t two_digits = rounded(hundred);
        if (((two_digits * max_byte) + (hundred / 2)) / hundred == color.alpha) {
            write_decimal(writer, 0, two_digits, 2);
        } else {
            write_decimal(writer, 0, rounded(thousand), 3);
        }
    }
    writer.append(")");
}

} // namespace detail

// Writes the computed value of `property` as a browser gives it, for
// example "10px" or "rgb(255, 0, 0)".
template <class Writer>
void write_value(Property property, const Style& style, Writer& writer) noexcept {
    switch (property) {
    case Property::width:
    case Property::height: {
        const Size& size = property == Property::width ? style.width : style.height;
        if (size.is_auto) {
            writer.append("auto");
        } else {
            detail::write_length(writer, size.pixels);
        }
        return;
    }
    case Property::background_color:
        detail::write_color(writer, style.background_color);
        return;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right: {
        const std::string_view target = nav_target(style, property);
        if (target.empty()) {
            writer.append("auto");
        } else {
            writer.append("#");
            writer.append(target);
        }
        return;
    }
    }
}

} // namespace rakit::ui
