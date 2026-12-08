#pragma once

#include "core/dom.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/math.hpp"
#include "core/style.hpp"

#include <array>
#include <cstddef>

namespace rakit::ui {

// True when paint draws the box of `node` with its CSS transform. A
// transform does not apply to an inline box that is not atomic (CSS
// Transforms 1, section 3): paint draws such a box as parts of its lines.
[[nodiscard]] inline bool takes_transform(const Node& node, const Style& style) noexcept {
    return style.transform_count != 0 &&
           (style.display != Display::inline_level || is_replaced(node));
}

// True for a box that holds the absolute boxes in it: a positioned box, or
// a box with a transform (CSS Transforms 1, section 3).
[[nodiscard]] inline bool holds_absolute_boxes(const Node& node, const Style& style) noexcept {
    return style.position != Positioning::static_value || takes_transform(node, style);
}

// The number of radii in rkui_rounded_rect.radii: two for each corner.
constexpr std::size_t radius_count = 2 * corner_count;

// The used radii of the corners of a box in px, in the order of
// rkui_rounded_rect.radii: top left x and y, top right, bottom right, bottom
// left.
std::array<float, radius_count> used_radii(const LayoutBox& box, const Style& style) noexcept;

// The radii of the padding box: the radii of the border box less the
// borders (CSS Backgrounds 3, section 5.3), in the same order.
std::array<float, radius_count> padding_radii(const LayoutBox& box, const Style& style) noexcept;

// The CSS transform of a box: its functions in order, around the transform
// origin. Paint and hit tests both use it, so that the pointer finds an
// element where the draw list shows it.
Affine box_transform(const LayoutBox& box, const Style& style) noexcept;

} // namespace rakit::ui
