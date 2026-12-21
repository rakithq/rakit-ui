#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace rakit::ui {

// The math functions of CSS Values 4, section 10, as operations on numbers.
// A clamp() with none is a min() or a max(), so it has no function here.
enum class MathFunction : std::uint8_t {
    min,
    max,
    clamp,
    // round(), one function for each rounding strategy.
    round_nearest,
    round_up,
    round_down,
    round_to_zero,
    mod,
    rem,
    // The angle in degrees.
    sin,
    cos,
    tan,
    // The angle as a number of radians.
    sin_of_number,
    cos_of_number,
    tan_of_number,
    // These give degrees.
    asin,
    acos,
    atan,
    atan2,
    pow,
    sqrt,
    hypot,
    log,
    exp,
    abs,
    sign,
    progress,
};

// The result of `function` for its arguments, which it has the right number
// of. log() has one argument, for the natural logarithm, or two. The
// arguments and the result can be infinite or NaN, with the rules of CSS
// Values 4, section 10.9 for them.
double apply_math(MathFunction function, std::span<const double> arguments) noexcept;

// The text of a function before its first argument, for example "min(" or
// "round(up, ".
std::string_view math_function_start(MathFunction function) noexcept;

// True for a number that is not NaN and not infinite.
bool is_finite(double value) noexcept;

bool is_nan(double value) noexcept;

} // namespace rakit::ui
