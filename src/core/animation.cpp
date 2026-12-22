#include "core/animation.hpp"

#include "core/color.hpp"
#include "core/color_mixes.hpp"
#include "core/color_space.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/math.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {
namespace {

// How a property keeps its value in AnimatedValue.
enum class ValueKind : std::uint8_t {
    none,
    color,
    accent,
    length,
    number,
    border_width,
    line_height,
    radius,
    origin,
    position,
    transform,
    box_shadow,
    text_shadow,
};

ValueKind kind_of(Property property) noexcept {
    switch (property) {
    case Property::color:
    case Property::background_color:
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color:
        return ValueKind::color;
    case Property::accent_color:
        return ValueKind::accent;
    case Property::width:
    case Property::height:
    case Property::min_width:
    case Property::min_height:
    case Property::max_width:
    case Property::max_height:
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
    case Property::flex_basis:
    case Property::row_gap:
    case Property::column_gap:
    case Property::letter_spacing:
    case Property::top:
    case Property::right:
    case Property::bottom:
    case Property::left:
        return ValueKind::length;
    case Property::opacity:
    case Property::flex_grow:
    case Property::flex_shrink:
    case Property::font_size:
        return ValueKind::number;
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
        return ValueKind::border_width;
    case Property::line_height:
        return ValueKind::line_height;
    case Property::border_top_left_radius:
    case Property::border_top_right_radius:
    case Property::border_bottom_right_radius:
    case Property::border_bottom_left_radius:
        return ValueKind::radius;
    case Property::transform_origin:
        return ValueKind::origin;
    case Property::background_position:
        return ValueKind::position;
    case Property::transform:
        return ValueKind::transform;
    case Property::box_shadow:
        return ValueKind::box_shadow;
    case Property::text_shadow:
        return ValueKind::text_shadow;
    default:
        return ValueKind::none;
    }
}

std::size_t offset_of(Property property, Property first) noexcept {
    return static_cast<std::size_t>(property) - static_cast<std::size_t>(first);
}

// True for a length property that cannot be negative.
bool is_non_negative(Property property) noexcept {
    return property != Property::letter_spacing &&
           (property < Property::margin_top || property > Property::margin_left) &&
           (property < Property::top || property > Property::left);
}

constexpr double hundred = 100.0;
constexpr double max_byte = 255.0;

double mix(double from, double goal, double progress) noexcept {
    return from + ((goal - from) * progress);
}

float mix(float from, float goal, double progress) noexcept {
    return static_cast<float>(mix(static_cast<double>(from), static_cast<double>(goal), progress));
}

// The px part and the percentage part of a length that is not a keyword.
double pixels_part(Length length) noexcept {
    return length.type == LengthType::percent ? 0.0 : static_cast<double>(length.value);
}

double percent_part(Length length) noexcept {
    if (length.type == LengthType::percent) {
        return static_cast<double>(length.value);
    }
    return length.type == LengthType::mixed ? static_cast<double>(length.percent) : 0.0;
}

bool is_numeric(Length length) noexcept {
    return length.type == LengthType::pixels || length.has_percent();
}

// A length from its parts: px only, a percentage only, or mixed.
Length length_of(double pixel_part, double percent) noexcept {
    if (percent == 0.0) {
        return pixels(static_cast<float>(pixel_part));
    }
    if (pixel_part == 0.0) {
        return Length{.value = static_cast<float>(percent), .type = LengthType::percent};
    }
    return Length{
        .value = static_cast<float>(pixel_part),
        .type = LengthType::mixed,
        .percent = static_cast<float>(percent),
    };
}

LengthFormulas::Operand operand_of(Length length) noexcept {
    const bool is_formula = length.type == LengthType::formula;
    return LengthFormulas::Operand{
        .formula = length.formula,
        .progress = is_formula ? static_cast<double>(length.value) : 0.0,
        .pixels = is_formula ? 0.0 : pixels_part(length),
        .percent = percent_part(length),
    };
}

// Makes two lengths ready for mix_length(): when one of them is a formula,
// both become the formula of their mix, at its start and at its end. Gives
// false when the table does not keep the formula.
std::expected<bool, Error> prepare_lengths(Length& from, Length& goal,
                                           LengthFormulas& formulas) noexcept {
    if ((from.type != LengthType::formula && goal.type != LengthType::formula) || from == goal) {
        return true;
    }
    const std::expected<std::uint16_t, FormulaFailure> number =
        formulas.add_mix(operand_of(from), operand_of(goal));
    if (!number) {
        if (number.error() == FormulaFailure::out_of_memory) {
            return std::unexpected(Error::out_of_memory);
        }
        return false;
    }
    from = Length{.value = 0.0F, .type = LengthType::formula, .formula = *number};
    goal = Length{.value = 1.0F, .type = LengthType::formula, .formula = *number};
    return true;
}

std::expected<bool, Error> prepare_lengths(std::span<Length, 2> from, std::span<Length, 2> goal,
                                           LengthFormulas& formulas) noexcept {
    const std::expected<bool, Error> first = prepare_lengths(from[0], goal[0], formulas);
    if (!first || !*first) {
        return first;
    }
    return prepare_lengths(from[1], goal[1], formulas);
}

Length mix_length(Length from, Length goal, double progress, bool non_negative) noexcept {
    if (from.type == LengthType::formula) {
        // The two are one formula at two values of its progress. The layout
        // and the paint use 0 for a negative result.
        from.value = mix(from.value, goal.value, progress);
        return from;
    }
    if (from.type == LengthType::percent && goal.type == LengthType::percent) {
        const double value =
            mix(static_cast<double>(from.value), static_cast<double>(goal.value), progress);
        return Length{
            .value = static_cast<float>(non_negative && value < 0.0 ? 0.0 : value),
            .type = LengthType::percent,
        };
    }
    const double pixel_part = mix(pixels_part(from), pixels_part(goal), progress);
    const double percent = mix(percent_part(from), percent_part(goal), progress);
    if (non_negative && percent == 0.0 && pixel_part < 0.0) {
        return pixels(0.0F);
    }
    return length_of(pixel_part, percent);
}

// Mixes two colors with premultiplied alpha, as CSS Color 4, section 12.1,
// interpolates colors: in sRGB when both are legacy colors, else in oklab.
Color mix_color(Color from, Color goal, double progress) noexcept {
    if (!from.legacy || !goal.legacy) {
        Color mixed =
            to_color(mix_colors(to_space_color(from), to_space_color(goal), progress,
                                MixMethod{.space = ColorSpace::oklab, .hue = HueMethod::shorter}));
        // The mix goes on in oklab when another transition starts from it.
        mixed.legacy = false;
        return mixed;
    }
    const double from_alpha = static_cast<double>(from.alpha) / max_byte;
    const double to_alpha = static_cast<double>(goal.alpha) / max_byte;
    const double alpha = std::clamp(mix(from_alpha, to_alpha, progress), 0.0, 1.0);
    if (alpha == 0.0) {
        return Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    }
    const auto channel = [&](std::uint8_t first, std::uint8_t second) noexcept {
        const double value = mix(static_cast<double>(first) * from_alpha,
                                 static_cast<double>(second) * to_alpha, progress) /
                             alpha;
        constexpr double half = 0.5;
        return static_cast<std::uint8_t>(std::clamp(value, 0.0, max_byte) + half);
    };
    constexpr double half = 0.5;
    return Color{
        .red = channel(from.red, goal.red),
        .green = channel(from.green, goal.green),
        .blue = channel(from.blue, goal.blue),
        .alpha = static_cast<std::uint8_t>((alpha * max_byte) + half),
    };
}

Color resolved(const ColorValue& value, Color current) noexcept {
    return value.is_current ? current : value.color;
}

bool same_function(const TransformFunction& first, const TransformFunction& second) noexcept {
    if (first.kind != second.kind) {
        return false;
    }
    switch (first.kind) {
    case TransformKind::translate:
        return first.offset == second.offset;
    case TransformKind::scale:
        return first.factor == second.factor;
    case TransformKind::rotate:
        return first.angle == second.angle;
    case TransformKind::matrix:
        return first.offset == second.offset && first.factor == second.factor &&
               first.angle == second.angle && first.shear == second.shear;
    }
    return false;
}

// The part of a color that follows the color of the element: currentcolor,
// or the color-mix() with the number `mix` when it is not 0.
struct CurrentPart {
    float share;
    std::uint16_t mix;
};

// A color with a part that follows the color `element` of the element.
Color with_current(Color color, CurrentPart part, Color element, ColorMixResolver& mixes) noexcept {
    if (part.share <= 0.0F) {
        return color;
    }
    const Color current = part.mix == 0 ? element : mixes.resolve(part.mix, element);
    return part.share >= 1.0F ? current
                              : mix_color(color, current, static_cast<double>(part.share));
}

// The number of the color-mix() that a value is, or 0. At the end of a
// transition, the value is the mix itself.
std::uint16_t whole_mix(CurrentPart part) noexcept {
    return part.share >= 1.0F ? part.mix : std::uint16_t{0};
}

// True when the value is currentcolor itself.
bool is_whole_current(CurrentPart part) noexcept {
    return part.share >= 1.0F && part.mix == 0;
}

// A color property value with a part that follows the color: currentcolor
// itself stays a keyword, so that it follows the color.
ColorValue color_value(Color color, CurrentPart part, Color element,
                       ColorMixResolver& mixes) noexcept {
    if (is_whole_current(part)) {
        return ColorValue{.color = color, .is_current = true, .mix = 0};
    }
    return ColorValue{
        .color = with_current(color, part, element, mixes),
        .is_current = false,
        .mix = whole_mix(part),
    };
}

CurrentPart part_of(const AnimatedValue& value) noexcept {
    return CurrentPart{.share = value.current, .mix = value.mix};
}

CurrentPart shadow_part(const AnimatedValue& value, std::size_t index) noexcept {
    return CurrentPart{
        .share = value.shadow_current.at(index),
        .mix = value.shadows.at(index).color.mix,
    };
}

// Sets or clears a Style::current_colors bit for a value with the part
// `part` that follows the color.
void set_current(Style& style, std::uint8_t bit, CurrentPart part) noexcept {
    const unsigned bits = style.current_colors;
    style.current_colors =
        static_cast<std::uint8_t>(is_whole_current(part) ? bits | bit : bits & ~unsigned{bit});
}

// True when two colors with their parts of currentcolor give the same color
// in each frame.
bool same_paint(Color first, CurrentPart first_part, Color second,
                CurrentPart second_part) noexcept {
    if (first_part.mix != second_part.mix) {
        return false;
    }
    if (first_part.share >= 1.0F && second_part.share >= 1.0F) {
        return true;
    }
    return first_part.share == second_part.share && first == second;
}

// Mixes two colors with their parts of currentcolor (CSS Color 5: a mix
// with currentcolor stays a mix until the color of the element is known).
// The result keeps the explicit color and the part of currentcolor.
void mix_paint(Color from, float from_current, Color goal, float goal_current, double progress,
               Color& color, float& current) noexcept {
    current = mix(from_current, goal_current, progress);
    if (from_current >= 1.0F) {
        color = goal;
    } else if (goal_current >= 1.0F) {
        color = from;
    } else {
        color = mix_color(from, goal, progress);
    }
}

bool same_shadow(const BoxShadow& first, float first_current, const BoxShadow& second,
                 float second_current) noexcept {
    return first.x == second.x && first.y == second.y && first.blur == second.blur &&
           first.spread == second.spread && first.inset == second.inset &&
           same_paint(first.color.color, {.share = first_current, .mix = first.color.mix},
                      second.color.color, {.share = second_current, .mix = second.color.mix});
}

// The identity function of the kind of `function`: translate(0, 0),
// scale(1, 1), rotate(0) or the identity matrix.
TransformFunction identity_like(const TransformFunction& function) noexcept {
    return TransformFunction{
        .kind = function.kind,
        .offset = {pixels(0.0F), pixels(0.0F)},
        .factor = {1.0F, 1.0F},
        .angle = 0.0F,
        .shear = 0.0F,
    };
}

// The matrix of the functions of `value` from `first` to its end, with
// percentages of the box size.
Affine compose(const AnimatedValue& value, std::size_t first, double width, double height,
               const LengthFormulas& formulas) noexcept {
    Affine result;
    for (std::size_t index = first; index < value.count; ++index) {
        const TransformFunction& function = value.transforms.at(index);
        switch (function.kind) {
        case TransformKind::translate:
            result = result * translation(resolve_length(function.offset[0], width, &formulas),
                                          resolve_length(function.offset[1], height, &formulas));
            break;
        case TransformKind::scale:
            result = result * scaling(static_cast<double>(function.factor[0]),
                                      static_cast<double>(function.factor[1]));
            break;
        case TransformKind::rotate:
            result = result * rotation(static_cast<double>(function.angle));
            break;
        case TransformKind::matrix: {
            const MatrixParts matrix = matrix_of(function);
            result = result * Affine{
                                  .a = static_cast<double>(matrix.a),
                                  .b = static_cast<double>(matrix.b),
                                  .c = static_cast<double>(matrix.c),
                                  .d = static_cast<double>(matrix.d),
                                  .e = static_cast<double>(matrix.e),
                                  .f = static_cast<double>(matrix.f),
                              };
            break;
        }
        }
    }
    return result;
}

// Splits a 2D matrix into a translation, a rotation, a shear and a scale
// (the 2D case of the decomposition in CSS Transforms 2, section 15.1):
// matrix_of() gives the matrix back. A matrix that maps the plane to a line
// has no parts.
bool decompose(const Affine& matrix, TransformFunction& function) noexcept {
    double scale_x = square_root((matrix.a * matrix.a) + (matrix.b * matrix.b));
    if (scale_x == 0.0) {
        return false;
    }
    double unit_x = matrix.a / scale_x;
    double unit_y = matrix.b / scale_x;
    double shear = (unit_x * matrix.c) + (unit_y * matrix.d);
    const double rest_x = matrix.c - (shear * unit_x);
    const double rest_y = matrix.d - (shear * unit_y);
    const double scale_y = square_root((rest_x * rest_x) + (rest_y * rest_y));
    if (scale_y == 0.0) {
        return false;
    }
    // A matrix that flips the plane: the flip goes into the x scale, so that
    // the rest is a rotation.
    if ((matrix.a * matrix.d) - (matrix.b * matrix.c) < 0.0) {
        scale_x = -scale_x;
        shear = -shear;
        unit_x = -unit_x;
        unit_y = -unit_y;
    }
    function = TransformFunction{
        .kind = TransformKind::matrix,
        .offset = {pixels(static_cast<float>(matrix.e)), pixels(static_cast<float>(matrix.f))},
        .factor = {static_cast<float>(scale_x), static_cast<float>(scale_y)},
        .angle = static_cast<float>(angle_of(unit_y, unit_x)),
        .shear = static_cast<float>(shear / scale_y),
    };
    return true;
}

// Makes the offsets of the first `count` transform functions ready for
// mix_function().
std::expected<bool, Error> prepare_offsets(AnimatedValue& from, AnimatedValue& goal,
                                           std::size_t count, LengthFormulas& formulas) noexcept {
    for (std::size_t index = 0; index < count; ++index) {
        const std::expected<bool, Error> prepared = prepare_lengths(
            from.transforms.at(index).offset, goal.transforms.at(index).offset, formulas);
        if (!prepared || !*prepared) {
            return prepared;
        }
    }
    return true;
}

// Transform lists mix function by function while the functions have the
// same kind (a missing function is the identity). From the first other
// kind, the rest of each list becomes one matrix (CSS Transforms 2, section
// 16).
std::expected<bool, Error> prepare_transforms(AnimatedValue& from, AnimatedValue& goal, float width,
                                              float height, LengthFormulas& formulas) noexcept {
    const std::size_t shorter = std::min(from.count, goal.count);
    std::size_t common = 0;
    while (common < shorter && from.transforms.at(common).kind == goal.transforms.at(common).kind) {
        ++common;
    }
    if (common == shorter) {
        AnimatedValue& short_list = from.count < goal.count ? from : goal;
        const AnimatedValue& long_list = from.count < goal.count ? goal : from;
        for (std::size_t index = short_list.count; index < long_list.count; ++index) {
            short_list.transforms.at(index) = identity_like(long_list.transforms.at(index));
        }
        short_list.count = long_list.count;
        return prepare_offsets(from, goal, from.count, formulas);
    }
    TransformFunction from_matrix{};
    TransformFunction to_matrix{};
    const auto box_width = static_cast<double>(width);
    const auto box_height = static_cast<double>(height);
    if (!decompose(compose(from, common, box_width, box_height, formulas), from_matrix) ||
        !decompose(compose(goal, common, box_width, box_height, formulas), to_matrix)) {
        return false;
    }
    from.transforms.at(common) = from_matrix;
    goal.transforms.at(common) = to_matrix;
    from.count = static_cast<std::uint8_t>(common + 1);
    goal.count = from.count;
    return prepare_offsets(from, goal, common, formulas);
}

TransformFunction mix_function(const TransformFunction& from, const TransformFunction& goal,
                               double progress) noexcept {
    TransformFunction result = from;
    result.offset = {
        mix_length(from.offset[0], goal.offset[0], progress, false),
        mix_length(from.offset[1], goal.offset[1], progress, false),
    };
    result.factor = {
        mix(from.factor[0], goal.factor[0], progress),
        mix(from.factor[1], goal.factor[1], progress),
    };
    result.shear = mix(from.shear, goal.shear, progress);
    auto from_angle = static_cast<double>(from.angle);
    auto to_angle = static_cast<double>(goal.angle);
    if (from.kind == TransformKind::matrix) {
        // The parts of two matrices turn the short way around.
        constexpr double half_turn = 180.0;
        constexpr double full_turn = 360.0;
        if (from_angle - to_angle > half_turn) {
            from_angle -= full_turn;
        } else if (to_angle - from_angle > half_turn) {
            to_angle -= full_turn;
        }
    }
    result.angle = static_cast<float>(mix(from_angle, to_angle, progress));
    return result;
}

// A value has one part that follows the color. When the goal is a
// color-mix() with currentcolor, or the start is one, the start becomes the
// color that it has now.
void prepare_paint(float& from_current, std::uint16_t& from_mix, float goal_current,
                   std::uint16_t goal_mix) noexcept {
    if (from_mix != 0 || (goal_mix != 0 && goal_current > 0.0F)) {
        from_current = 0.0F;
        from_mix = 0;
    }
}

// Shadow lists of other lengths get transparent shadows at the end of the
// shorter list. Shadows that are inset in one list only cannot mix.
bool prepare_shadows(AnimatedValue& from, AnimatedValue& goal) noexcept {
    AnimatedValue& short_list = from.count < goal.count ? from : goal;
    const AnimatedValue& long_list = from.count < goal.count ? goal : from;
    for (std::size_t index = short_list.count; index < long_list.count; ++index) {
        short_list.shadows.at(index) = BoxShadow{
            .x = 0.0F,
            .y = 0.0F,
            .blur = 0.0F,
            .spread = 0.0F,
            .color = ColorValue{.color = Color(), .is_current = false, .mix = 0},
            .inset = long_list.shadows.at(index).inset,
        };
        short_list.shadow_current.at(index) = 0.0F;
    }
    short_list.count = long_list.count;
    for (std::size_t index = 0; index < from.count; ++index) {
        if (from.shadows.at(index).inset != goal.shadows.at(index).inset) {
            return false;
        }
        prepare_paint(from.shadow_current.at(index), from.shadows.at(index).color.mix,
                      goal.shadow_current.at(index), goal.shadows.at(index).color.mix);
    }
    return true;
}

// 1 for a value that follows the color of the element, else 0.
float current_share(const ColorValue& value) noexcept {
    return value.is_current || value.mix != 0 ? 1.0F : 0.0F;
}

// The color of a value for the color `current` of the element, with its
// color-mix().
ColorValue resolved_value(const ColorValue& value, Color current) noexcept {
    return ColorValue{.color = resolved(value, current), .is_current = false, .mix = value.mix};
}

void read_shadows(std::span<const BoxShadow> shadows, Color current,
                  AnimatedValue& value) noexcept {
    value.count = static_cast<std::uint8_t>(shadows.size());
    for (std::size_t index = 0; index < shadows.size(); ++index) {
        BoxShadow shadow = shadows[index];
        value.shadow_current.at(index) = current_share(shadow.color);
        shadow.color = resolved_value(shadow.color, current);
        value.shadows.at(index) = shadow;
    }
}

// Reads a color property, with its part of currentcolor.
void read_color(Property property, const Style& style, AnimatedValue& value) noexcept {
    if (property == Property::color) {
        value.color = style.color;
    } else if (property == Property::background_color) {
        value.color = style.background_color;
        value.mix = style.background_mix;
        value.current =
            value.mix != 0 || (style.current_colors & current_background) != 0 ? 1.0F : 0.0F;
    } else if (property == Property::accent_color) {
        value.color = style.accent_color;
        value.flag = style.accent_color_auto;
        value.mix = style.accent_mix;
        value.current =
            value.mix != 0 || (style.current_colors & current_accent) != 0 ? 1.0F : 0.0F;
    } else {
        const ColorValue& border =
            std::span(style.border_color)[offset_of(property, Property::border_top_color)];
        value.color = resolved(border, style.color);
        value.mix = border.mix;
        value.current = current_share(border);
    }
}

} // namespace

bool is_rendered(const Dom& dom, std::span<const Style> styles, NodeIndex node) noexcept {
    for (NodeIndex index = node; index != no_node; index = dom.nodes()[index].parent) {
        if (styles[index].display == Display::none) {
            return false;
        }
    }
    return true;
}

bool is_animatable(Property property) noexcept {
    return kind_of(property) != ValueKind::none;
}

bool changes_layout(Property property) noexcept {
    switch (kind_of(property)) {
    case ValueKind::length:
    case ValueKind::border_width:
    case ValueKind::line_height:
        return true;
    case ValueKind::number:
        return property != Property::opacity;
    default:
        return false;
    }
}

bool same_layout(const Style& before, const Style& after) noexcept {
    Style looks = after;
    for (std::size_t number = 0; number < longhand_count; ++number) {
        const auto property = static_cast<Property>(number);
        if (is_animatable(property) && !changes_layout(property)) {
            copy_value(property, before, looks);
        }
    }
    // The settings of the transitions and animations and the custom properties
    // point into the token and property lists of each cascade: the values that
    // they give are in the other fields.
    looks.transitions = before.transitions;
    looks.animations = before.animations;
    looks.first_custom = before.first_custom;
    looks.inherited_custom_count = before.inherited_custom_count;
    looks.custom_count = before.custom_count;
    looks.sounds = before.sounds;
    looks.color_mix = before.color_mix;
    looks.background_mix = before.background_mix;
    looks.accent_mix = before.accent_mix;
    // This compares the values and not the bytes: the unused bytes between
    // the fields can differ in two equal styles.
    return looks == before;
}

bool needs_cascade(Property property) noexcept {
    return property == Property::font_size || property == Property::letter_spacing ||
           property == Property::line_height;
}

bool is_inherited_paint(Property property) noexcept {
    return inherits(property) && is_animatable(property) && !needs_cascade(property);
}

AnimatedValue read_animated(Property property, const Style& style) noexcept {
    AnimatedValue value;
    switch (kind_of(property)) {
    case ValueKind::none:
        break;
    case ValueKind::color:
    case ValueKind::accent:
        read_color(property, style, value);
        break;
    case ValueKind::length:
        value.lengths[0] = property == Property::letter_spacing ? style.letter_spacing
                                                                : *length_value(property, style);
        break;
    case ValueKind::number:
        if (property == Property::opacity) {
            value.number = style.opacity;
        } else if (property == Property::flex_grow) {
            value.number = style.flex_grow;
        } else if (property == Property::flex_shrink) {
            value.number = style.flex_shrink;
        } else {
            value.number = style.font_size;
        }
        break;
    case ValueKind::border_width:
        value.number = style.border_width(offset_of(property, Property::border_top_width));
        break;
    case ValueKind::line_height:
        value.line_height = style.line_height;
        break;
    case ValueKind::radius: {
        const CornerRadius& radius =
            std::span(style.radii)[offset_of(property, Property::border_top_left_radius)];
        value.lengths = {radius.horizontal, radius.vertical};
        break;
    }
    case ValueKind::origin:
        value.lengths = style.transform_origin;
        break;
    case ValueKind::position:
        for (std::size_t axis = 0; axis < 2; ++axis) {
            const Length offset = style.background_position.offsets.at(axis);
            // An offset from the right or bottom side is 100% less the
            // offset from the left or top side.
            value.lengths.at(axis) =
                style.background_position.from_end.at(axis)
                    ? length_of(-pixels_part(offset), hundred - percent_part(offset))
                    : offset;
        }
        break;
    case ValueKind::transform:
        value.transforms = style.transforms;
        value.count = style.transform_count;
        break;
    case ValueKind::box_shadow:
        read_shadows(std::span(style.box_shadows).first(style.box_shadow_count), style.color,
                     value);
        break;
    case ValueKind::text_shadow:
        for (std::size_t index = 0; index < style.text_shadow_count; ++index) {
            const TextShadow& shadow = style.text_shadows.at(index);
            value.shadows.at(index) = BoxShadow{
                .x = shadow.x,
                .y = shadow.y,
                .blur = shadow.blur,
                .spread = 0.0F,
                .color = resolved_value(shadow.color, style.color),
                .inset = false,
            };
            value.shadow_current.at(index) = current_share(shadow.color);
        }
        value.count = style.text_shadow_count;
        break;
    }
    return value;
}

void write_animated(Property property, const AnimatedValue& value, ColorMixResolver& mixes,
                    Style& style, float pixel_ratio) noexcept {
    switch (kind_of(property)) {
    case ValueKind::none:
        break;
    case ValueKind::color:
        if (property == Property::color) {
            style.color = value.color;
        } else if (property == Property::background_color) {
            style.background_color = with_current(value.color, part_of(value), style.color, mixes);
            style.background_mix = whole_mix(part_of(value));
            set_current(style, current_background, part_of(value));
        } else {
            std::span(style.border_color)[offset_of(property, Property::border_top_color)] =
                color_value(value.color, part_of(value), style.color, mixes);
        }
        break;
    case ValueKind::accent:
        style.accent_color = with_current(value.color, part_of(value), style.color, mixes);
        style.accent_mix = whole_mix(part_of(value));
        style.accent_color_auto = value.flag;
        set_current(style, current_accent, part_of(value));
        break;
    case ValueKind::length:
        if (property == Property::letter_spacing) {
            style.letter_spacing = value.lengths[0];
        } else {
            *length_value(property, style) = value.lengths[0];
        }
        break;
    case ValueKind::number:
        if (property == Property::opacity) {
            style.opacity = value.number;
        } else if (property == Property::flex_grow) {
            style.flex_grow = value.number;
        } else if (property == Property::flex_shrink) {
            style.flex_shrink = value.number;
        } else {
            style.font_size = value.number;
        }
        break;
    case ValueKind::border_width:
        std::span(style.border_widths)[offset_of(property, Property::border_top_width)] =
            snap_border_width(value.number, pixel_ratio);
        break;
    case ValueKind::line_height:
        style.line_height = value.line_height;
        break;
    case ValueKind::radius:
        std::span(style.radii)[offset_of(property, Property::border_top_left_radius)] =
            CornerRadius{.horizontal = value.lengths[0], .vertical = value.lengths[1]};
        break;
    case ValueKind::origin:
        style.transform_origin = value.lengths;
        break;
    case ValueKind::position:
        style.background_position = Position{.offsets = value.lengths, .from_end = {false, false}};
        break;
    case ValueKind::transform:
        style.transforms = value.transforms;
        style.transform_count = value.count;
        break;
    case ValueKind::box_shadow:
        style.box_shadows = value.shadows;
        for (std::size_t index = 0; index < value.count; ++index) {
            style.box_shadows.at(index).color = color_value(
                value.shadows.at(index).color.color, shadow_part(value, index), style.color, mixes);
        }
        style.box_shadow_count = value.count;
        break;
    case ValueKind::text_shadow:
        for (std::size_t index = 0; index < value.count; ++index) {
            const BoxShadow& shadow = value.shadows.at(index);
            style.text_shadows.at(index) = TextShadow{
                .x = shadow.x,
                .y = shadow.y,
                .blur = shadow.blur,
                .color =
                    color_value(shadow.color.color, shadow_part(value, index), style.color, mixes),
            };
        }
        style.text_shadow_count = value.count;
        break;
    }
}

bool same_animated(Property property, const AnimatedValue& first,
                   const AnimatedValue& second) noexcept {
    switch (kind_of(property)) {
    case ValueKind::none:
        return true;
    case ValueKind::color:
        return same_paint(first.color, part_of(first), second.color, part_of(second));
    case ValueKind::accent:
        return first.flag == second.flag &&
               (first.flag ||
                same_paint(first.color, part_of(first), second.color, part_of(second)));
    case ValueKind::length:
        return first.lengths[0] == second.lengths[0];
    case ValueKind::number:
    case ValueKind::border_width:
        return first.number == second.number;
    case ValueKind::line_height:
        return first.line_height.type == second.line_height.type &&
               first.line_height.value == second.line_height.value;
    case ValueKind::radius:
    case ValueKind::origin:
    case ValueKind::position:
        return first.lengths == second.lengths;
    case ValueKind::transform:
        if (first.count != second.count) {
            return false;
        }
        for (std::size_t index = 0; index < first.count; ++index) {
            if (!same_function(first.transforms.at(index), second.transforms.at(index))) {
                return false;
            }
        }
        return true;
    case ValueKind::box_shadow:
    case ValueKind::text_shadow:
        if (first.count != second.count) {
            return false;
        }
        for (std::size_t index = 0; index < first.count; ++index) {
            if (!same_shadow(first.shadows.at(index), first.shadow_current.at(index),
                             second.shadows.at(index), second.shadow_current.at(index))) {
                return false;
            }
        }
        return true;
    }
    return true;
}

std::expected<bool, Error> prepare_interpolation(Property property, AnimatedValue& from,
                                                 AnimatedValue& goal, float width, float height,
                                                 LengthFormulas& formulas) noexcept {
    switch (kind_of(property)) {
    case ValueKind::none:
        return false;
    case ValueKind::number:
    case ValueKind::border_width:
        return true;
    case ValueKind::color:
        prepare_paint(from.current, from.mix, goal.current, goal.mix);
        return true;
    case ValueKind::accent:
        prepare_paint(from.current, from.mix, goal.current, goal.mix);
        return !from.flag && !goal.flag;
    case ValueKind::length:
        // letter-spacing: normal is 0 (CSS Text 4, section 8.2).
        for (AnimatedValue* value : {&from, &goal}) {
            if (property == Property::letter_spacing &&
                value->lengths[0].type == LengthType::normal) {
                value->lengths[0] = pixels(0.0F);
            }
        }
        if (!is_numeric(from.lengths[0]) || !is_numeric(goal.lengths[0])) {
            return false;
        }
        return prepare_lengths(from.lengths[0], goal.lengths[0], formulas);
    case ValueKind::line_height:
        return from.line_height.type == goal.line_height.type &&
               from.line_height.type != LineHeightType::normal;
    case ValueKind::radius:
    case ValueKind::origin:
    case ValueKind::position:
        if (!std::ranges::all_of(from.lengths, is_numeric) ||
            !std::ranges::all_of(goal.lengths, is_numeric)) {
            return false;
        }
        return prepare_lengths(from.lengths, goal.lengths, formulas);
    case ValueKind::transform:
        return prepare_transforms(from, goal, width, height, formulas);
    case ValueKind::box_shadow:
    case ValueKind::text_shadow:
        return prepare_shadows(from, goal);
    }
    return false;
}

AnimatedValue interpolate(Property property, const AnimatedValue& from, const AnimatedValue& goal,
                          double progress) noexcept {
    AnimatedValue value = from;
    switch (kind_of(property)) {
    case ValueKind::none:
        break;
    case ValueKind::color:
    case ValueKind::accent:
        mix_paint(from.color, from.current, goal.color, goal.current, progress, value.color,
                  value.current);
        value.mix = goal.mix;
        break;
    case ValueKind::length:
        value.lengths[0] =
            mix_length(from.lengths[0], goal.lengths[0], progress, is_non_negative(property));
        break;
    case ValueKind::number:
    case ValueKind::border_width: {
        float number = mix(from.number, goal.number, progress);
        number = number < 0.0F ? 0.0F : number;
        value.number = property == Property::opacity && number > 1.0F ? 1.0F : number;
        break;
    }
    case ValueKind::line_height: {
        const float height = mix(from.line_height.value, goal.line_height.value, progress);
        value.line_height.value = height < 0.0F ? 0.0F : height;
        break;
    }
    case ValueKind::radius:
    case ValueKind::origin:
    case ValueKind::position: {
        const bool non_negative = kind_of(property) == ValueKind::radius;
        for (std::size_t axis = 0; axis < 2; ++axis) {
            value.lengths.at(axis) =
                mix_length(from.lengths.at(axis), goal.lengths.at(axis), progress, non_negative);
        }
        break;
    }
    case ValueKind::transform:
        for (std::size_t index = 0; index < from.count; ++index) {
            value.transforms.at(index) =
                mix_function(from.transforms.at(index), goal.transforms.at(index), progress);
        }
        break;
    case ValueKind::box_shadow:
    case ValueKind::text_shadow:
        for (std::size_t index = 0; index < from.count; ++index) {
            const BoxShadow& first = from.shadows.at(index);
            const BoxShadow& second = goal.shadows.at(index);
            const float blur = mix(first.blur, second.blur, progress);
            Color color{};
            mix_paint(first.color.color, from.shadow_current.at(index), second.color.color,
                      goal.shadow_current.at(index), progress, color,
                      value.shadow_current.at(index));
            value.shadows.at(index) = BoxShadow{
                .x = mix(first.x, second.x, progress),
                .y = mix(first.y, second.y, progress),
                .blur = blur < 0.0F ? 0.0F : blur,
                .spread = mix(first.spread, second.spread, progress),
                .color = ColorValue{.color = color, .is_current = false, .mix = second.color.mix},
                .inset = first.inset,
            };
        }
        break;
    }
    return value;
}

void keep_formulas(const AnimatedValue& value, LengthFormulas& formulas) noexcept {
    for (const Length& length : value.lengths) {
        formulas.keep(length.formula);
    }
    for (const TransformFunction& function : value.transforms) {
        for (const Length& offset : function.offset) {
            formulas.keep(offset.formula);
        }
    }
}

} // namespace rakit::ui
