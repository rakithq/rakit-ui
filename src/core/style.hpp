#pragma once

#include "core/color.hpp"
#include "core/css_tokenizer.hpp"
#include "core/easing.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/math_operations.hpp"
#include "core/source_cursor.hpp"
#include "core/text_writer.hpp"
#include "core/track_lists.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

class ColorMixResolver;

// The value of aspect-ratio: auto, a ratio, or both.
struct AspectRatio {
    float width = 0.0F;
    float height = 0.0F;
    bool is_auto = true;
    bool has_ratio = false;

    bool operator==(const AspectRatio&) const = default;
};

enum class Display : std::uint8_t {
    inline_level,
    block,
    inline_block,
    flex,
    inline_flex,
    grid,
    inline_grid,
    none,
};

// True for a box that lays out its children as flex items.
constexpr bool is_flex_container(Display display) noexcept {
    return display == Display::flex || display == Display::inline_flex;
}

// True for a box that lays out its children as grid items.
constexpr bool is_grid_container(Display display) noexcept {
    return display == Display::grid || display == Display::inline_grid;
}

// True for a box whose children are flex items or grid items.
constexpr bool is_item_container(Display display) noexcept {
    return is_flex_container(display) || is_grid_container(display);
}

// True for a box that a line holds as one box: an inline-block, an inline-flex
// or an inline-grid.
constexpr bool is_atomic_inline(Display display) noexcept {
    return display == Display::inline_block || display == Display::inline_flex ||
           display == Display::inline_grid;
}

enum class BoxSizing : std::uint8_t {
    content_box,
    border_box,
};

enum class BorderStyle : std::uint8_t {
    none,
    hidden,
    dotted,
    dashed,
    solid,
    double_line,
    groove,
    ridge,
    inset,
    outset,
};

enum class FlexDirection : std::uint8_t {
    row,
    row_reverse,
    column,
    column_reverse,
};

enum class FlexWrap : std::uint8_t {
    nowrap,
    wrap,
    wrap_reverse,
};

// The values of justify-content, align-content, and the -items and -self
// properties. Each property accepts only some of them.
enum class Alignment : std::uint8_t {
    normal,
    auto_value,
    stretch,
    flex_start,
    flex_end,
    center,
    start,
    end,
    self_start,
    self_end,
    left,
    right,
    baseline,
    last_baseline,
    space_between,
    space_around,
    space_evenly,
};

// The value of grid-auto-flow: the axis that the items with no place fill
// first. With dense, an item can go into an empty cell before the last item.
enum class GridAutoFlow : std::uint8_t {
    row,
    column,
    row_dense,
    column_dense,
};

// The largest line number, span and repeat count of a grid that a style
// sheet can have, and the most columns or rows of one list.
constexpr std::uint32_t max_grid_number = 1000;

// The value of grid-row-start or one of the three others: auto when both
// numbers are 0.
struct GridLine {
    // The number of a line, from 1 at the start, or from -1 at the end.
    std::int16_t line = 0;
    // For span: how many rows or columns.
    std::uint16_t span = 0;

    bool operator==(const GridLine&) const = default;
};

enum class FontStyle : std::uint8_t {
    normal,
    italic,
    oblique,
};

enum class TextAlign : std::uint8_t {
    start,
    end,
    left,
    right,
    center,
    justify,
};

enum class WhiteSpace : std::uint8_t {
    normal,
    nowrap,
    pre,
    pre_wrap,
    pre_line,
};

enum class TextOverflow : std::uint8_t {
    clip,
    ellipsis,
};

// The values of pointer-events that the library supports.
enum class PointerEvents : std::uint8_t {
    auto_value,
    none,
};

enum class Overflow : std::uint8_t {
    visible,
    hidden,
    clip,
    scroll,
    auto_value,
};

// The values of position that the library supports.
enum class Positioning : std::uint8_t {
    static_value,
    relative,
    absolute,
};

enum class LineHeightType : std::uint8_t {
    normal,
    // A factor of the font size, which children inherit as a factor.
    number,
    pixels,
};

struct LineHeight {
    // The factor or the px. 0 for normal.
    float value;
    LineHeightType type;

    bool operator==(const LineHeight&) const = default;
};

// The most identifiers of a family name with no quotes that the library
// reads. A longer name makes the font-family value not valid.
constexpr std::size_t max_family_words = 6;

// One name of a font-family list.
struct FontFamily {
    // The content of a string, or the identifiers of a name with no quotes,
    // in order. Compare names with same_family_name().
    std::array<std::string_view, max_family_words> words{};
    std::uint8_t word_count = 0;
    bool quoted = false;

    [[nodiscard]] std::span<const std::string_view> name_words() const noexcept {
        return std::span(words).first(word_count);
    }

    bool operator==(const FontFamily&) const = default;
};

// The most names of a font-family list that the library keeps. A browser
// keeps all; the library warns about the others.
constexpr std::size_t max_font_families = 4;

struct TextShadow {
    float x = 0.0F;
    float y = 0.0F;
    float blur = 0.0F;
    ColorValue color;

    bool operator==(const TextShadow&) const = default;
};

// The most shadows of a text-shadow list that the library keeps.
constexpr std::size_t max_text_shadows = 4;

struct BoxShadow {
    float x = 0.0F;
    float y = 0.0F;
    float blur = 0.0F;
    float spread = 0.0F;
    ColorValue color;
    bool inset = false;

    bool operator==(const BoxShadow&) const = default;
};

// The most shadows of a box-shadow list that the library keeps.
constexpr std::size_t max_box_shadows = 8;

enum class ImageType : std::uint8_t {
    none,
    url,
    linear_gradient,
    radial_gradient,
};

// The sides that a linear gradient goes to, such as "to top right".
constexpr std::uint8_t to_top = 1;
constexpr std::uint8_t to_right = 2;
constexpr std::uint8_t to_bottom = 4;
constexpr std::uint8_t to_left = 8;

enum class RadialShape : std::uint8_t {
    ellipse,
    circle,
};

// The size of the ending shape of a radial gradient: a keyword, or the
// lengths in Image::radii.
enum class RadialSize : std::uint8_t {
    farthest_corner,
    farthest_side,
    closest_corner,
    closest_side,
    lengths,
};

struct GradientStop {
    ColorValue color;
    // px or a percentage of the gradient line, when has_position is true.
    Length position;
    bool has_position = false;
    // A color hint: a position with no color, between two color stops.
    bool hint = false;

    bool operator==(const GradientStop&) const = default;
};

// The most color stops of a gradient that the library keeps.
constexpr std::size_t max_gradient_stops = 8;

// The center of a box, in percent, for the default center of a radial
// gradient and the default transform origin.
constexpr float center_percent = 50.0F;

// A position, as of a background image or the center of a radial gradient:
// the x and y offsets, px or a percentage, each from the left or top side, or
// from the right or bottom side when from_end is true.
struct Position {
    std::array<Length, 2> offsets;
    std::array<bool, 2> from_end{false, false};

    bool operator==(const Position&) const = default;
};

// The initial background position.
constexpr Position top_left{
    .offsets =
        {
            Length{.value = 0.0F, .type = LengthType::percent},
            Length{.value = 0.0F, .type = LengthType::percent},
        },
};

// The initial background color.
constexpr Color transparent{.red = 0, .green = 0, .blue = 0, .alpha = 0};

// The default angle of a linear gradient: to the bottom.
constexpr float default_gradient_angle = 180.0F;

// A value of background-image: none, a url or a gradient.
struct Image {
    ImageType type = ImageType::none;
    // The path of a url, as the author wrote it.
    std::string_view url;
    // The style sheet of the url (the style sheet input of the cascade), so
    // that the path is relative to the folder of that file.
    std::uint32_t source = 0;
    // A linear gradient: the angle in degrees (0 goes to the top, 90 to the
    // right) when to_sides is 0, else the sides (to_top and the others).
    float angle = default_gradient_angle;
    std::uint8_t to_sides = 0;
    // A radial gradient: its ending shape, size and center.
    RadialShape shape = RadialShape::ellipse;
    RadialSize size = RadialSize::farthest_corner;
    // The horizontal and vertical radius for RadialSize::lengths. A circle
    // uses the first one.
    std::array<Length, 2> radii{};
    // The center: px, or a percentage of the box.
    Position position{
        .offsets =
            {
                Length{.value = center_percent, .type = LengthType::percent},
                Length{.value = center_percent, .type = LengthType::percent},
            },
    };
    // What the author wrote, so that the computed value can give it back.
    bool has_direction = false;
    bool has_shape = false;
    bool has_position = false;
    std::array<GradientStop, max_gradient_stops> stops{};
    std::uint8_t stop_count = 0;

    bool operator==(const Image&) const = default;
};

enum class BackgroundSizeKind : std::uint8_t {
    // The lengths of BackgroundSize, each one auto or a length.
    lengths,
    cover,
    contain,
};

struct BackgroundSize {
    BackgroundSizeKind kind = BackgroundSizeKind::lengths;
    // The width and the height: auto, px, or a percentage of the background
    // positioning area.
    std::array<Length, 2> lengths{
        Length{.value = 0.0F, .type = LengthType::auto_value},
        Length{.value = 0.0F, .type = LengthType::auto_value},
    };

    bool operator==(const BackgroundSize&) const = default;
};

// A -rk-nine-slice value: an image and the insets of its four sides in
// image px, which are also their sizes on the screen in CSS px.
struct NineSlice {
    // Empty for none.
    std::string_view url;
    // The style sheet of the url, as Image::source.
    std::uint32_t source = 0;
    // Top, right, bottom and left: the order of side_top and the other
    // indices below.
    std::array<float, 4> insets{};

    bool operator==(const NineSlice&) const = default;
};

enum class TransformKind : std::uint8_t {
    translate,
    scale,
    rotate,
    // A 2D matrix in its parts: translate(offset) rotate(angle), then a
    // shear of x by y and scale(factor). Only a transition between transform
    // lists with other functions gives it.
    matrix,
};

// One function of a transform list.
struct TransformFunction {
    TransformKind kind = TransformKind::translate;
    // translate: x and y, px or a percentage of the border box.
    std::array<Length, 2> offset{pixels(0.0F), pixels(0.0F)};
    // scale: the x and y factors.
    std::array<float, 2> factor{1.0F, 1.0F};
    // rotate: the angle in degrees, clockwise.
    float angle = 0.0F;
    // matrix: the shear factor.
    float shear = 0.0F;

    bool operator==(const TransformFunction&) const = default;
};

// The most functions of a transform list that the library keeps.
constexpr std::size_t max_transform_functions = 8;

// The radii of one corner of a border: px or a percentage of the width
// (horizontal) or the height (vertical) of the border box.
struct CornerRadius {
    Length horizontal;
    Length vertical;

    bool operator==(const CornerRadius&) const = default;
};

// The indices of the four corners in the arrays of a style, as in
// rkui_rounded_rect.
constexpr std::size_t corner_top_left = 0;
constexpr std::size_t corner_top_right = 1;
constexpr std::size_t corner_bottom_right = 2;
constexpr std::size_t corner_bottom_left = 3;
constexpr std::size_t corner_count = 4;

// True when two font family names are the same name: equal in any ASCII
// case, with one space between the identifiers of a name with no quotes.
bool same_family_name(const FontFamily& family, std::string_view name) noexcept;
bool same_family_name(const FontFamily& first, const FontFamily& second) noexcept;

// True for a family name with no quotes that is a generic family, such as
// serif. A generic family matches no @font-face rule.
bool is_generic_family(const FontFamily& family) noexcept;

// The indices of the four sides in the arrays of a style.
constexpr std::size_t side_top = 0;
constexpr std::size_t side_right = 1;
constexpr std::size_t side_bottom = 2;
constexpr std::size_t side_left = 3;
constexpr std::size_t side_count = 4;

// The properties that the library supports, other than custom properties:
// first the longhands, then the shorthands, then the logical names of one
// other property. font-size is first, because em in the other properties
// uses it. A style has only physical sides: longhands_of() and
// physical_property() give the physical side of a logical one.
enum class Property : std::uint8_t {
    font_size,
    color,
    font_family,
    font_weight,
    font_style,
    line_height,
    letter_spacing,
    text_align,
    white_space,
    text_overflow,
    text_shadow,
    pointer_events,
    overflow_x,
    overflow_y,
    display,
    box_sizing,
    width,
    height,
    min_width,
    min_height,
    max_width,
    max_height,
    aspect_ratio,
    margin_top,
    margin_right,
    margin_bottom,
    margin_left,
    padding_top,
    padding_right,
    padding_bottom,
    padding_left,
    border_top_width,
    border_right_width,
    border_bottom_width,
    border_left_width,
    border_top_style,
    border_right_style,
    border_bottom_style,
    border_left_style,
    border_top_color,
    border_right_color,
    border_bottom_color,
    border_left_color,
    flex_direction,
    flex_wrap,
    flex_grow,
    flex_shrink,
    flex_basis,
    row_gap,
    column_gap,
    justify_content,
    align_items,
    align_self,
    align_content,
    justify_items,
    justify_self,
    grid_template_columns,
    grid_template_rows,
    grid_auto_columns,
    grid_auto_rows,
    grid_auto_flow,
    grid_row_start,
    grid_row_end,
    grid_column_start,
    grid_column_end,
    position,
    top,
    right,
    bottom,
    left,
    z_index,
    background_color,
    accent_color,
    rk_nav_up,
    rk_nav_down,
    rk_nav_left,
    rk_nav_right,
    border_top_left_radius,
    border_top_right_radius,
    border_bottom_right_radius,
    border_bottom_left_radius,
    box_shadow,
    background_image,
    opacity,
    transform,
    transform_origin,
    background_size,
    background_position,
    background_repeat,
    rk_nine_slice,
    // The sounds of the events, in the order of rkui_sound_event.
    rk_sound_hover,
    rk_sound_focus,
    rk_sound_press,
    rk_sound_click,
    rk_sound_back,
    rk_sound_input,
    transition_property,
    transition_duration,
    transition_timing_function,
    transition_delay,
    animation_name,
    animation_duration,
    animation_timing_function,
    animation_delay,
    animation_iteration_count,
    animation_direction,
    animation_fill_mode,
    animation_play_state,
    // Shorthands.
    margin,
    padding,
    border,
    border_top,
    border_right,
    border_bottom,
    border_left,
    border_width,
    border_style,
    border_color,
    flex,
    flex_flow,
    gap,
    font,
    overflow,
    border_radius,
    transition,
    animation,
    inset,
    grid_template,
    grid_row,
    grid_column,
    grid_area,
    background,
    place_items,
    place_self,
    place_content,
    // Shorthands of two logical sides. The ones up to border_block_color
    // take one value for each side.
    margin_inline,
    margin_block,
    padding_inline,
    padding_block,
    inset_inline,
    inset_block,
    border_inline_width,
    border_block_width,
    border_inline_style,
    border_block_style,
    border_inline_color,
    border_block_color,
    border_inline,
    border_block,
    // The logical and the old names of one other property.
    inline_size,
    min_inline_size,
    max_inline_size,
    block_size,
    min_block_size,
    max_block_size,
    margin_block_start,
    margin_block_end,
    margin_inline_start,
    margin_inline_end,
    padding_block_start,
    padding_block_end,
    padding_inline_start,
    padding_inline_end,
    inset_block_start,
    inset_block_end,
    inset_inline_start,
    inset_inline_end,
    border_block_start,
    border_block_end,
    border_inline_start,
    border_inline_end,
    border_block_start_width,
    border_block_end_width,
    border_inline_start_width,
    border_inline_end_width,
    border_block_start_style,
    border_block_end_style,
    border_inline_start_style,
    border_inline_end_style,
    border_block_start_color,
    border_block_end_color,
    border_inline_start_color,
    border_inline_end_color,
    border_start_start_radius,
    border_start_end_radius,
    border_end_start_radius,
    border_end_end_radius,
    grid_gap,
    grid_row_gap,
    grid_column_gap,
};

constexpr std::size_t longhand_count = static_cast<std::size_t>(Property::animation_play_state) + 1;
// The first name of one other property.
constexpr Property first_logical_name = Property::inline_size;
constexpr std::size_t property_count = static_cast<std::size_t>(Property::grid_column_gap) + 1;
constexpr std::size_t nav_direction_count = 4;
// grid-template-columns, grid-template-rows, grid-auto-columns and
// grid-auto-rows.
constexpr std::size_t track_property_count = 4;
// grid-row-start, grid-row-end, grid-column-start and grid-column-end.
constexpr std::size_t grid_line_count = 4;
// The events of the sound hooks: one -rk-sound-* property for each one.
constexpr std::size_t sound_event_count = 6;

constexpr bool is_sound_property(Property property) noexcept {
    return property >= Property::rk_sound_hover && property <= Property::rk_sound_input;
}

// The event of a -rk-sound-* property, as an rkui_sound_event value.
constexpr std::size_t sound_event_of(Property property) noexcept {
    return static_cast<std::size_t>(property) - static_cast<std::size_t>(Property::rk_sound_hover);
}

// `property` must be a physical property or a shorthand of two sides: see
// physical_property().
constexpr bool is_shorthand(Property property) noexcept {
    return static_cast<std::size_t>(property) >= longhand_count;
}

// The physical property of a logical name such as margin-inline-start, the
// newer name of an old one such as grid-gap, and `property` itself for each
// other property. Lines go from left to right and
// from top to bottom.
//
// Only this function and longhands_of() know where the start is. A
// declaration keeps its logical name, and the cascade asks for the physical
// one for each element. So text from right to left needs only the direction
// of the element as one more parameter here.
Property physical_property(Property property) noexcept;

// The physical longhands that a property sets: its own longhands for a
// shorthand, and the property itself for a longhand. For two logical sides,
// first the start, then the end.
std::span<const Property> longhands_of(Property property) noexcept;

// True for a property that inherits: an element with no declaration for it
// gets the value of its parent.
constexpr bool inherits(Property property) noexcept {
    switch (property) {
    case Property::font_size:
    case Property::color:
    case Property::font_family:
    case Property::font_weight:
    case Property::font_style:
    case Property::line_height:
    case Property::letter_spacing:
    case Property::text_align:
    case Property::white_space:
    case Property::text_shadow:
    case Property::pointer_events:
    case Property::accent_color:
        return true;
    default:
        return false;
    }
}

// A bit for Style::from_parent of the inherited properties that a transition
// changes with no new cascade: color, text-shadow and accent-color. 0 for
// another property.
constexpr std::uint8_t inherited_bit(Property property) noexcept {
    switch (property) {
    case Property::color:
        return 1U;
    case Property::text_shadow:
        return 2U;
    case Property::accent_color:
        return 4U;
    default:
        return 0U;
    }
}

// A border width as a browser computes it (CSS Values 4, section 6.3.1,
// snap as a border width): whole device pixels, and at least one device
// pixel when it is not 0.
constexpr float snap_border_width(float width, float pixel_ratio) noexcept {
    const float device = width * pixel_ratio;
    if (!(device > 0.0F) || !(pixel_ratio > 0.0F)) {
        return width > 0.0F ? width : 0.0F;
    }
    if (device < 1.0F) {
        return 1.0F / pixel_ratio;
    }
    // The values are at most max_length, so the integer cast is exact.
    return static_cast<float>(static_cast<std::int64_t>(device)) / pixel_ratio;
}

// Bits of Style::current_colors.
constexpr std::uint8_t current_background = 1U;
constexpr std::uint8_t current_accent = 2U;

// The font size of the root when no style sets it.
constexpr float initial_font_size = 16.0F;
// The initial border width, medium.
constexpr float medium_border_width = 3.0F;
// font-weight: normal and bold.
constexpr float normal_font_weight = 400.0F;
constexpr float bold_font_weight = 700.0F;
// The range of a font-weight number.
constexpr float min_font_weight = 1.0F;
constexpr float max_font_weight = 1000.0F;
// The initial color, opaque black.
constexpr Color black{.red = 0, .green = 0, .blue = 0, .alpha = 0xFF};

// The largest font size in device px with coverage glyphs, when the host
// gives 0 (rkui_viewport.bitmap_text_limit).
constexpr float default_bitmap_text_limit = 32.0F;

// The size of the screen in CSS px, and the device pixels in one CSS px.
struct Viewport {
    float width = 0.0F;
    float height = 0.0F;
    float pixel_ratio = 1.0F;
    // The largest font size in device px with coverage glyphs; below 0, no
    // text has them.
    float bitmap_text_limit = default_bitmap_text_limit;
};

// What a value can depend on: the font sizes for em and rem, and the
// viewport for vw and vh.
struct ValueContext {
    // The computed font-size of the element, for em. For the font-size
    // property itself, the font-size of the parent.
    float font_size = initial_font_size;
    // The computed font-size of the root element, for rem.
    float root_font_size = initial_font_size;
    Viewport viewport{.width = 0.0F, .height = 0.0F, .pixel_ratio = 1.0F};
    // The computed color of the parent, for color: currentcolor, and of the
    // element, for currentcolor in the other properties.
    Color parent_color = black;
    Color color = black;
    // The computed font-weight of the parent, for bolder and lighter.
    float parent_font_weight = normal_font_weight;
    // Keeps the color-mix() values with currentcolor of the computed styles.
    // Null for a check of a value.
    ColorMixes* color_mixes = nullptr;
    // Keeps the formulas of the lengths of the computed styles. Null for a
    // check of a value.
    LengthFormulas* formulas = nullptr;
    // True when the basis of the percentages can be negative, so that 10% is
    // not always less than 20%.
    bool basis_can_be_negative = false;
    // The lengths of the math_length tokens of the value.
    std::span<const Length> math_lengths;
};

// The value of a transition or animation longhand: the tokens of its
// declaration, which live as long as the style sheets of the document. The
// library reads the list items from the tokens when it needs them. A style
// has 12 of them, so they are small.
struct ListTokens {
    // Null for the initial value.
    const Token* data = nullptr;
    std::uint32_t size = 0;
    // 1 when the tokens are a value of the shorthand: the longhand is its
    // part of each item.
    std::uint32_t shorthand : 1 = 0;
    // 1 for tokens after var() substitution: they are at `first` in the
    // token list of the computed styles, and the cascade sets `data` at its
    // end, also in the styles that inherit them.
    std::uint32_t substituted : 1 = 0;
    std::uint32_t first : 30 = 0;

    [[nodiscard]] std::span<const Token> tokens() const noexcept {
        return data == nullptr ? std::span<const Token>() : std::span(data, size);
    }

    bool operator==(const ListTokens&) const = default;
};

// The transition longhands, in the order of Property and of
// Style::transitions.
constexpr std::size_t transition_longhand_count = 4;
// The animation longhands, in the order of Property and of
// Style::animations.
constexpr std::size_t animation_longhand_count = 8;

// The computed values of an element. A value that the cascade does not set
// has its initial value.
struct Style {
    float font_size = initial_font_size;
    Color color = black;
    std::array<FontFamily, max_font_families> font_families{};
    std::uint8_t font_family_count = 0;
    FontStyle font_style = FontStyle::normal;
    TextAlign text_align = TextAlign::start;
    WhiteSpace white_space = WhiteSpace::normal;
    float font_weight = normal_font_weight;
    LineHeight line_height{.value = 0.0F, .type = LineHeightType::normal};
    // normal or px.
    Length letter_spacing = keyword_length(LengthType::normal);
    std::array<TextShadow, max_text_shadows> text_shadows{};
    std::uint8_t text_shadow_count = 0;
    TextOverflow text_overflow = TextOverflow::clip;
    PointerEvents pointer_events = PointerEvents::auto_value;
    Overflow overflow_x = Overflow::visible;
    Overflow overflow_y = Overflow::visible;
    Display display = Display::inline_level;
    BoxSizing box_sizing = BoxSizing::content_box;
    Length width = keyword_length(LengthType::auto_value);
    Length height = keyword_length(LengthType::auto_value);
    Length min_width = keyword_length(LengthType::auto_value);
    Length min_height = keyword_length(LengthType::auto_value);
    Length max_width = keyword_length(LengthType::none);
    Length max_height = keyword_length(LengthType::none);
    AspectRatio aspect_ratio;
    // Top, right, bottom and left (side_top and the other indices).
    std::array<Length, side_count> margin{pixels(0.0F), pixels(0.0F), pixels(0.0F), pixels(0.0F)};
    std::array<Length, side_count> padding{pixels(0.0F), pixels(0.0F), pixels(0.0F), pixels(0.0F)};
    Positioning position = Positioning::static_value;
    // The z-index, when z_index_auto is false.
    std::int32_t z_index = 0;
    bool z_index_auto = true;
    // top, right, bottom and left, in the order of the sides.
    std::array<Length, side_count> inset{
        keyword_length(LengthType::auto_value),
        keyword_length(LengthType::auto_value),
        keyword_length(LengthType::auto_value),
        keyword_length(LengthType::auto_value),
    };
    // The width as the author gave it. A side with no style has no width:
    // use border_width() to get the computed width.
    std::array<float, side_count> border_widths{
        medium_border_width,
        medium_border_width,
        medium_border_width,
        medium_border_width,
    };
    std::array<BorderStyle, side_count> border_style{};
    std::array<ColorValue, side_count> border_color{
        ColorValue{.color = Color(), .is_current = true, .mix = 0},
        ColorValue{.color = Color(), .is_current = true, .mix = 0},
        ColorValue{.color = Color(), .is_current = true, .mix = 0},
        ColorValue{.color = Color(), .is_current = true, .mix = 0},
    };
    FlexDirection flex_direction = FlexDirection::row;
    FlexWrap flex_wrap = FlexWrap::nowrap;
    float flex_grow = 0.0F;
    float flex_shrink = 1.0F;
    Length flex_basis = keyword_length(LengthType::auto_value);
    Length row_gap = keyword_length(LengthType::normal);
    Length column_gap = keyword_length(LengthType::normal);
    Alignment justify_content = Alignment::normal;
    Alignment align_items = Alignment::normal;
    Alignment align_self = Alignment::auto_value;
    Alignment align_content = Alignment::normal;
    Alignment justify_items = Alignment::normal;
    Alignment justify_self = Alignment::auto_value;
    GridAutoFlow grid_auto_flow = GridAutoFlow::row;
    // The numbers of the lists of grid-template-columns and the others, in
    // the order of Property, in the TrackLists of `formulas`. 0 for the
    // initial value.
    std::array<std::uint16_t, track_property_count> tracks{};
    // grid-row-start and the others, in the order of Property.
    std::array<GridLine, grid_line_count> grid_lines{};
    Color background_color = transparent;
    // The fill color of the look of checkboxes and ranges, when
    // accent_color_auto is false.
    Color accent_color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    bool accent_color_auto = true;
    // The id of the element that gamepad focus moves to in each direction
    // (up, down, left, right), with no '#'. Empty for auto.
    std::array<std::string_view, nav_direction_count> nav{};
    // Top left, top right, bottom right and bottom left (corner_top_left and
    // the other indices).
    std::array<CornerRadius, corner_count> radii{
        CornerRadius{.horizontal = pixels(0.0F), .vertical = pixels(0.0F)},
        CornerRadius{.horizontal = pixels(0.0F), .vertical = pixels(0.0F)},
        CornerRadius{.horizontal = pixels(0.0F), .vertical = pixels(0.0F)},
        CornerRadius{.horizontal = pixels(0.0F), .vertical = pixels(0.0F)},
    };
    std::array<BoxShadow, max_box_shadows> box_shadows{};
    // Has the formulas of the lengths of the style. Null for a style with no
    // formula, as the initial style.
    const LengthFormulas* formulas = nullptr;
    Image background_image{};
    BackgroundSize background_size{};
    // The x and y of the background image in the background positioning
    // area: px, or a percentage of the area less the image.
    Position background_position = top_left;
    // Whether the background image repeats horizontally and vertically.
    std::array<bool, 2> background_repeat{true, true};
    NineSlice nine_slice{};
    // From 0 to 1.
    float opacity = 1.0F;
    std::array<TransformFunction, max_transform_functions> transforms{};
    std::uint8_t transform_count = 0;
    // The number of box shadows. It is here so that the style has less padding.
    std::uint8_t box_shadow_count = 0;
    // The x and y of the transform origin: px, or a percentage of the border
    // box.
    std::array<Length, 2> transform_origin{
        Length{.value = center_percent, .type = LengthType::percent},
        Length{.value = center_percent, .type = LengthType::percent},
    };
    // transition-property, transition-duration, transition-timing-function
    // and transition-delay.
    std::array<ListTokens, transition_longhand_count> transitions{};
    // animation-name and the other animation longhands.
    std::array<ListTokens, animation_longhand_count> animations{};
    // The inherited_bit() of each inherited property that has the value of
    // the parent: the element has no declaration of its own, or inherit.
    std::uint8_t from_parent = 0;
    // current_background and current_accent: background-color or
    // accent-color is currentcolor, so that it follows a transition of color.
    std::uint8_t current_colors = 0;
    // The custom properties of the element: a range in the custom property
    // list of the computed styles. The ones that its children inherit come
    // first.
    std::uint32_t first_custom = 0;
    std::uint32_t inherited_custom_count = 0;
    std::uint32_t custom_count = 0;
    // The sound of each event, in the order of rkui_sound_event: the number
    // of its name in the sound names of the computed styles (SoundNames), or
    // 0 for none. A number, and not the name, keeps the style small.
    std::array<std::uint16_t, sound_event_count> sounds{};
    // The color-mix() with currentcolor of color, background-color and
    // accent-color, as ColorValue::mix. The mix of color uses the color of
    // the parent, and a child inherits only its result.
    std::uint16_t color_mix = 0;
    std::uint16_t background_mix = 0;
    std::uint16_t accent_mix = 0;

    // The computed border width of a side: 0 when the side has no style.
    [[nodiscard]] float border_width(std::size_t side) const noexcept {
        const BorderStyle line = std::span(border_style)[side];
        return line == BorderStyle::none || line == BorderStyle::hidden
                   ? 0.0F
                   : std::span(border_widths)[side];
    }

    bool operator==(const Style&) const = default;
};

// Why the cascade does not use a value.
enum class ValueResult : std::uint8_t {
    invalid,
    unknown_property,
    // A display value that the library does not support yet. The style gets
    // display: block, with a warning.
    display_as_block,
    // A list with more items than the library keeps: more than
    // max_font_families, max_text_shadows, max_box_shadows or
    // max_transform_functions. The style keeps the first
    // items, with a warning.
    list_too_long,
    // A border style that the library draws as solid: dotted, dashed,
    // double, groove, ridge, inset or outset. The computed value stays, with
    // a warning.
    border_style_as_solid,
    // A gradient with more than max_gradient_stops color stops. The style
    // keeps the first stops, with a warning.
    too_many_stops,
    // A background-image or a background with more than one layer. The style
    // keeps the first one, and the color, with a warning.
    background_layers,
    // A background with a word that the library does not support, such as
    // fixed. The style keeps the other parts, with a warning.
    background_word,
    // The document has no number left for the length formula of the value.
    too_many_formulas,
    // The document has no number left for the columns or rows of the value.
    too_many_track_lists,
    // The host has no memory for a part of the value.
    out_of_memory,
};

// True for a result that still applies the value, with a warning.
constexpr bool keeps_value(ValueResult result) noexcept {
    return result == ValueResult::display_as_block || result == ValueResult::list_too_long ||
           result == ValueResult::border_style_as_solid || result == ValueResult::too_many_stops ||
           result == ValueResult::background_layers || result == ValueResult::background_word;
}

// True for a border style that the library draws as it is.
constexpr bool is_drawn_border_style(BorderStyle style) noexcept {
    return style == BorderStyle::none || style == BorderStyle::hidden ||
           style == BorderStyle::solid;
}

// The used overflow of each axis: when one axis is neither visible nor clip,
// visible acts as auto and clip as hidden on the other (CSS Overflow 3,
// section 3.1).
struct OverflowAxes {
    Overflow x;
    Overflow y;
};

constexpr OverflowAxes computed_overflow(const Style& style) noexcept {
    const auto scrolls = [](Overflow value) noexcept {
        return value != Overflow::visible && value != Overflow::clip;
    };
    if (!scrolls(style.overflow_x) && !scrolls(style.overflow_y)) {
        return OverflowAxes{.x = style.overflow_x, .y = style.overflow_y};
    }
    const auto adjust = [](Overflow value) noexcept {
        if (value == Overflow::visible) {
            return Overflow::auto_value;
        }
        return value == Overflow::clip ? Overflow::hidden : value;
    };
    return OverflowAxes{.x = adjust(style.overflow_x), .y = adjust(style.overflow_y)};
}

// The used line height in px of a style whose line-height is not normal.
constexpr float line_height_pixels(const Style& style) noexcept {
    return style.line_height.type == LineHeightType::number
               ? style.line_height.value * style.font_size
               : style.line_height.value;
}

// Finds a property by its name, in any ASCII case. Gives
// ValueResult::unknown_property for a name that the library does not
// support.
std::expected<Property, ValueResult> find_property(std::string_view name) noexcept;

// What a valid value of `property` looks like, for a warning.
std::string_view expected_value(Property property) noexcept;

// The value of a -rk-sound-* property: a quoted name, or an empty name for
// none. A name with a backslash or with no characters is not valid.
std::expected<std::string_view, ValueResult>
parse_sound_name(std::span<const Token> value) noexcept;

// Sets `property` of `style` from the tokens of a value: no white space at
// the start or the end, no var() and no CSS-wide keyword. A shorthand sets
// each of its longhands. The result does not depend on the values that `style`
// has before. After an error that does not keep the value (keeps_value()), a
// shorthand can have set only some of its longhands: do not use them.
std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             const ValueContext& context, Style& style) noexcept;

// Gives each color-mix() with currentcolor in `style`, other than the one of
// the color property, its color for the color of the style. `mixes` has the
// mixes of the style.
void resolve_mixes(ColorMixResolver& mixes, Style& style) noexcept;

// True when `value` has the identifier `word`, in any ASCII case, and not in a
// function or a block.
bool has_word(std::span<const Token> value, std::string_view word) noexcept;

// Copies the value of the longhand `property` from one style to another.
void copy_value(Property property, const Style& from, Style& target) noexcept;

// Copies the values of all properties that inherit (inherits()) from one style
// to another. It does the same as copy_value() for each of them, in one step:
// the cascade needs it for each node.
void copy_inherited_values(const Style& from, Style& target) noexcept;

// What one item of transition-property names.
enum class TransitionTargetKind : std::uint8_t {
    all,
    none,
    property,
    // A name that the library does not know. It takes a place in the list,
    // but it has no effect.
    unknown,
};

struct TransitionTarget {
    TransitionTargetKind kind = TransitionTargetKind::all;
    // For TransitionTargetKind::property: a longhand or a shorthand.
    Property property = Property::font_size;
    // For TransitionTargetKind::unknown: the name as the author wrote it.
    std::string_view name;
};

// One item of the transition properties. Each longhand gives its own part.
struct TransitionItem {
    TransitionTarget target;
    // In seconds.
    float duration = 0.0F;
    float delay = 0.0F;
    Easing easing;
};

// The number of items of the value of a transition or animation longhand: 1
// for the initial value.
std::size_t list_item_count(const ListTokens& value) noexcept;

// Reads the item `index` of the value of the transition longhand
// `longhand`. Only the part of that longhand is set: the other parts keep
// their initial values. With `points`, a linear() timing function writes its
// points there. The value must be valid.
TransitionItem read_transition_item(const ListTokens& value, Property longhand, std::size_t index,
                                    LinearPoints* points) noexcept;

enum class AnimationDirection : std::uint8_t {
    normal,
    reverse,
    alternate,
    alternate_reverse,
};

enum class AnimationFill : std::uint8_t {
    none,
    forwards,
    backwards,
    both,
};

// One item of the animation properties. Each longhand gives its own part.
struct AnimationItem {
    // The name of the @keyframes rule, or empty for none.
    std::string_view name;
    // In seconds.
    float duration = 0.0F;
    float delay = 0.0F;
    Easing easing;
    // Infinity for infinite.
    float iterations = 1.0F;
    AnimationDirection direction = AnimationDirection::normal;
    AnimationFill fill = AnimationFill::none;
    bool paused = false;
};

// The name of an @keyframes rule, or an item of animation-name other than
// none: an identifier or a string. Gives an empty name for another token, and
// for a name that is not valid.
std::string_view keyframes_name(const Token& token) noexcept;

// True for none and for the words that cannot be a <custom-ident>, such as
// inherit: only a string can have such a name.
bool is_reserved_animation_name(std::string_view name) noexcept;

// Reads the item `index` of the value of the animation longhand `longhand`, as
// read_transition_item() does for a transition longhand.
AnimationItem read_animation_item(const ListTokens& value, Property longhand, std::size_t index,
                                  LinearPoints* points) noexcept;

// The name of a property as a browser writes it, for example "margin-top".
std::string_view property_name(Property property) noexcept;

// The value of the transition longhand `longhand` in a style.
inline ListTokens& transition_tokens(Style& style, Property longhand) noexcept {
    return std::span(style.transitions)[static_cast<std::size_t>(longhand) -
                                        static_cast<std::size_t>(Property::transition_property)];
}

inline const ListTokens& transition_tokens(const Style& style, Property longhand) noexcept {
    return std::span(style.transitions)[static_cast<std::size_t>(longhand) -
                                        static_cast<std::size_t>(Property::transition_property)];
}

constexpr bool is_transition_longhand(Property property) noexcept {
    return property >= Property::transition_property && property <= Property::transition_delay;
}

constexpr bool is_animation_longhand(Property property) noexcept {
    return property >= Property::animation_name && property <= Property::animation_play_state;
}

// The value of the animation longhand `longhand` in a style.
inline ListTokens& animation_tokens(Style& style, Property longhand) noexcept {
    return std::span(style.animations)[static_cast<std::size_t>(longhand) -
                                       static_cast<std::size_t>(Property::animation_name)];
}

inline const ListTokens& animation_tokens(const Style& style, Property longhand) noexcept {
    return std::span(style.animations)[static_cast<std::size_t>(longhand) -
                                       static_cast<std::size_t>(Property::animation_name)];
}

// The target id of a -rk-nav-* property.
inline std::string_view& nav_target(Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

inline std::string_view nav_target(const Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

// The value of grid-row-start or one of the three others.
inline GridLine& grid_line(Style& style, Property property) noexcept {
    return std::span(style.grid_lines)[static_cast<std::size_t>(property) -
                                       static_cast<std::size_t>(Property::grid_row_start)];
}

inline GridLine grid_line(const Style& style, Property property) noexcept {
    return std::span(style.grid_lines)[static_cast<std::size_t>(property) -
                                       static_cast<std::size_t>(Property::grid_row_start)];
}

// The number of the list of grid-template-columns or one of the three others.
inline std::uint16_t& track_number(Style& style, Property property) noexcept {
    return std::span(style.tracks)[static_cast<std::size_t>(property) -
                                   static_cast<std::size_t>(Property::grid_template_columns)];
}

// The sizes of grid-template-columns or one of the three others. Empty for
// the initial value.
inline std::span<const TrackListItem> track_list(Property property, const Style& style) noexcept {
    const std::uint16_t number =
        std::span(style.tracks)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::grid_template_columns)];
    return style.formulas == nullptr ? std::span<const TrackListItem>()
                                     : style.formulas->track_lists().items(number);
}

// The largest length in pixels. Each integer up to it has an exact float, and
// a sum of a few such lengths stays finite.
constexpr float max_length = 16777216.0F;

// The name of a keyword value, as a browser gives it.
std::string_view keyword_name(Display value) noexcept;
std::string_view keyword_name(FontStyle value) noexcept;
std::string_view keyword_name(TextAlign value) noexcept;
std::string_view keyword_name(WhiteSpace value) noexcept;
std::string_view keyword_name(TextOverflow value) noexcept;
std::string_view keyword_name(PointerEvents value) noexcept;
std::string_view keyword_name(Overflow value) noexcept;
std::string_view keyword_name(Positioning value) noexcept;
std::string_view keyword_name(BoxSizing value) noexcept;
std::string_view keyword_name(BorderStyle value) noexcept;
std::string_view keyword_name(FlexDirection value) noexcept;
std::string_view keyword_name(FlexWrap value) noexcept;
std::string_view keyword_name(Alignment value) noexcept;
std::string_view keyword_name(GridAutoFlow value) noexcept;
std::string_view keyword_name(RadialSize value) noexcept;
// The name of a background-repeat value from its two axes.
std::string_view repeat_name(std::array<bool, 2> repeat) noexcept;

// The six values of CSS matrix(a, b, c, d, e, f).
struct MatrixParts {
    float a;
    float b;
    float c;
    float d;
    float e;
    float f;
};

// The matrix of a TransformKind::matrix function. Its translation is in px.
MatrixParts matrix_of(const TransformFunction& function) noexcept;

// The resolved value of a length that can be a percentage of `size`.
// `formulas` are the formulas of the style of the length.
double resolve_length(Length length, double size, const LengthFormulas* formulas) noexcept;

// The result of a value whose formula the table did not keep.
ValueResult value_result(FormulaFailure failure) noexcept;

// Keeps the formula of each length of `style`, and its lists of columns and
// rows, in a sweep of `formulas`.
void keep_formulas(const Style& style, LengthFormulas& formulas) noexcept;

namespace detail {

// Writes the value of z-index: auto or an integer.
template <class Writer> void write_z_index(Writer& writer, const Style& style) noexcept {
    if (style.z_index_auto) {
        writer.append("auto");
        return;
    }
    // An int32 has at most 10 digits.
    constexpr std::size_t max_digits = 10;
    constexpr std::int64_t base = 10;
    std::array<char, max_digits> digits{};
    std::size_t count = 0;
    auto rest = static_cast<std::int64_t>(style.z_index);
    if (rest < 0) {
        writer.append("-");
        rest = -rest;
    }
    for (bool first = true; first || rest != 0; first = false) {
        digits.at(count++) = static_cast<char>('0' + (rest % base));
        rest /= base;
    }
    while (count > 0) {
        writer.append(std::string_view(&digits.at(--count), 1));
    }
}

// Writes a number with six significant digits, as a browser gives it, with
// a '-' for a negative number. The size of the number is at most
// max_length.
template <class Writer> void write_number(Writer& writer, float number) noexcept {
    constexpr int significant_digits = 6;
    constexpr int max_decimals = 12;
    constexpr std::uint64_t integer_base = 10;
    constexpr double base = 10.0;
    constexpr double half = 0.5;
    auto value = static_cast<double>(number);
    if (value < 0.0) {
        value = -value;
    }
    int decimals = significant_digits;
    for (auto rest = static_cast<std::uint64_t>(value); rest != 0 && decimals > 0;
         rest /= integer_base) {
        --decimals;
    }
    // Zeros after the point are not significant digits.
    double small = value;
    while (small != 0.0 && small < 1.0 / base && decimals < max_decimals) {
        small *= base;
        ++decimals;
    }
    std::uint64_t scale = 1;
    for (int index = 0; index < decimals; ++index) {
        scale *= integer_base;
    }
    const double scaled = value * static_cast<double>(scale);
    auto total = static_cast<std::uint64_t>(scaled);
    if (scaled - static_cast<double>(total) >= half) {
        ++total;
    }
    if (number < 0.0F && total != 0) {
        writer.append("-");
    }
    write_decimal(writer, total / scale, total % scale, static_cast<std::uint32_t>(decimals));
}

template <class Writer> void write_length(Writer& writer, float pixels) noexcept {
    write_number(writer, pixels);
    writer.append("px");
}

// Writes the text of a formula as Chrome does: the constant of a sum or a
// product comes first, and a sum or a product in another one has
// parentheses.
template <class Writer> class FormulaWriter {
  public:
    FormulaWriter(Writer& writer, const LengthFormulas& formulas, Length length) noexcept
        : writer_(&writer), steps_(formulas.steps(length.formula)),
          progress_(static_cast<double>(length.value)) {}

    void write() noexcept {
        if (steps_.empty()) {
            return;
        }
        // A function alone needs no calc().
        const bool is_function = steps_.back().kind == Kind::function;
        writer_->append(is_function ? "" : "calc(");
        write_part(steps_.size(), Place::whole);
        writer_->append(is_function ? "" : ")");
    }

  private:
    using Kind = FormulaStep::Kind;

    // Where a part is, for its parentheses.
    enum class Place : std::uint8_t {
        // An argument or the full formula.
        whole,
        // In a sum, which needs none for another sum.
        in_sum,
        in_product,
    };

    // The end of the operand `index` of the part that ends before `end`.
    [[nodiscard]] std::size_t operand_end(std::size_t end, std::size_t index) const noexcept {
        const std::size_t count = steps_[end - 1].operand_count();
        std::size_t place = end - 1;
        for (std::size_t skipped = index + 1; skipped < count; ++skipped) {
            place = start_of_part(steps_, place);
        }
        return place;
    }

    void write_value(double value) noexcept {
        constexpr auto limit = static_cast<double>(max_length);
        const double low = value > -limit ? value : -limit;
        const double limited = low < limit ? low : limit;
        write_number(*writer_, static_cast<float>(is_nan(value) ? 0.0 : limited));
    }

    void write_with_unit(double value, FormulaUnit unit) noexcept {
        write_value(value);
        switch (unit) {
        case FormulaUnit::number:
            break;
        case FormulaUnit::length:
            writer_->append("px");
            break;
        case FormulaUnit::percent:
            writer_->append("%");
            break;
        case FormulaUnit::angle:
            writer_->append("deg");
            break;
        case FormulaUnit::time:
            writer_->append("s");
            break;
        }
    }

    // The text after the number of a percentage.
    static std::string_view ratio_text(FormulaUnit unit) noexcept {
        switch (unit) {
        case FormulaUnit::number:
            return "% / 1px";
        case FormulaUnit::angle:
            return "% * 1deg / 1px";
        case FormulaUnit::time:
            return "% * 1s / 1px";
        case FormulaUnit::length:
        case FormulaUnit::percent:
            break;
        }
        return "%";
    }

    // Writes a constant with its parts times `weight`: the percentage comes
    // first.
    void write_constant(const FormulaStep& step, double weight, Place place) noexcept {
        const double value = step.value * weight;
        if (step.percent == 0.0) {
            write_with_unit(value, step.unit);
            return;
        }
        // A percentage in a number, an angle or a time, as in 100% / 1000px.
        // The text divides too, because a percentage alone is a length.
        const bool is_ratio = step.unit != FormulaUnit::length && step.unit != FormulaUnit::percent;
        const bool is_sum = value != 0.0;
        const bool has_parentheses = (is_sum || is_ratio) && place == Place::in_product;
        writer_->append(has_parentheses ? "(" : "");
        write_value(step.percent * weight);
        writer_->append(ratio_text(step.unit));
        if (is_sum) {
            writer_->append(value < 0.0 ? " - " : " + ");
            write_with_unit(value < 0.0 ? -value : value, step.unit);
        }
        writer_->append(has_parentheses ? ")" : "");
    }

    // Writes one end of a mix with its weight, and " + " before it when it
    // is not the first text.
    // NOLINTNEXTLINE(misc-no-recursion): LengthFormulas::max_steps limits the depth.
    void write_weighted(std::size_t end, double weight, bool& first) noexcept {
        if (weight == 0.0) {
            return;
        }
        writer_->append(first ? "" : " + ");
        first = false;
        if (steps_[end - 1].kind == Kind::constant) {
            write_constant(steps_[end - 1], weight, Place::in_sum);
        } else if (weight == 1.0) {
            write_part(end, Place::in_sum);
        } else {
            writer_->append("(");
            write_value(weight);
            writer_->append(" * ");
            write_part(end, Place::in_product);
            writer_->append(")");
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion): LengthFormulas::max_steps limits the depth.
    void write_mix(std::size_t end, double progress) noexcept {
        const std::size_t from = operand_end(end, 0);
        const std::size_t goal = operand_end(end, 1);
        bool first = true;
        if (steps_[goal - 1].kind == Kind::constant) {
            write_weighted(goal, progress, first);
            write_weighted(from, 1.0 - progress, first);
        } else {
            write_weighted(from, 1.0 - progress, first);
            write_weighted(goal, progress, first);
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion): LengthFormulas::max_steps limits the depth.
    void write_sum(std::size_t end) noexcept {
        for (std::size_t index = 0; index < steps_[end - 1].count; ++index) {
            const std::size_t part = operand_end(end, index);
            const bool subtracts = steps_[part - 1].kind == Kind::negate;
            if (index != 0) {
                writer_->append(subtracts ? " - " : " + ");
            }
            if (subtracts) {
                write_part(part - 1, Place::in_product);
            } else {
                write_part(part, Place::in_sum);
            }
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion): LengthFormulas::max_steps limits the depth.
    void write_function(std::size_t end) noexcept {
        const FormulaStep& step = steps_[end - 1];
        writer_->append(math_function_start(step.function));
        for (std::size_t index = 0; index < step.count; ++index) {
            writer_->append(index == 0 ? "" : ", ");
            write_part(operand_end(end, index), Place::whole);
        }
        writer_->append(")");
    }

    // NOLINTNEXTLINE(misc-no-recursion): LengthFormulas::max_steps limits the depth.
    void write_part(std::size_t end, Place place) noexcept {
        const FormulaStep& step = steps_[end - 1];
        if (step.kind == Kind::constant) {
            write_constant(step, 1.0, place);
            return;
        }
        if (step.kind == Kind::function) {
            write_function(end);
            return;
        }
        const bool is_sum = step.kind == Kind::add || step.kind == Kind::mix;
        const bool groups = place == Place::in_product || (place == Place::in_sum && !is_sum);
        writer_->append(groups ? "(" : "");
        switch (step.kind) {
        case Kind::add:
            write_sum(end);
            break;
        case Kind::mix:
            write_mix(end, progress_);
            break;
        case Kind::scale:
            write_value(step.value);
            writer_->append(" * ");
            write_part(end - 1, Place::in_product);
            break;
        case Kind::negate:
            writer_->append("-1 * ");
            write_part(end - 1, Place::in_product);
            break;
        default:
            write_part(operand_end(end, 0), Place::in_product);
            writer_->append(step.kind == Kind::divide ? " / " : " * ");
            write_part(operand_end(end, 1), Place::in_product);
            break;
        }
        writer_->append(groups ? ")" : "");
    }

    Writer* writer_;
    std::span<const FormulaStep> steps_;
    double progress_;
};

template <class Writer>
void write_length(Writer& writer, Length length, const LengthFormulas* formulas) noexcept {
    switch (length.type) {
    case LengthType::pixels:
        write_length(writer, length.value);
        return;
    case LengthType::percent:
        write_number(writer, length.value);
        writer.append("%");
        return;
    case LengthType::auto_value:
        writer.append("auto");
        return;
    case LengthType::none:
        writer.append("none");
        return;
    case LengthType::normal:
        writer.append("normal");
        return;
    case LengthType::content:
        writer.append("content");
        return;
    case LengthType::min_content:
        writer.append("min-content");
        return;
    case LengthType::max_content:
        writer.append("max-content");
        return;
    case LengthType::fit_content:
        writer.append("fit-content");
        return;
    case LengthType::mixed:
        writer.append("calc(");
        write_number(writer, length.percent);
        writer.append(length.value < 0.0F ? "% - " : "% + ");
        write_length(writer, length.value < 0.0F ? -length.value : length.value);
        writer.append(")");
        return;
    case LengthType::formula:
        if (formulas != nullptr) {
            FormulaWriter<Writer>(writer, *formulas, length).write();
        }
        return;
    case LengthType::fraction:
        write_number(writer, length.value);
        writer.append("fr");
        return;
    }
}

// Writes the value of aspect-ratio, such as "auto 16 / 9".
template <class Writer> void write_aspect_ratio(Writer& writer, const AspectRatio& ratio) noexcept {
    if (ratio.is_auto) {
        writer.append(ratio.has_ratio ? "auto " : "auto");
    }
    if (ratio.has_ratio) {
        write_number(writer, ratio.width);
        writer.append(" / ");
        write_number(writer, ratio.height);
    }
}

// Writes the size of a column or a row.
template <class Writer>
void write_track_size(Writer& writer, const TrackSize& size,
                      const LengthFormulas* formulas) noexcept {
    switch (size.kind) {
    case TrackSizeKind::single:
        write_length(writer, size.max, formulas);
        return;
    case TrackSizeKind::minmax:
        writer.append("minmax(");
        write_length(writer, size.min, formulas);
        writer.append(", ");
        write_length(writer, size.max, formulas);
        writer.append(")");
        return;
    case TrackSizeKind::fit_content:
        writer.append("fit-content(");
        write_length(writer, size.max, formulas);
        writer.append(")");
        return;
    }
}

// Writes the computed value of grid-template-columns, grid-auto-rows and the
// two others: the sizes as the author wrote them, with each length in px. A
// browser gives the used sizes of the columns and rows of a grid.
template <class Writer>
void write_tracks(Writer& writer, std::span<const TrackListItem> items, std::string_view initial,
                  const LengthFormulas* formulas) noexcept {
    if (items.empty()) {
        writer.append(initial);
        return;
    }
    std::size_t repeat_end = 0;
    for (std::size_t index = 0; index < items.size(); ++index) {
        const TrackListItem& item = items[index];
        writer.append(index != 0 ? " " : "");
        if (item.repeat_size != 0) {
            writer.append("repeat(");
            if (item.repeats_to_fit()) {
                writer.append(item.repeat_count == repeat_auto_fit ? "auto-fit" : "auto-fill");
            } else {
                write_decimal(writer, item.repeat_count, 0, 0);
            }
            writer.append(", ");
            repeat_end = index + item.repeat_size;
        }
        write_track_size(writer, item.size, formulas);
        writer.append(index + 1 == repeat_end ? ")" : "");
    }
}

template <class Writer> void write_line_height(Writer& writer, const Style& style) noexcept {
    if (style.line_height.type == LineHeightType::normal) {
        writer.append("normal");
    } else {
        write_length(writer, line_height_pixels(style));
    }
}

// Writes the value of grid-row-start and the others.
template <class Writer> void write_grid_line(Writer& writer, GridLine line) noexcept {
    if (line.span != 0) {
        writer.append("span ");
        write_number(writer, static_cast<float>(line.span));
    } else if (line.line != 0) {
        write_number(writer, static_cast<float>(line.line));
    } else {
        writer.append("auto");
    }
}

// True for an identifier that is a generic family.
inline bool is_generic_family_word(std::string_view word) noexcept {
    constexpr std::array<std::string_view, 9> generic = {
        "serif",     "sans-serif", "monospace", "cursive",  "fantasy",
        "system-ui", "math",       "emoji",     "fangsong",
    };
    return std::ranges::any_of(generic, [word](std::string_view name) noexcept {
        return equals_ignoring_ascii_case(word, name);
    });
}

// True for a family name that a browser writes with no quotes: one
// identifier that is not a generic family or a CSS-wide keyword.
inline bool is_plain_family_name(std::string_view name) noexcept {
    if (name.empty() || (name[0] >= '0' && name[0] <= '9') || name[0] == '-') {
        return false;
    }
    for (const char letter : name) {
        const bool plain = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
                           (letter >= '0' && letter <= '9') || letter == '-' || letter == '_';
        if (!plain) {
            return false;
        }
    }
    constexpr std::array<std::string_view, 4> keywords = {"inherit", "initial", "unset", "default"};
    return !is_generic_family_word(name) &&
           std::ranges::none_of(keywords, [name](std::string_view keyword) {
               return equals_ignoring_ascii_case(name, keyword);
           });
}

// Writes a font family list as Chrome does: a name of one identifier with no
// quotes, a generic family as its keyword, and other names in double quotes
// with one space between their identifiers.
template <class Writer> void write_font_families(Writer& writer, const Style& style) noexcept {
    for (std::size_t index = 0; index < style.font_family_count; ++index) {
        const FontFamily& family = std::span(style.font_families)[index];
        writer.append(index != 0 ? ", " : "");
        const std::span<const std::string_view> words = family.name_words();
        // A generic family with no quotes is its keyword.
        const bool plain =
            words.size() == 1 && (is_plain_family_name(words[0]) || is_generic_family(family));
        writer.append(plain ? "" : "\"");
        bool space = false;
        for (const std::string_view word : words) {
            writer.append(space ? " " : "");
            writer.append(word);
            space = true;
        }
        writer.append(plain ? "" : "\"");
    }
}

template <class Writer> void write_byte(Writer& writer, std::uint8_t value) noexcept {
    write_decimal(writer, value, 0, 0);
}

template <class Writer> void write_color(Writer& writer, Color color) noexcept;

// Writes the computed accent-color: auto or a color.
template <class Writer> void write_accent_color(Writer& writer, const Style& style) noexcept {
    if (style.accent_color_auto) {
        writer.append("auto");
        return;
    }
    write_color(writer, style.accent_color);
}

// Writes a color as a browser computes it: rgb(r, g, b), or rgba(r, g, b, a)
// when it is not opaque. The alpha has 2 decimals, or 3 when 2 do not give
// the same byte back (CSS Color 4, section 15.2).
template <class Writer> void write_color(Writer& writer, Color color) noexcept {
    constexpr std::uint8_t opaque = 0xFF;
    writer.append(color.alpha == opaque ? "rgb(" : "rgba(");
    write_byte(writer, color.red);
    writer.append(", ");
    write_byte(writer, color.green);
    writer.append(", ");
    write_byte(writer, color.blue);
    if (color.alpha != opaque) {
        constexpr std::uint32_t hundred = 100;
        constexpr std::uint32_t thousand = 1000;
        constexpr std::uint32_t max_byte = 255;
        // Rounds alpha / 255 to `scale` and gives the result as an integer.
        const auto rounded = [&](std::uint32_t scale) noexcept {
            return ((color.alpha * scale) + (max_byte / 2)) / max_byte;
        };
        writer.append(", ");
        const std::uint32_t two_digits = rounded(hundred);
        if (((two_digits * max_byte) + (hundred / 2)) / hundred == color.alpha) {
            write_decimal(writer, 0, two_digits, 2);
        } else {
            write_decimal(writer, 0, rounded(thousand), 3);
        }
    }
    writer.append(")");
}

// Writes the radii of a corner, as a browser does: one length when the two
// radii are the same.
template <class Writer>
void write_corner_radius(Writer& writer, const CornerRadius& radius,
                         const LengthFormulas* formulas) noexcept {
    write_length(writer, radius.horizontal, formulas);
    if (radius.vertical != radius.horizontal) {
        writer.append(" ");
        write_length(writer, radius.vertical, formulas);
    }
}

// Writes a box-shadow list as a browser computes it: the color, the four
// lengths and inset for each shadow.
template <class Writer> void write_box_shadows(Writer& writer, const Style& style) noexcept {
    if (style.box_shadow_count == 0) {
        writer.append("none");
    }
    for (std::size_t index = 0; index < style.box_shadow_count; ++index) {
        const BoxShadow& shadow = std::span(style.box_shadows)[index];
        writer.append(index != 0 ? ", " : "");
        write_color(writer, shadow.color.is_current ? style.color : shadow.color.color);
        for (const float length : {shadow.x, shadow.y, shadow.blur, shadow.spread}) {
            writer.append(" ");
            write_length(writer, length);
        }
        writer.append(shadow.inset ? " inset" : "");
    }
}

// Writes the sides of "to top right" with no "to".
template <class Writer> void write_sides(Writer& writer, std::uint8_t sides) noexcept {
    // The horizontal side comes first, as a browser writes it.
    constexpr std::array<std::pair<std::uint8_t, std::string_view>, 4> names = {
        {
            {to_left, "left"},
            {to_right, "right"},
            {to_top, "top"},
            {to_bottom, "bottom"},
        },
    };
    bool space = false;
    for (const auto& [side, name] : names) {
        if ((sides & side) != 0) {
            writer.append(space ? " " : "");
            writer.append(name);
            space = true;
        }
    }
}

// Writes a position: two offsets, or a side and an offset for each axis when
// one offset is from the right or bottom side.
template <class Writer>
void write_position(Writer& writer, const Position& position,
                    const LengthFormulas* formulas) noexcept {
    if (!position.from_end[0] && !position.from_end[1]) {
        write_length(writer, position.offsets[0], formulas);
        writer.append(" ");
        write_length(writer, position.offsets[1], formulas);
        return;
    }
    writer.append(position.from_end[0] ? "right " : "left ");
    write_length(writer, position.offsets[0], formulas);
    writer.append(position.from_end[1] ? " bottom " : " top ");
    write_length(writer, position.offsets[1], formulas);
}

// Writes what comes before the color stops of a gradient, with ", " after
// it, or nothing when the author gave nothing.
template <class Writer>
void write_gradient_start(Writer& writer, const Image& image,
                          const LengthFormulas* formulas) noexcept {
    if (image.type == ImageType::linear_gradient) {
        if (!image.has_direction) {
            return;
        }
        if (image.to_sides != 0) {
            writer.append("to ");
            write_sides(writer, image.to_sides);
        } else {
            write_number(writer, image.angle);
            writer.append("deg");
        }
        writer.append(", ");
        return;
    }
    bool space = false;
    const auto part = [&](std::string_view text) noexcept {
        writer.append(space ? " " : "");
        writer.append(text);
        space = true;
    };
    if (image.has_shape) {
        part(image.shape == RadialShape::circle ? "circle" : "ellipse");
    }
    if (image.size == RadialSize::lengths) {
        writer.append(space ? " " : "");
        write_length(writer, image.radii[0], formulas);
        if (image.shape == RadialShape::ellipse) {
            writer.append(" ");
            write_length(writer, image.radii[1], formulas);
        }
        space = true;
    } else if (image.size != RadialSize::farthest_corner) {
        part(keyword_name(image.size));
    }
    if (image.has_position) {
        part("at ");
        write_position(writer, image.position, formulas);
    }
    if (space) {
        writer.append(", ");
    }
}

// Writes "matrix(a, b, c, d, e, f" for a matrix function in its parts, as
// a browser computes a mixed transform.
template <class Writer>
void write_matrix(Writer& writer, const TransformFunction& function) noexcept {
    const MatrixParts matrix = matrix_of(function);
    writer.append("matrix(");
    const std::array<float, 6> values = {
        matrix.a, matrix.b, matrix.c, matrix.d, matrix.e, matrix.f,
    };
    for (std::size_t index = 0; index < values.size(); ++index) {
        writer.append(index != 0 ? ", " : "");
        write_number(writer, values.at(index));
    }
}

// Writes a transform list with each function in its long form: translate(x,
// y), scale(x, y) and rotate(angle in deg).
template <class Writer> void write_transforms(Writer& writer, const Style& style) noexcept {
    if (style.transform_count == 0) {
        writer.append("none");
    }
    for (std::size_t index = 0; index < style.transform_count; ++index) {
        const TransformFunction& function = std::span(style.transforms)[index];
        writer.append(index != 0 ? " " : "");
        switch (function.kind) {
        case TransformKind::translate:
            writer.append("translate(");
            write_length(writer, function.offset[0], style.formulas);
            writer.append(", ");
            write_length(writer, function.offset[1], style.formulas);
            break;
        case TransformKind::scale:
            writer.append("scale(");
            write_number(writer, function.factor[0]);
            writer.append(", ");
            write_number(writer, function.factor[1]);
            break;
        case TransformKind::rotate:
            writer.append("rotate(");
            write_number(writer, function.angle);
            writer.append("deg");
            break;
        case TransformKind::matrix:
            write_matrix(writer, function);
            break;
        }
        writer.append(")");
    }
}

// Writes a background-size value: auto, cover, contain or two sizes.
template <class Writer>
void write_background_size(Writer& writer, const BackgroundSize& size,
                           const LengthFormulas* formulas) noexcept {
    if (size.kind == BackgroundSizeKind::cover) {
        writer.append("cover");
        return;
    }
    if (size.kind == BackgroundSizeKind::contain) {
        writer.append("contain");
        return;
    }
    write_length(writer, size.lengths[0], formulas);
    if (!size.lengths[1].is_auto() || !size.lengths[0].is_auto()) {
        writer.append(" ");
        write_length(writer, size.lengths[1], formulas);
    }
}

// Writes a background-image value, as a browser computes it.
template <class Writer>
void write_image(Writer& writer, const Image& image, Color current,
                 const LengthFormulas* formulas) noexcept {
    switch (image.type) {
    case ImageType::none:
        writer.append("none");
        return;
    case ImageType::url:
        writer.append("url(\"");
        writer.append(image.url);
        writer.append("\")");
        return;
    case ImageType::linear_gradient:
    case ImageType::radial_gradient:
        break;
    }
    writer.append(image.type == ImageType::linear_gradient ? "linear-gradient("
                                                           : "radial-gradient(");
    write_gradient_start(writer, image, formulas);
    for (std::size_t index = 0; index < image.stop_count; ++index) {
        const GradientStop& stop = std::span(image.stops)[index];
        writer.append(index != 0 ? ", " : "");
        if (stop.hint) {
            write_length(writer, stop.position, formulas);
            continue;
        }
        write_color(writer, stop.color.is_current ? current : stop.color.color);
        if (stop.has_position) {
            writer.append(" ");
            write_length(writer, stop.position, formulas);
        }
    }
    writer.append(")");
}

// Writes letter-spacing as a browser computes it: 0 is normal.
template <class Writer>
void write_letter_spacing(Writer& writer, Length spacing, const LengthFormulas* formulas) noexcept {
    if (spacing.type == LengthType::pixels && spacing.value == 0.0F) {
        writer.append("normal");
        return;
    }
    write_length(writer, spacing, formulas);
}

// Writes a time in seconds, as a browser computes it: "0.25s".
template <class Writer> void write_seconds(Writer& writer, float seconds) noexcept {
    write_number(writer, seconds);
    writer.append("s");
}

// Writes a timing function as Chrome computes it: a keyword as the author
// wrote it, step-start and step-end as steps(), and each point of linear()
// with its input.
template <class Writer>
void write_easing(Writer& writer, const Easing& easing, const LinearPoints& points) noexcept {
    switch (easing.keyword) {
    case EasingKeyword::none:
        break;
    case EasingKeyword::linear:
        writer.append("linear");
        return;
    case EasingKeyword::ease:
        writer.append("ease");
        return;
    case EasingKeyword::ease_in:
        writer.append("ease-in");
        return;
    case EasingKeyword::ease_out:
        writer.append("ease-out");
        return;
    case EasingKeyword::ease_in_out:
        writer.append("ease-in-out");
        return;
    case EasingKeyword::step_start:
        writer.append("steps(1, start)");
        return;
    case EasingKeyword::step_end:
        writer.append("steps(1)");
        return;
    }
    switch (easing.kind) {
    case EasingKind::cubic_bezier:
        writer.append("cubic-bezier(");
        for (std::size_t index = 0; index < easing.bezier.size(); ++index) {
            writer.append(index != 0 ? ", " : "");
            write_number(writer, easing.bezier.at(index));
        }
        writer.append(")");
        return;
    case EasingKind::steps: {
        writer.append("steps(");
        write_decimal(writer, easing.steps, 0, 0);
        constexpr std::array<std::string_view, 6> names = {
            ", jump-start", "", ", jump-none", ", jump-both", ", start", "",
        };
        writer.append(names.at(static_cast<std::size_t>(easing.position)));
        writer.append(")");
        return;
    }
    case EasingKind::linear_points:
        writer.append("linear(");
        for (std::size_t index = 0; index < points.count; ++index) {
            const LinearPoint& point = points.points.at(index);
            writer.append(index != 0 ? ", " : "");
            write_number(writer, point.output);
            writer.append(" ");
            write_number(writer, point.input);
            writer.append("%");
        }
        writer.append(")");
        return;
    }
}

// Writes the computed value of a transition longhand: its part of each item.
template <class Writer>
void write_transition_longhand(Writer& writer, const Style& style, Property longhand) noexcept {
    const ListTokens& value = transition_tokens(style, longhand);
    const std::size_t count = list_item_count(value);
    for (std::size_t index = 0; index < count; ++index) {
        writer.append(index != 0 ? ", " : "");
        LinearPoints points;
        const TransitionItem item = read_transition_item(value, longhand, index, &points);
        switch (longhand) {
        case Property::transition_property:
            switch (item.target.kind) {
            case TransitionTargetKind::all:
                writer.append("all");
                break;
            case TransitionTargetKind::none:
                writer.append("none");
                break;
            case TransitionTargetKind::property:
                writer.append(property_name(item.target.property));
                break;
            case TransitionTargetKind::unknown:
                writer.append(item.target.name);
                break;
            }
            break;
        case Property::transition_duration:
            write_seconds(writer, item.duration);
            break;
        case Property::transition_delay:
            write_seconds(writer, item.delay);
            break;
        default:
            write_easing(writer, item.easing, points);
            break;
        }
    }
}

// Writes the name of an animation as a browser does (CSSOM, section 2.1): an
// identifier with escapes, or a string when the identifier would be a
// keyword. An empty name is none.
template <class Writer> void write_animation_name(Writer& writer, std::string_view name) noexcept {
    if (name.empty()) {
        writer.append("none");
        return;
    }
    if (is_reserved_animation_name(name)) {
        writer.append("\"");
        writer.append(name);
        writer.append("\"");
        return;
    }
    for (std::size_t index = 0; index < name.size(); ++index) {
        const char character = name[index];
        const std::string_view text = name.substr(index, 1);
        const bool digit = character >= '0' && character <= '9';
        if (digit && (index == 0 || (index == 1 && name[0] == '-'))) {
            writer.append("\\3");
            writer.append(text);
            writer.append(" ");
            continue;
        }
        const bool letter =
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
        const bool other = static_cast<unsigned char>(character) > 0x7FU || character == '_' ||
                           (character == '-' && name.size() > 1);
        writer.append(digit || letter || other ? "" : "\\");
        writer.append(text);
    }
}

// Writes the computed value of an animation longhand: its part of each item.
template <class Writer>
void write_animation_longhand(Writer& writer, const Style& style, Property longhand) noexcept {
    constexpr std::array<std::string_view, 4> directions = {
        "normal",
        "reverse",
        "alternate",
        "alternate-reverse",
    };
    constexpr std::array<std::string_view, 4> fills = {"none", "forwards", "backwards", "both"};
    const ListTokens& value = animation_tokens(style, longhand);
    const std::size_t count = list_item_count(value);
    for (std::size_t index = 0; index < count; ++index) {
        writer.append(index != 0 ? ", " : "");
        LinearPoints points;
        const AnimationItem item = read_animation_item(value, longhand, index, &points);
        switch (longhand) {
        case Property::animation_name:
            write_animation_name(writer, item.name);
            break;
        case Property::animation_duration:
            write_seconds(writer, item.duration);
            break;
        case Property::animation_delay:
            write_seconds(writer, item.delay);
            break;
        case Property::animation_iteration_count:
            if (item.iterations == std::numeric_limits<float>::infinity()) {
                writer.append("infinite");
            } else {
                write_number(writer, item.iterations);
            }
            break;
        case Property::animation_direction:
            writer.append(directions.at(static_cast<std::size_t>(item.direction)));
            break;
        case Property::animation_fill_mode:
            writer.append(fills.at(static_cast<std::size_t>(item.fill)));
            break;
        case Property::animation_play_state:
            writer.append(item.paused ? "paused" : "running");
            break;
        default:
            write_easing(writer, item.easing, points);
            break;
        }
    }
}

} // namespace detail

// The longhands that hold a length, other than the border widths: the
// computed length of `property` in `style`, or null for another property.
const Length* length_value(Property property, const Style& style) noexcept;
Length* length_value(Property property, Style& style) noexcept;

// Writes the computed value of the longhand `property` as a browser gives
// it, for example "10px" or "rgb(255, 0, 0)".
template <class Writer>
void write_value(Property property, const Style& style, Writer& writer) noexcept {
    if (const Length* length = length_value(property, style); length != nullptr) {
        detail::write_length(writer, *length, style.formulas);
        return;
    }
    const auto side_of = [property](Property first) noexcept {
        return static_cast<std::size_t>(property) - static_cast<std::size_t>(first);
    };
    switch (property) {
    case Property::font_size:
        detail::write_length(writer, style.font_size);
        return;
    case Property::color:
        detail::write_color(writer, style.color);
        return;
    case Property::font_family:
        detail::write_font_families(writer, style);
        return;
    case Property::font_weight:
        detail::write_number(writer, style.font_weight);
        return;
    case Property::font_style:
        writer.append(keyword_name(style.font_style));
        return;
    case Property::line_height:
        detail::write_line_height(writer, style);
        return;
    case Property::letter_spacing:
        detail::write_letter_spacing(writer, style.letter_spacing, style.formulas);
        return;
    case Property::text_align:
        writer.append(keyword_name(style.text_align));
        return;
    case Property::white_space:
        writer.append(keyword_name(style.white_space));
        return;
    case Property::text_overflow:
        writer.append(keyword_name(style.text_overflow));
        return;
    case Property::pointer_events:
        writer.append(keyword_name(style.pointer_events));
        return;
    case Property::text_shadow:
        if (style.text_shadow_count == 0) {
            writer.append("none");
        }
        for (std::size_t index = 0; index < style.text_shadow_count; ++index) {
            const TextShadow& shadow = std::span(style.text_shadows)[index];
            if (index != 0) {
                writer.append(", ");
            }
            detail::write_color(writer, shadow.color.is_current ? style.color : shadow.color.color);
            writer.append(" ");
            detail::write_length(writer, shadow.x);
            writer.append(" ");
            detail::write_length(writer, shadow.y);
            writer.append(" ");
            detail::write_length(writer, shadow.blur);
        }
        return;
    case Property::overflow_x:
        writer.append(keyword_name(computed_overflow(style).x));
        return;
    case Property::overflow_y:
        writer.append(keyword_name(computed_overflow(style).y));
        return;
    case Property::display:
        writer.append(keyword_name(style.display));
        return;
    case Property::position:
        writer.append(keyword_name(style.position));
        return;
    case Property::z_index:
        detail::write_z_index(writer, style);
        return;
    case Property::box_sizing:
        writer.append(keyword_name(style.box_sizing));
        return;
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
        detail::write_length(writer, style.border_width(side_of(Property::border_top_width)));
        return;
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style:
        writer.append(
            keyword_name(std::span(style.border_style)[side_of(Property::border_top_style)]));
        return;
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color: {
        const ColorValue& color =
            std::span(style.border_color)[side_of(Property::border_top_color)];
        detail::write_color(writer, color.is_current ? style.color : color.color);
        return;
    }
    case Property::flex_direction:
        writer.append(keyword_name(style.flex_direction));
        return;
    case Property::flex_wrap:
        writer.append(keyword_name(style.flex_wrap));
        return;
    case Property::flex_grow:
        detail::write_number(writer, style.flex_grow);
        return;
    case Property::flex_shrink:
        detail::write_number(writer, style.flex_shrink);
        return;
    case Property::justify_content:
        writer.append(keyword_name(style.justify_content));
        return;
    case Property::align_items:
        writer.append(keyword_name(style.align_items));
        return;
    case Property::align_self:
        writer.append(keyword_name(style.align_self));
        return;
    case Property::align_content:
        writer.append(keyword_name(style.align_content));
        return;
    case Property::justify_items:
        writer.append(keyword_name(style.justify_items));
        return;
    case Property::justify_self:
        writer.append(keyword_name(style.justify_self));
        return;
    case Property::grid_template_columns:
    case Property::grid_template_rows:
    case Property::grid_auto_columns:
    case Property::grid_auto_rows:
        detail::write_tracks(writer, track_list(property, style),
                             property <= Property::grid_template_rows ? "none" : "auto",
                             style.formulas);
        return;
    case Property::grid_auto_flow:
        writer.append(keyword_name(style.grid_auto_flow));
        return;
    case Property::grid_row_start:
    case Property::grid_row_end:
    case Property::grid_column_start:
    case Property::grid_column_end:
        detail::write_grid_line(writer, grid_line(style, property));
        return;
    case Property::aspect_ratio:
        detail::write_aspect_ratio(writer, style.aspect_ratio);
        return;
    case Property::background_color:
        detail::write_color(writer, style.background_color);
        return;
    case Property::accent_color:
        detail::write_accent_color(writer, style);
        return;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right: {
        const std::string_view target = nav_target(style, property);
        if (target.empty()) {
            writer.append("auto");
        } else {
            writer.append("#");
            writer.append(target);
        }
        return;
    }
    case Property::border_top_left_radius:
    case Property::border_top_right_radius:
    case Property::border_bottom_right_radius:
    case Property::border_bottom_left_radius:
        detail::write_corner_radius(
            writer, std::span(style.radii)[side_of(Property::border_top_left_radius)],
            style.formulas);
        return;
    case Property::box_shadow:
        detail::write_box_shadows(writer, style);
        return;
    case Property::background_image:
        detail::write_image(writer, style.background_image, style.color, style.formulas);
        return;
    case Property::opacity:
        detail::write_number(writer, style.opacity);
        return;
    case Property::transform:
        detail::write_transforms(writer, style);
        return;
    case Property::transform_origin:
        detail::write_length(writer, style.transform_origin[0], style.formulas);
        writer.append(" ");
        detail::write_length(writer, style.transform_origin[1], style.formulas);
        return;
    case Property::background_size:
        detail::write_background_size(writer, style.background_size, style.formulas);
        return;
    case Property::background_position:
        detail::write_position(writer, style.background_position, style.formulas);
        return;
    case Property::background_repeat:
        writer.append(repeat_name(style.background_repeat));
        return;
    case Property::transition_property:
    case Property::transition_duration:
    case Property::transition_timing_function:
    case Property::transition_delay:
        detail::write_transition_longhand(writer, style, property);
        return;
    case Property::animation_name:
    case Property::animation_duration:
    case Property::animation_timing_function:
    case Property::animation_delay:
    case Property::animation_iteration_count:
    case Property::animation_direction:
    case Property::animation_fill_mode:
    case Property::animation_play_state:
        detail::write_animation_longhand(writer, style, property);
        return;
    case Property::rk_nine_slice:
        if (style.nine_slice.url.empty()) {
            writer.append("none");
            return;
        }
        writer.append("url(\"");
        writer.append(style.nine_slice.url);
        writer.append("\")");
        for (const float inset : style.nine_slice.insets) {
            writer.append(" ");
            detail::write_number(writer, inset);
        }
        return;
    default:
        // The length properties are above, and a shorthand has no computed
        // value of its own.
        return;
    }
}

} // namespace rakit::ui
