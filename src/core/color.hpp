#pragma once

#include "core/color_space.hpp"
#include "core/css_tokenizer.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 0;
    // True for a color in a legacy syntax of CSS: a name, a hex color, or
    // rgb(), hsl() or hwb(). Two legacy colors mix in sRGB in a transition,
    // and all others mix in oklab (CSS Color 4, section 12.1).
    bool legacy = true;

    bool operator==(const Color&) const = default;
};

// A color property value: a color, or currentcolor, which is the value of
// the color property of the element.
struct ColorValue {
    Color color;
    bool is_current = false;
    // For a color-mix() with currentcolor: its number in the ColorMixes of
    // the computed styles, and `color` is its color for this element. 0 for
    // all others.
    std::uint16_t mix = 0;

    bool operator==(const ColorValue&) const = default;
};

class ColorMixes;

// What currentcolor in a color-mix() needs.
struct CurrentColor {
    Color color;
    // Keeps each color-mix() with currentcolor, or null when the caller
    // needs no value that can resolve again.
    ColorMixes* mixes = nullptr;
};

// The most color-mix() functions one inside the other.
constexpr int max_mix_depth = 32;

// Why a component value is not a color.
enum class ColorError : std::uint8_t {
    // The component is not one of the color forms, or the arguments of its
    // function are not correct.
    invalid,
    // The host has no memory for the steps of a color-mix() with
    // currentcolor.
    out_of_memory,
};

// The sRGB color with full precision, and back to 8 bits per channel. A
// color outside sRGB has each channel limited to the range from 0 to 1 (ADR
// 0021). The result is a legacy color.
SpaceColor to_space_color(Color color) noexcept;
Color to_color(const SpaceColor& color) noexcept;

// Reads a color of CSS Color 4 and 5: a name, transparent, currentcolor, a hex
// color (#rgb, #rgba, #rrggbb or #rrggbbaa), or one of the functions rgb(),
// rgba(), hsl(), hsla(), hwb(), lab(), lch(), oklab(), oklch(), color()
// and color-mix().
// `component` is one component value: one token, or a function token and all
// tokens up to its ')'. The result is an sRGB color with 8 bits per channel.
std::expected<ColorValue, ColorError> parse_color(std::span<const Token> component,
                                                  const CurrentColor& current) noexcept;

} // namespace rakit::ui
