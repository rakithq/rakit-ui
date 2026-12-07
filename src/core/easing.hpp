#pragma once

#include "core/css_tokenizer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The kinds of a timing function (CSS Easing 2).
enum class EasingKind : std::uint8_t {
    cubic_bezier,
    steps,
    linear_points,
};

// The keyword that an author wrote for a timing function, so that the
// computed value gives it back as a browser does. none for a function.
enum class EasingKeyword : std::uint8_t {
    none,
    linear,
    ease,
    ease_in,
    ease_out,
    ease_in_out,
    step_start,
    step_end,
};

// The <step-position> of steps().
enum class StepPosition : std::uint8_t {
    jump_start,
    jump_end,
    jump_none,
    jump_both,
    start,
    end,
};

// One point of linear(): an output and an input in percent.
struct LinearPoint {
    float output;
    float input;
};

// The most points of one linear() function that the library keeps.
constexpr std::size_t max_linear_points = 128;

// The points of a linear() function, with each input filled in.
struct LinearPoints {
    std::array<LinearPoint, max_linear_points> points{};
    std::size_t count = 0;

    [[nodiscard]] std::span<const LinearPoint> span() const noexcept {
        return std::span(points).first(count);
    }
};

// The control points of ease, the initial timing function.
constexpr std::array<float, 4> ease_curve = {0.25F, 0.1F, 0.25F, 1.0F};

// A timing function. linear() keeps its points out of this struct.
struct Easing {
    EasingKind kind = EasingKind::cubic_bezier;
    EasingKeyword keyword = EasingKeyword::ease;
    // cubic-bezier(): x1, y1, x2 and y2.
    std::array<float, 4> bezier = ease_curve;
    // steps(): the number of intervals and the step position.
    std::uint32_t steps = 1;
    StepPosition position = StepPosition::end;
};

// Why a timing function is not valid.
enum class EasingError : std::uint8_t {
    invalid,
    // linear() with more than max_linear_points points.
    too_many_points,
};

// Reads a timing function from one component of a value: a keyword or a
// function with its arguments. With `points`, a linear() function writes its
// points there; without, the call only checks the value.
std::expected<Easing, EasingError> parse_easing(std::span<const Token> component,
                                                LinearPoints* points) noexcept;

// The output progress of a timing function for an input progress from 0 to
// 1. `points` are the points of a linear() function.
double evaluate_easing(const Easing& easing, std::span<const LinearPoint> points,
                       double input) noexcept;

} // namespace rakit::ui
