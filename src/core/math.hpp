#pragma once

#include <cstdint>

namespace rakit::ui {

// Math functions of the core, which has no <cmath>. They use only + - * /,
// so they give the same results with each compiler and standard library, and
// the draw list of a test is the same on each platform.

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

} // namespace rakit::ui
