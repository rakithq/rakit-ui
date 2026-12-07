#pragma once

#include "core/dom.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/math.hpp"
#include "core/style.hpp"

namespace rakit::ui {

// True when paint draws the box of `node` with its CSS transform. A
// transform does not apply to an inline box that is not atomic (CSS
// Transforms 1, section 3): paint draws such a box as parts of its lines.
[[nodiscard]] inline bool takes_transform(const Node& node, const Style& style) noexcept {
    return style.transform_count != 0 &&
           (style.display != Display::inline_level || is_replaced(node));
}

// The CSS transform of a box: its functions in order, around the transform
// origin. Paint and hit tests both use it, so that the pointer finds an
// element where the draw list shows it.
Affine box_transform(const LayoutBox& box, const Style& style) noexcept;

} // namespace rakit::ui
