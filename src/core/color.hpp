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

// Why a component value is not a color.
enum class ColorFunctionError : std::uint8_t {
    // The component is not a color function, or its arguments are not
    // correct for the function.
    invalid,
};

// Reads a color function of CSS Color 4: rgb(), rgba(), hsl(), hsla() or
// hwb(). `component` is the function token and all tokens up to its ')'.
// The result has 8 bits per channel, as a browser computes it.
std::expected<Color, ColorFunctionError>
parse_color_function(std::span<const Token> component) noexcept;

} // namespace rakit::ui
