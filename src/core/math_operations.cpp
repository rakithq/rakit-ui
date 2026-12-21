#include "core/math_operations.hpp"

#include "core/math.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

constexpr double infinity = std::numeric_limits<double>::infinity();
constexpr double not_a_number = std::numeric_limits<double>::quiet_NaN();

double least(std::span<const double> arguments) noexcept {
    double result = arguments.front();
    for (const double argument : arguments) {
        if (is_nan(argument)) {
            return argument;
        }
        result = argument < result ? argument : result;
    }
    return result;
}

double greatest(std::span<const double> arguments) noexcept {
    double result = arguments.front();
    for (const double argument : arguments) {
        if (is_nan(argument)) {
            return argument;
        }
        result = argument > result ? argument : result;
    }
    return result;
}

// round() with an infinite step: the result is 0 or infinite.
double round_to_infinity(MathFunction function, double value) noexcept {
    if (function == MathFunction::round_up && value > 0.0) {
        return infinity;
    }
    if (function == MathFunction::round_down && value < 0.0) {
        return -infinity;
    }
    return 0.0;
}

// What is left of `value` after the largest multiple of `step` inside it, for
// two finite numbers from 0 up. Each subtraction is exact, as in fmod(), so
// the result has no rounding error: for 1 and 0.2 it is a little less than
// 0.2, because the double 0.2 is a little more than the decimal number.
double exact_remainder(double value, double step) noexcept {
    constexpr double half = 0.5;
    double part = step;
    while (part <= value * half) {
        part += part;
    }
    for (; part >= step; part *= half) {
        if (value >= part) {
            value -= part;
        }
    }
    return value;
}

// A value between two multiples of the step goes to one of them. A value in
// the middle goes up.
double round_to_step(MathFunction function, double value, double step) noexcept {
    if (is_nan(value) || is_nan(step) || step == 0.0) {
        return not_a_number;
    }
    if (!is_finite(step)) {
        return is_finite(value) ? round_to_infinity(function, value) : not_a_number;
    }
    if (!is_finite(value)) {
        return value;
    }
    const double size = size_of(step);
    const double rest = exact_remainder(size_of(value), size);
    if (rest == 0.0) {
        return value;
    }
    // As in Chrome, also when a rounding error makes the rest very small:
    // round(up, 14.4, 0.3) is 14.7.
    const double near_zero = value < 0.0 ? value + rest : value - rest;
    const double lower = value < 0.0 ? near_zero - size : near_zero;
    const double upper = value < 0.0 ? near_zero : near_zero + size;
    switch (function) {
    case MathFunction::round_up:
        return upper;
    case MathFunction::round_down:
        return lower;
    case MathFunction::round_to_zero:
        return value < 0.0 ? upper : lower;
    default:
        return value - lower < upper - value ? lower : upper;
    }
}

// mod() has the sign of the step, and rem() the sign of the value.
double remainder_of(MathFunction function, double value, double step) noexcept {
    if (!is_finite(value) || is_nan(step) || step == 0.0) {
        return not_a_number;
    }
    const bool same_sign = (value < 0.0) == (step < 0.0);
    if (!is_finite(step)) {
        return function == MathFunction::rem || same_sign || value == 0.0 ? value : not_a_number;
    }
    const double size = exact_remainder(size_of(value), size_of(step));
    const double rest = value < 0.0 ? -size : size;
    return function == MathFunction::rem || same_sign || size == 0.0 ? rest : rest + step;
}

double sine(double degrees) noexcept {
    return is_finite(degrees) ? sine_cosine(degrees).sine : not_a_number;
}

double cosine(double degrees) noexcept {
    return is_finite(degrees) ? sine_cosine(degrees).cosine : not_a_number;
}

double tangent(double degrees) noexcept {
    if (!is_finite(degrees)) {
        return not_a_number;
    }
    const SineCosine parts = sine_cosine(degrees);
    if (parts.cosine == 0.0) {
        return parts.sine > 0.0 ? infinity : -infinity;
    }
    return parts.sine / parts.cosine;
}

double root_of(double value) noexcept {
    if (is_nan(value) || value < 0.0) {
        return not_a_number;
    }
    if (value == 0.0 || !is_finite(value)) {
        return value;
    }
    // square_root() needs many steps far from 1: a power of 4 brings the
    // value near it.
    constexpr double four_power = 1152921504606846976.0;
    constexpr double two_power = 1073741824.0;
    double scale = 1.0;
    while (value > four_power) {
        value /= four_power;
        scale *= two_power;
    }
    while (value < 1.0 / four_power) {
        value *= four_power;
        scale /= two_power;
    }
    return square_root(value) * scale;
}

double logarithm(double value) noexcept {
    if (is_nan(value) || value < 0.0) {
        return not_a_number;
    }
    if (value == 0.0) {
        return -infinity;
    }
    if (!is_finite(value)) {
        return value;
    }
    // natural_logarithm() needs a normal number.
    constexpr double two_power = 18014398509481984.0;
    constexpr double exponent = 54.0;
    return value < std::numeric_limits<double>::min()
               ? natural_logarithm(value * two_power) - (exponent * ln_two)
               : natural_logarithm(value);
}

double power_of_e(double value) noexcept {
    constexpr double max_value = 709.782712893384;
    constexpr double min_value = -708.0;
    if (is_nan(value)) {
        return value;
    }
    if (value > max_value) {
        return infinity;
    }
    return value < min_value ? 0.0 : exponential(value);
}

// `base` to an integer power, by squares. This is exact for small integers.
double integer_power(double base, std::uint64_t exponent) noexcept {
    double result = 1.0;
    for (std::uint64_t rest = exponent; rest != 0; rest /= 2) {
        result = rest % 2 != 0 ? result * base : result;
        base *= base;
    }
    return result;
}

// The rules of pow() in IEEE 754 for 0, infinite values and NaN.
double power(double base, double exponent) noexcept {
    if (exponent == 0.0 || base == 1.0) {
        return 1.0;
    }
    if (is_nan(base) || is_nan(exponent)) {
        return not_a_number;
    }
    const double size = size_of(base);
    if (!is_finite(exponent)) {
        if (size == 1.0) {
            return 1.0;
        }
        return (size > 1.0) == (exponent > 0.0) ? infinity : 0.0;
    }
    constexpr double half = 0.5;
    const bool whole = floor_of(exponent) == exponent;
    const bool odd = whole && floor_of(exponent * half) != exponent * half;
    const double sign = base < 0.0 && odd ? -1.0 : 1.0;
    if (size == 0.0 || !is_finite(size)) {
        return (size == 0.0) == (exponent > 0.0) ? 0.0 : sign * infinity;
    }
    if (base < 0.0 && !whole) {
        return not_a_number;
    }
    constexpr double max_exact = 1024.0;
    if (whole && size_of(exponent) <= max_exact) {
        const double result = integer_power(size, static_cast<std::uint64_t>(size_of(exponent)));
        return sign * (exponent < 0.0 ? 1.0 / result : result);
    }
    return sign * power_of_e(exponent * logarithm(size));
}

// The length of a vector with these parts.
double hypotenuse(std::span<const double> arguments) noexcept {
    double largest = 0.0;
    bool has_nan = false;
    for (const double argument : arguments) {
        has_nan = has_nan || is_nan(argument);
        largest = std::max(largest, size_of(argument));
    }
    if (!is_finite(largest)) {
        return infinity;
    }
    if (has_nan) {
        return not_a_number;
    }
    if (largest == 0.0) {
        return 0.0;
    }
    // Parts of the largest size, so that a square is never infinite.
    double sum = 0.0;
    for (const double argument : arguments) {
        sum += (argument / largest) * (argument / largest);
    }
    return largest * root_of(sum);
}

// The angle of the vector (x, y) in degrees.
double angle(double y_value, double x_value) noexcept {
    if (is_nan(y_value) || is_nan(x_value)) {
        return not_a_number;
    }
    if (!is_finite(y_value) || !is_finite(x_value)) {
        // Only the infinite parts give the direction.
        const auto part = [](double value) noexcept {
            if (is_finite(value)) {
                return 0.0;
            }
            return value > 0.0 ? 1.0 : -1.0;
        };
        return angle_of(part(y_value), part(x_value));
    }
    return angle_of(y_value, x_value);
}

// The other side of a triangle with a long side of 1. NaN for a value that
// is not from -1 to 1.
double other_side(double side) noexcept {
    return root_of((1.0 - side) * (1.0 + side));
}

double progress_of(double value, double start, double end) noexcept {
    const double part = (value - start) / (end - start);
    return is_nan(part) ? part : std::clamp(part, 0.0, 1.0);
}

double sign_of(double value) noexcept {
    if (value == 0.0 || is_nan(value)) {
        return value;
    }
    return value > 0.0 ? 1.0 : -1.0;
}

} // namespace

std::string_view math_function_start(MathFunction function) noexcept {
    switch (function) {
    case MathFunction::min:
        return "min(";
    case MathFunction::max:
        return "max(";
    case MathFunction::clamp:
        return "clamp(";
    case MathFunction::round_nearest:
        return "round(";
    case MathFunction::round_up:
        return "round(up, ";
    case MathFunction::round_down:
        return "round(down, ";
    case MathFunction::round_to_zero:
        return "round(to-zero, ";
    case MathFunction::mod:
        return "mod(";
    case MathFunction::rem:
        return "rem(";
    case MathFunction::sin:
    case MathFunction::sin_of_number:
        return "sin(";
    case MathFunction::cos:
    case MathFunction::cos_of_number:
        return "cos(";
    case MathFunction::tan:
    case MathFunction::tan_of_number:
        return "tan(";
    case MathFunction::asin:
        return "asin(";
    case MathFunction::acos:
        return "acos(";
    case MathFunction::atan:
        return "atan(";
    case MathFunction::atan2:
        return "atan2(";
    case MathFunction::pow:
        return "pow(";
    case MathFunction::sqrt:
        return "sqrt(";
    case MathFunction::hypot:
        return "hypot(";
    case MathFunction::log:
        return "log(";
    case MathFunction::exp:
        return "exp(";
    case MathFunction::abs:
        return "abs(";
    case MathFunction::sign:
        return "sign(";
    case MathFunction::progress:
        return "progress(";
    }
    return {};
}

bool is_nan(double value) noexcept {
    return !(value <= infinity);
}

bool is_finite(double value) noexcept {
    return size_of(value) < infinity;
}

double apply_math(MathFunction function, std::span<const double> arguments) noexcept {
    const double first = arguments.front();
    switch (function) {
    case MathFunction::min:
        return least(arguments);
    case MathFunction::max:
        return greatest(arguments);
    case MathFunction::clamp: {
        // The minimum wins over the maximum.
        const double upper = least(arguments.subspan(1));
        return is_nan(first) || is_nan(upper) ? not_a_number : std::max(first, upper);
    }
    case MathFunction::round_nearest:
    case MathFunction::round_up:
    case MathFunction::round_down:
    case MathFunction::round_to_zero:
        return round_to_step(function, first, arguments[1]);
    case MathFunction::mod:
    case MathFunction::rem:
        return remainder_of(function, first, arguments[1]);
    case MathFunction::sin:
        return sine(first);
    case MathFunction::cos:
        return cosine(first);
    case MathFunction::tan:
        return tangent(first);
    case MathFunction::sin_of_number:
        return sine(first * degrees_per_radian);
    case MathFunction::cos_of_number:
        return cosine(first * degrees_per_radian);
    case MathFunction::tan_of_number:
        return tangent(first * degrees_per_radian);
    case MathFunction::asin:
        return angle(first, other_side(first));
    case MathFunction::acos:
        return angle(other_side(first), first);
    case MathFunction::atan:
        return angle(first, 1.0);
    case MathFunction::atan2:
        return angle(first, arguments[1]);
    case MathFunction::pow:
        return power(first, arguments[1]);
    case MathFunction::sqrt:
        return root_of(first);
    case MathFunction::hypot:
        return hypotenuse(arguments);
    case MathFunction::log:
        if (arguments.size() == 1) {
            return logarithm(first);
        }
        // The base 1 has no logarithm: NaN, as in Chrome.
        return arguments[1] == 1.0 ? std::numeric_limits<double>::quiet_NaN()
                                   : logarithm(first) / logarithm(arguments[1]);
    case MathFunction::exp:
        return power_of_e(first);
    case MathFunction::abs:
        return size_of(first);
    case MathFunction::sign:
        return sign_of(first);
    case MathFunction::progress:
        return progress_of(first, arguments[1], arguments[2]);
    }
    return not_a_number;
}

} // namespace rakit::ui
