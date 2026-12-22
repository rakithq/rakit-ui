#pragma once

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/easing.hpp"
#include "core/host_allocator.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>

namespace rakit::ui {

// The value of one property in one keyframe, computed for one element.
struct KeyframeValue {
    Property property = Property::font_size;
    // The place in the animation, from 0 to 1.
    float offset = 0.0F;
    // The number of the keyframe in its rule plus one, or 0 for the value
    // that the element has with no animation: it takes the place of a
    // keyframe at 0% or 100% that does not have the property.
    std::uint32_t keyframe = 0;
    // The timing function to the next keyframe. When it has no tokens, the
    // one of the animation counts.
    ListTokens timing{};
    Easing easing;
    AnimatedValue value;
};

// One animation of an element: an item of animation-name with an @keyframes
// rule.
struct ElementAnimation {
    NodeIndex node = no_node;
    // The place in animation-name.
    std::uint32_t item = 0;
    // The items of all animation longhands for this place.
    AnimationItem settings;
    // The value of animation-timing-function and the place in it, for the
    // points of linear().
    ListTokens timing{};
    std::uint32_t timing_item = 0;
    // In KeyframeSet::values, in the order of the properties and their
    // offsets. Each property has a value at 0 and at 1.
    std::uint32_t first_value = 0;
    std::uint32_t value_count = 0;
};

// The animations that the styles of a document give to its elements.
struct KeyframeSet {
    explicit KeyframeSet(const HostAllocator& allocator) noexcept
        : animations(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          values(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    [[nodiscard]] std::span<const KeyframeValue>
    values_of(const ElementAnimation& animation) const noexcept {
        return values.span().subspan(animation.first_value, animation.value_count);
    }

    // The animation of the place `item` in animation-name of `node`, or null.
    [[nodiscard]] const ElementAnimation* find(NodeIndex node, std::uint32_t item) const noexcept {
        const auto found = std::ranges::lower_bound(
            animations.span(), std::pair(node, item), {},
            [](const ElementAnimation& each) noexcept { return std::pair(each.node, each.item); });
        return found != animations.span().end() && found->node == node && found->item == item
                   ? &*found
                   : nullptr;
    }

    // Keeps the formulas of the values in a sweep.
    void keep_formulas(LengthFormulas& formulas) const noexcept {
        for (const KeyframeValue& value : values.span()) {
            rakit::ui::keep_formulas(value.value, formulas);
        }
    }

    // In the order of the nodes and their items.
    Array<ElementAnimation> animations;
    Array<KeyframeValue> values;
};

} // namespace rakit::ui
