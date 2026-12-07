#pragma once

#include "core/layout.hpp"
#include "core/math.hpp"
#include "core/style.hpp"

namespace rakit::ui {

// The resolved value of a length that can be a percentage of `size`.
double resolve_length(Length length, double size) noexcept;

// True when the box of an element with `style` takes its CSS transform.
// A transform does not apply to an inline box (CSS Transforms 1, section 3).
[[nodiscard]] constexpr bool has_box_transform(const Style& style) noexcept {
    return style.transform_count != 0 && style.display != Display::inline_level;
}

// The CSS transform of a box: its functions in order, around the transform
// origin. Paint and hit tests both use it, so that the pointer finds an
// element where the draw list shows it.
Affine box_transform(const LayoutBox& box, const Style& style) noexcept;

} // namespace rakit::ui
