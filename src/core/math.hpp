#pragma once

#include <bit>
#include <cstdint>
#include <expected>
#include <limits>

namespace rakit::ui {

// Math functions of the core, which has no <cmath>. They use only + - * /,
// so they give the same results with each compiler and standard library, and
// the draw list of a test is the same on each platform.

// NOLINTBEGIN(modernize-use-std-numbers): <numbers> is not one of the headers
// that the core can use (docs/coding-conventions.md, section 3).
constexpr double sqrt_two = 1.4142135623730951;
constexpr double ln_two = 0.6931471805599453;
// NOLINTEND(modernize-use-std-numbers)

constexpr double degrees_per_radian = 57.29577951308232;

// The size of a number with no sign.
constexpr double size_of(double value) noexcept {
    return value < 0.0 ? -value : value;
}

// The largest integer that is not above `value`. NaN stays NaN.
constexpr double floor_of(double value) noexcept {
    // A double of this size and above has no fraction. Also true for NaN.
    constexpr double max_fraction = 4503599627370496.0;
    if (!(size_of(value) < max_fraction)) {
        return value;
    }
    const auto whole = static_cast<double>(static_cast<std::int64_t>(value));
    return whole > value ? whole - 1.0 : whole;
}

// The square root of a number that is 0 or more: Newton steps from a first
// value that is 1 or the number. 0 for a negative number or NaN.
constexpr double square_root(double value) noexcept {
    if (!(value > 0.0)) {
        return 0.0;
    }
    constexpr double half = 0.5;
    double root = value > 1.0 ? value : 1.0;
    // Each step halves the error at least, and doubles the correct digits
    // near the root. 64 steps reach the root from 2^64 and more.
    constexpr int max_steps = 64;
    for (int step = 0; step < max_steps; ++step) {
        const double next = half * (root + (value / root));
        if (next >= root) {
            break;
        }
        root = next;
    }
    return root;
}

// The natural logarithm of a number above 0. The number must be a normal
// double.
constexpr double natural_logarithm(double value) noexcept {
    constexpr unsigned mantissa_bits = 52;
    constexpr std::uint64_t exponent_mask = 0x7FF;
    constexpr std::uint64_t exponent_bias = 1023;
    constexpr double half = 0.5;
    // value = part * 2^exponent, with a part from sqrt(1/2) to sqrt(2).
    const auto bits = std::bit_cast<std::uint64_t>(value);
    auto exponent = static_cast<double>((bits >> mantissa_bits) & exponent_mask) -
                    static_cast<double>(exponent_bias);
    auto part = std::bit_cast<double>((bits & ~(exponent_mask << mantissa_bits)) |
                                      (exponent_bias << mantissa_bits));
    if (part > sqrt_two) {
        part *= half;
        exponent += 1.0;
    }
    // ln(part) = 2 atanh((part - 1) / (part + 1)): |ratio| is below 0.172,
    // so the terms after ratio^23 are below 1e-18.
    const double ratio = (part - 1.0) / (part + 1.0);
    const double square = ratio * ratio;
    double term = ratio;
    double sum = ratio;
    constexpr int terms = 11;
    for (int index = 1; index <= terms; ++index) {
        term *= square;
        sum += term / static_cast<double>((2 * index) + 1);
    }
    return (exponent * ln_two) + sum + sum;
}

// e to the power `value`. The smallest and the largest normal double limit
// the result.
constexpr double exponential(double value) noexcept {
    constexpr double half = 0.5;
    constexpr double max_value = 709.0;
    constexpr double min_value = -708.0;
    double limited = value < max_value ? value : max_value;
    limited = limited > min_value ? limited : min_value;
    // e^value = 2^exponent * e^rest, with a rest from -ln(2)/2 to ln(2)/2.
    const double steps = limited / ln_two;
    const auto exponent = static_cast<std::int64_t>(steps < 0.0 ? steps - half : steps + half);
    const double rest = limited - (static_cast<double>(exponent) * ln_two);
    // Taylor series: the terms after rest^14 are below 1e-18.
    double term = 1.0;
    double sum = 1.0;
    constexpr int terms = 14;
    for (int index = 1; index <= terms; ++index) {
        term *= rest / static_cast<double>(index);
        sum += term;
    }
    constexpr unsigned mantissa_bits = 52;
    constexpr std::int64_t exponent_bias = 1023;
    return sum * std::bit_cast<double>(static_cast<std::uint64_t>(exponent + exponent_bias)
                                       << mantissa_bits);
}

// `base` to the power `exponent`, for an exponent above 0. A negative base
// gives the negative of the power of its size, as the curves of the CSS
// color spaces need. NaN gives 0.
constexpr double signed_power(double base, double exponent) noexcept {
    const double size = base < 0.0 ? -base : base;
    // Also true for NaN.
    if (!(size >= std::numeric_limits<double>::min())) {
        return 0.0;
    }
    const double power = exponential(natural_logarithm(size) * exponent);
    return base < 0.0 ? -power : power;
}

struct SineCosine {
    double sine;
    double cosine;
};

// The sine and cosine of an angle in degrees. A multiple of 90 degrees gives
// exactly 0, 1 or -1.
constexpr SineCosine sine_cosine(double degrees) noexcept {
    constexpr double quarter_turn = 90.0;
    constexpr double radians_per_degree = 0.017453292519943295;
    constexpr double max_turns = 1e15;
    constexpr double half = 0.5;
    // Also false for NaN.
    const bool in_range = degrees > -max_turns && degrees < max_turns;
    if (!in_range) {
        return SineCosine{.sine = 0.0, .cosine = 1.0};
    }
    // The nearest multiple of 90 degrees, and the rest from -45 to 45.
    const double quarters = degrees / quarter_turn;
    auto quadrant = static_cast<std::int64_t>(quarters < 0.0 ? quarters - half : quarters + half);
    const double rest =
        (degrees - (static_cast<double>(quadrant) * quarter_turn)) * radians_per_degree;
    // Taylor series: for |x| <= pi / 4, the terms after x^17 are below 1e-18.
    const double square = rest * rest;
    double sine = rest;
    double cosine = 1.0;
    double term_sine = rest;
    double term_cosine = 1.0;
    constexpr int terms = 9;
    for (int index = 1; index <= terms; ++index) {
        const auto twice = static_cast<double>(2 * index);
        term_sine *= -square / (twice * (twice + 1.0));
        term_cosine *= -square / ((twice - 1.0) * twice);
        sine += term_sine;
        cosine += term_cosine;
    }
    constexpr std::int64_t quadrants = 4;
    quadrant %= quadrants;
    if (quadrant < 0) {
        quadrant += quadrants;
    }
    switch (quadrant) {
    case 1:
        return SineCosine{.sine = cosine, .cosine = -sine};
    case 2:
        return SineCosine{.sine = -sine, .cosine = -cosine};
    case 3:
        return SineCosine{.sine = -cosine, .cosine = sine};
    default:
        return SineCosine{.sine = sine, .cosine = cosine};
    }
}

// The angle of the vector (x, y) in degrees, from -180 to 180, as atan2
// gives it: 0 along x, 90 along y. 0 for the zero vector.
constexpr double angle_of(double y_value, double x_value) noexcept {
    constexpr double half_turn = 180.0;
    constexpr double quarter_turn = 90.0;
    const double x_size = x_value < 0.0 ? -x_value : x_value;
    const double y_size = y_value < 0.0 ? -y_value : y_value;
    // Also true for NaN.
    if (!(x_size > 0.0) && !(y_size > 0.0)) {
        return 0.0;
    }
    const bool steep = y_size > x_size;
    const double ratio = steep ? x_size / y_size : y_size / x_size;
    // atan(z) = 2 atan(z / (1 + sqrt(1 + z^2))): two halvings bring the
    // ratio below tan(11.25 degrees), where the series is fast.
    double small = ratio / (1.0 + square_root(1.0 + (ratio * ratio)));
    small = small / (1.0 + square_root(1.0 + (small * small)));
    const double square = small * small;
    double term = small;
    double sum = small;
    constexpr int terms = 14;
    for (int index = 1; index <= terms; ++index) {
        term *= -square;
        sum += term / static_cast<double>((2 * index) + 1);
    }
    // Two halvings: the angle is four times the angle of `small`.
    constexpr double halvings_factor = 4.0;
    double degrees = halvings_factor * sum * degrees_per_radian;
    if (steep) {
        degrees = quarter_turn - degrees;
    }
    if (x_value < 0.0) {
        degrees = half_turn - degrees;
    }
    return y_value < 0.0 ? -degrees : degrees;
}

// A point in px.
struct Point {
    double x = 0.0;
    double y = 0.0;
};

// A 2D affine transform, as CSS matrix(a, b, c, d, e, f): a point (x, y)
// goes to (a x + c y + e, b x + d y + f).
struct Affine {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double e = 0.0;
    double f = 0.0;

    [[nodiscard]] constexpr bool is_identity() const noexcept {
        return is_translation() && e == 0.0 && f == 0.0;
    }
    // True when the transform only moves points.
    [[nodiscard]] constexpr bool is_translation() const noexcept {
        return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0;
    }
    // True when lines along the axes stay along the axes: no rotation other
    // than by a multiple of 90 degrees.
    [[nodiscard]] constexpr bool is_axis_aligned() const noexcept {
        return (b == 0.0 && c == 0.0) || (a == 0.0 && d == 0.0);
    }
    [[nodiscard]] constexpr double x_of(double x_position, double y_position) const noexcept {
        return (a * x_position) + (c * y_position) + e;
    }
    [[nodiscard]] constexpr double y_of(double x_position, double y_position) const noexcept {
        return (b * x_position) + (d * y_position) + f;
    }
};

// The transform that applies `second` first, then `first`.
constexpr Affine operator*(const Affine& first, const Affine& second) noexcept {
    return Affine{
        .a = (first.a * second.a) + (first.c * second.b),
        .b = (first.b * second.a) + (first.d * second.b),
        .c = (first.a * second.c) + (first.c * second.d),
        .d = (first.b * second.c) + (first.d * second.d),
        .e = (first.a * second.e) + (first.c * second.f) + first.e,
        .f = (first.b * second.e) + (first.d * second.f) + first.f,
    };
}

// The reason why a transform has no inverse: it puts all points on one line
// or on one point, as scale(0) does, or so near to one that its inverse is
// too large for a double.
enum class NoInverse : std::uint8_t {
    singular,
};

// The transform that moves each point back to where `transform` took it from.
constexpr std::expected<Affine, NoInverse> inverse(const Affine& transform) noexcept {
    const double determinant = (transform.a * transform.d) - (transform.b * transform.c);
    // Below the smallest normal double, the inverse can be too large for a
    // double. The comparison is also false for NaN.
    constexpr double smallest = std::numeric_limits<double>::min();
    const double size = determinant < 0.0 ? -determinant : determinant;
    if (!(size >= smallest)) {
        return std::unexpected(NoInverse::singular);
    }
    const double reciprocal = 1.0 / determinant;
    return Affine{
        .a = transform.d * reciprocal,
        .b = -transform.b * reciprocal,
        .c = -transform.c * reciprocal,
        .d = transform.a * reciprocal,
        .e = ((transform.c * transform.f) - (transform.d * transform.e)) * reciprocal,
        .f = ((transform.b * transform.e) - (transform.a * transform.f)) * reciprocal,
    };
}

constexpr Affine translation(double horizontal, double vertical) noexcept {
    return Affine{.a = 1.0, .b = 0.0, .c = 0.0, .d = 1.0, .e = horizontal, .f = vertical};
}

constexpr Affine scaling(double horizontal, double vertical) noexcept {
    return Affine{.a = horizontal, .b = 0.0, .c = 0.0, .d = vertical, .e = 0.0, .f = 0.0};
}

// A rotation by `degrees`, clockwise on the screen, where y goes down.
constexpr Affine rotation(double degrees) noexcept {
    const SineCosine angle = sine_cosine(degrees);
    return Affine{
        .a = angle.cosine,
        .b = angle.sine,
        .c = -angle.sine,
        .d = angle.cosine,
        .e = 0.0,
        .f = 0.0,
    };
}

} // namespace rakit::ui
