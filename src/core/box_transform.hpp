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

// True for a box that overflow applies to: an element that is not an inline
// box with no atomic content (CSS Overflow 3, section 3: block containers
// and replaced boxes).
[[nodiscard]] inline bool takes_overflow(const Node& node, const Style& style) noexcept {
    return node.kind == NodeKind::element &&
           (style.display != Display::inline_level || is_replaced(node));
}

// True for a scroll container: a box that overflow applies to, with
// overflow hidden, scroll or auto on an axis. It clips its content and can
// scroll it; overflow: clip clips but does not scroll.
[[nodiscard]] inline bool is_scroll_container(const Node& node, const Style& style) noexcept {
    const OverflowAxes overflow = computed_overflow(style);
    const auto scrolls = [](Overflow value) noexcept {
        return value != Overflow::visible && value != Overflow::clip;
    };
    return takes_overflow(node, style) && (scrolls(overflow.x) || scrolls(overflow.y));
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
