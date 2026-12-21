#pragma once

#include "core/css_tokenizer.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha;
};

// A color property value: a color, or currentcolor, which is the value of
// the color property of the element.
struct ColorValue {
    Color color;
    bool is_current;
};

// Why a component value is not a color.
enum class ColorError : std::uint8_t {
    // The component is not one of the color forms, or the arguments of its
    // function are not correct.
    invalid,
};

// Reads a color of CSS Color 4 and 5: a name, transparent, currentcolor, a hex
// color (#rgb, #rgba, #rrggbb or #rrggbbaa), or one of the functions rgb(),
// rgba(), hsl(), hsla(), hwb(), lab(), lch(), oklab(), oklch(), color()
// and color-mix().
// `component` is one component value: one token, or a function token and all
// tokens up to its ')'. The result is an sRGB color with 8 bits per channel.
std::expected<ColorValue, ColorError> parse_color(std::span<const Token> component) noexcept;

} // namespace rakit::ui
