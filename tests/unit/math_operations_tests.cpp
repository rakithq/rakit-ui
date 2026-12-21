// Unit tests of the operations of the CSS math functions: numbers in,
// numbers out. The expected values are the results of the C++ standard
// library, or the rules of CSS Values 4, section 10.9.
#include "core/math_operations.hpp"
#include "rakit_test.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <span>
#include <utility>

using rakit::ui::apply_math;
using rakit::ui::is_nan;
using rakit::ui::MathFunction;

namespace {

constexpr double infinity = std::numeric_limits<double>::infinity();
constexpr double not_a_number = std::numeric_limits<double>::quiet_NaN();

double apply(MathFunction function, std::initializer_list<double> arguments) {
    return apply_math(function, std::span(arguments.begin(), arguments.size()));
}

// True when the numbers are the same to 12 digits, both infinite with the
// same sign, or both NaN.
bool same(double actual, double expected) {
    if (std::isnan(expected) || std::isinf(expected) || std::isnan(actual)) {
        return std::isnan(expected) ? std::isnan(actual) : actual == expected;
    }
    const bool close = std::abs(actual - expected) <= 1e-12 * std::max(1.0, std::abs(expected));
    if (!close) {
        std::printf("%.17g is not %.17g\n", actual, expected);
    }
    return close;
}

double radians(double angle) {
    return angle * std::acos(-1.0) / 180.0;
}

double degrees(double angle) {
    return angle * 180.0 / std::acos(-1.0);
}

constexpr std::array<double, 15> some_values = {
    -1000.3, -90.5, -3.0, -0.75, -1e-9,   0.0,   1e-9,    0.3,
    1.0,     2.5,   47.0, 89.0,  123.456, 720.1, 1000.25,
};

} // namespace

TEST_CASE("sine, cosine and arc tangent give the values of the standard library") {
    for (const double value : some_values) {
        CHECK(same(apply(MathFunction::sin, {value}), std::sin(radians(value))));
        CHECK(same(apply(MathFunction::cos, {value}), std::cos(radians(value))));
        CHECK(same(apply(MathFunction::sin_of_number, {value}), std::sin(value)));
        CHECK(same(apply(MathFunction::cos_of_number, {value}), std::cos(value)));
        CHECK(same(apply(MathFunction::atan, {value}), degrees(std::atan(value))));
    }
}

TEST_CASE("arc sine and arc cosine give the values of the standard library") {
    for (const double value : {-1.0, -0.99, -0.5, 0.0, 0.25, 0.7071, 1.0}) {
        CHECK(same(apply(MathFunction::asin, {value}), degrees(std::asin(value))));
        CHECK(same(apply(MathFunction::acos, {value}), degrees(std::acos(value))));
    }
}

TEST_CASE("roots, logarithms and powers of e give the values of the standard library") {
    for (const double value : some_values) {
        CHECK(same(apply(MathFunction::sqrt, {value}), std::sqrt(value)));
        CHECK(same(apply(MathFunction::log, {value}), std::log(value)));
        CHECK(same(apply(MathFunction::hypot, {value, 3.0, -4.0}),
                   std::sqrt((value * value) + 25.0)));
    }
    for (const double value : {-800.0, -20.0, -1.0, 0.0, 0.5, 1.0, 10.0, 700.0}) {
        CHECK(same(apply(MathFunction::exp, {value}), std::exp(value)));
    }
}

TEST_CASE("operations with two numbers give the values of the standard library") {
    for (const double value : some_values) {
        for (const double other : {-7.5, -1.0, 0.5, 3.0}) {
            CHECK(same(apply(MathFunction::pow, {value, other}), std::pow(value, other)));
            CHECK(same(apply(MathFunction::rem, {value, other}), std::fmod(value, other)));
            CHECK(same(apply(MathFunction::atan2, {value, other}),
                       degrees(std::atan2(value, other))));
        }
    }
}

TEST_CASE("trigonometry gives exact values at the multiples of 90 degrees") {
    CHECK(apply(MathFunction::sin, {180.0}) == 0.0);
    CHECK(apply(MathFunction::sin, {90.0}) == 1.0);
    CHECK(apply(MathFunction::sin, {-90.0}) == -1.0);
    CHECK(apply(MathFunction::cos, {90.0}) == 0.0);
    CHECK(apply(MathFunction::cos, {180.0}) == -1.0);
    CHECK(apply(MathFunction::tan, {45.0}) == 1.0);
    CHECK(apply(MathFunction::tan, {90.0}) == infinity);
    CHECK(apply(MathFunction::tan, {-90.0}) == -infinity);
    CHECK(apply(MathFunction::tan, {180.0}) == 0.0);
}

TEST_CASE("math operations with infinite numbers and NaN follow the rules of CSS") {
    for (const MathFunction function :
         {MathFunction::sin, MathFunction::cos, MathFunction::tan, MathFunction::sin_of_number}) {
        CHECK(is_nan(apply(function, {infinity})));
        CHECK(is_nan(apply(function, {not_a_number})));
    }
    CHECK(is_nan(apply(MathFunction::asin, {1.01})));
    CHECK(is_nan(apply(MathFunction::acos, {-1.01})));
    CHECK(same(apply(MathFunction::atan, {infinity}), 90.0));
    CHECK(same(apply(MathFunction::atan, {-infinity}), -90.0));
    CHECK(is_nan(apply(MathFunction::sqrt, {-1.0})));
    CHECK(apply(MathFunction::sqrt, {infinity}) == infinity);
    CHECK(apply(MathFunction::log, {0.0}) == -infinity);
    CHECK(apply(MathFunction::log, {infinity}) == infinity);
    CHECK(is_nan(apply(MathFunction::log, {-1.0})));
    CHECK(apply(MathFunction::exp, {infinity}) == infinity);
    CHECK(apply(MathFunction::exp, {-infinity}) == 0.0);
    CHECK(apply(MathFunction::hypot, {1.0, -infinity}) == infinity);
    CHECK(apply(MathFunction::pow, {0.0, 0.0}) == 1.0);
    CHECK(apply(MathFunction::pow, {0.0, -1.0}) == infinity);
    CHECK(is_nan(apply(MathFunction::pow, {-8.0, 0.5})));
    CHECK(is_nan(apply(MathFunction::min, {1.0, not_a_number})));
    CHECK(is_nan(apply(MathFunction::max, {not_a_number, 1.0})));
    CHECK(is_nan(apply(MathFunction::clamp, {0.0, not_a_number, 1.0})));
    CHECK(apply(MathFunction::max, {-infinity, 3.0}) == 3.0);
}

TEST_CASE("round() goes to the multiple that its strategy names") {
    // The value, the step and the result.
    using RoundCase = std::pair<MathFunction, std::array<double, 3>>;
    constexpr std::array<RoundCase, 20> cases = {
        {
            {MathFunction::round_nearest, {23.0, 10.0, 20.0}},
            {MathFunction::round_nearest, {25.0, 10.0, 30.0}},
            {MathFunction::round_nearest, {-25.0, 10.0, -20.0}},
            {MathFunction::round_nearest, {-26.0, 10.0, -30.0}},
            {MathFunction::round_nearest, {23.0, -10.0, 20.0}},
            {MathFunction::round_nearest, {30.0, 10.0, 30.0}},
            {MathFunction::round_nearest, {23.0, 0.0, not_a_number}},
            {MathFunction::round_nearest, {23.0, infinity, 0.0}},
            {MathFunction::round_nearest, {infinity, 10.0, infinity}},
            {MathFunction::round_nearest, {infinity, infinity, not_a_number}},
            {MathFunction::round_up, {21.0, 10.0, 30.0}},
            {MathFunction::round_up, {-21.0, 10.0, -20.0}},
            {MathFunction::round_up, {23.0, infinity, infinity}},
            {MathFunction::round_up, {-23.0, infinity, 0.0}},
            {MathFunction::round_down, {29.0, 10.0, 20.0}},
            {MathFunction::round_down, {-21.0, 10.0, -30.0}},
            {MathFunction::round_down, {-23.0, infinity, -infinity}},
            {MathFunction::round_to_zero, {29.0, 10.0, 20.0}},
            {MathFunction::round_to_zero, {-29.0, 10.0, -20.0}},
            {MathFunction::round_to_zero, {-29.0, infinity, 0.0}},
        },
    };
    for (const auto& [function, numbers] : cases) {
        CHECK(same(apply(function, {numbers[0], numbers[1]}), numbers[2]));
    }
}

TEST_CASE("mod() has the sign of the step, and rem() the sign of the value") {
    CHECK(apply(MathFunction::mod, {-18.0, 5.0}) == 2.0);
    CHECK(apply(MathFunction::mod, {18.0, -5.0}) == -2.0);
    CHECK(apply(MathFunction::rem, {-18.0, 5.0}) == -3.0);
    CHECK(apply(MathFunction::rem, {18.0, -5.0}) == 3.0);
    CHECK(apply(MathFunction::mod, {18.0, infinity}) == 18.0);
    CHECK(is_nan(apply(MathFunction::mod, {-18.0, infinity})));
    CHECK(apply(MathFunction::rem, {-18.0, infinity}) == -18.0);
    CHECK(is_nan(apply(MathFunction::mod, {18.0, 0.0})));
    CHECK(is_nan(apply(MathFunction::rem, {infinity, 5.0})));
}

TEST_CASE("the other math operations give the values of a browser") {
    CHECK(apply(MathFunction::clamp, {10.0, 5.0, 3.0}) == 10.0);
    CHECK(apply(MathFunction::clamp, {1.0, 5.0, 3.0}) == 3.0);
    CHECK(apply(MathFunction::abs, {-4.0}) == 4.0);
    CHECK(apply(MathFunction::sign, {-4.0}) == -1.0);
    CHECK(apply(MathFunction::sign, {0.0}) == 0.0);
    CHECK(same(apply(MathFunction::log, {8.0, 2.0}), 3.0));
    CHECK(apply(MathFunction::progress, {2.0, 0.0, 8.0}) == 0.25);
    CHECK(apply(MathFunction::progress, {9.0, 0.0, 8.0}) == 1.0);
    CHECK(apply(MathFunction::progress, {-9.0, 0.0, 8.0}) == 0.0);
    CHECK(is_nan(apply(MathFunction::progress, {5.0, 5.0, 5.0})));
}
