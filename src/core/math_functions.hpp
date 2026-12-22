#pragma once

#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/host_allocator.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <expected>
#include <span>

namespace rakit::ui {

// The memory of resolve_math(). One object can work for many values, so that
// most values need no new memory.
struct MathScratch {
    MathScratch(const HostAllocator& allocator, rkui_memory_tag tag) noexcept
        : tokens(allocator, tag), lengths(allocator, tag), steps(allocator, tag) {}

    Array<Token> tokens;
    Array<Length> lengths;
    Array<FormulaStep> steps;
};

// A value with no math functions. It lives in the MathScratch until the next
// value.
struct MathValue {
    std::span<const Token> tokens;
    // For ValueContext::math_lengths.
    std::span<const Length> lengths;
};

// True when `value` has a math function of CSS Values 4 at any depth:
// calc(), min(), max(), clamp(), round() and the others.
bool has_math(std::span<const Token> value) noexcept;

// Computes each math function in `value`, also in the arguments of another
// function, and puts one token with its result in its place: a number, a
// percentage, a dimension in px, deg or s, or a math_length for a length
// that needs its percentage basis. Such a token has `computed` set. The
// formulas of these lengths go into `context.formulas`; with no table (null)
// for a check of a value, they get the number 0. Gives ValueResult::invalid
// for a math function that is not valid, and ValueResult::out_of_memory.
std::expected<MathValue, ValueResult> resolve_math(std::span<const Token> value,
                                                   const ValueContext& context,
                                                   MathScratch& scratch) noexcept;

} // namespace rakit::ui
