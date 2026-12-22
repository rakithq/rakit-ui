#pragma once

#include "core/color.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/style.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The value of one animatable property, apart from the rest of a style.
// Each property uses only its own fields.
struct AnimatedValue {
    // A color property, with currentcolor resolved. accent-color: the color
    // when `flag` is false.
    Color color{};
    // A length property, a corner radius (horizontal, vertical), the
    // transform origin or the background position (x, y). The background
    // position is from the left and top sides: a mixed length when the
    // author gave a right or bottom side.
    std::array<Length, 2> lengths{pixels(0.0F), pixels(0.0F)};
    // opacity, flex-grow, flex-shrink, font-size and the border widths.
    float number = 0.0F;
    LineHeight line_height{.value = 0.0F, .type = LineHeightType::normal};
    // accent-color: auto.
    bool flag = false;
    // The part of currentcolor in a color, from 0 to 1: the value is `color`
    // mixed with the color of the element, which can change in each frame
    // (CSS Color 5, color-mix()). 1 for currentcolor, which has no
    // transition of its own.
    float current = 0.0F;
    // Not 0: the part `current` is not currentcolor but this color-mix()
    // with currentcolor (see ColorMixes), which follows the color too. A
    // shadow has it in its color.
    std::uint16_t mix = 0;
    // The number of transform functions or shadows.
    std::uint8_t count = 0;
    std::array<TransformFunction, max_transform_functions> transforms{};
    // A text shadow has no spread and is not inset.
    std::array<BoxShadow, max_box_shadows> shadows{};
    // The part of currentcolor in the color of each shadow, as `current`.
    std::array<float, max_box_shadows> shadow_current{};
};

// The value that a running transition or animation gives a property: it wins
// over the declarations of the element.
struct StyleOverride {
    NodeIndex node = no_node;
    Property property = Property::font_size;
    AnimatedValue value;
};

// A property of a node.
struct NodeProperty {
    NodeIndex node = no_node;
    Property property = Property::font_size;

    friend auto operator<=>(const NodeProperty&, const NodeProperty&) noexcept = default;
};

// True when the element and each of its parents have a display other than
// none in `styles`: only such an element can have transitions and
// animations.
bool is_rendered(const Dom& dom, std::span<const Style> styles, NodeIndex node) noexcept;

// True for a property that a transition or an animation can change.
bool is_animatable(Property property) noexcept;

// True for an animatable property that changes the layout, not only the
// look of the boxes.
bool changes_layout(Property property) noexcept;

// True when two styles of a node give the same layout: they can differ only
// in properties that change the look of the boxes, such as colors, opacity,
// shadows and transforms, and in the sounds.
bool same_layout(const Style& before, const Style& after) noexcept;

// True for an animatable property that other values of the element and of
// its children depend on, for example em on font-size: the cascade must
// compute the styles again when it changes.
bool needs_cascade(Property property) noexcept;

// True for an animatable property that children inherit, other than the
// ones that need the cascade. A changed value goes to the children that
// inherit it.
bool is_inherited_paint(Property property) noexcept;

// The value of `property` in `style`.
AnimatedValue read_animated(Property property, const Style& style) noexcept;

// Sets `property` of `style` to `value`. `mixes` has the color-mix() values
// of the style. A border width snaps to the device pixels of `pixel_ratio`,
// as a browser computes it.
void write_animated(Property property, const AnimatedValue& value, ColorMixResolver& mixes,
                    Style& style, float pixel_ratio = 1.0F) noexcept;

// True when two values of `property` are the same computed value.
bool same_animated(Property property, const AnimatedValue& first,
                   const AnimatedValue& second) noexcept;

// Makes two values of `property` ready for interpolate(): a color-mix()
// with currentcolor in `from` becomes the color that it has now, shadow
// lists get
// the same length, and transform lists with other functions become a 2D
// matrix after their common start. A percentage in a translate that goes
// into a matrix is a part of the border box size `width` x `height`. Two
// lengths with a formula get one formula in `formulas`, which has the
// formulas of both values, so that interpolate() needs no memory. Gives
// false when the values cannot mix: then the property changes at once. Gives
// Error::out_of_memory when the host has no memory.
std::expected<bool, Error> prepare_interpolation(Property property, AnimatedValue& from,
                                                 AnimatedValue& goal, float width, float height,
                                                 LengthFormulas& formulas) noexcept;

// The value at `progress` between two prepared values: 0 gives `from` and 1
// gives `goal`. A progress out of 0 to 1 (from a cubic-bezier() that goes
// past its ends) gives a value past the ends, kept in the range of the
// property.
AnimatedValue interpolate(Property property, const AnimatedValue& from, const AnimatedValue& goal,
                          double progress) noexcept;

// Keeps the formula of each length of `value` in a sweep of `formulas`.
void keep_formulas(const AnimatedValue& value, LengthFormulas& formulas) noexcept;

} // namespace rakit::ui
