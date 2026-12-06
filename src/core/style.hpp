#pragma once

#include "core/css_tokenizer.hpp"
#include "core/text_writer.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha;
};

// A color property value: a color, or currentcolor, which is the value of
// the color property of the element.
struct ColorValue {
    Color color;
    bool is_current;
};

enum class LengthType : std::uint8_t {
    pixels,
    percent,
    auto_value,
    none,
    normal,
    content,
};

// A computed length: pixels, a percentage that layout resolves, or a
// keyword.
struct Length {
    // Pixels or a percentage. 0 for a keyword.
    float value;
    LengthType type;

    [[nodiscard]] bool is_auto() const noexcept { return type == LengthType::auto_value; }
};

constexpr Length pixels(float value) noexcept {
    return Length{.value = value, .type = LengthType::pixels};
}

constexpr Length keyword_length(LengthType type) noexcept {
    return Length{.value = 0.0F, .type = type};
}

enum class Display : std::uint8_t {
    block,
    flex,
    none,
};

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

// The values of justify-content, align-items, align-self and
// align-content. Each property accepts only some of them.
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

// The indices of the four sides in the arrays of a style.
constexpr std::size_t side_top = 0;
constexpr std::size_t side_right = 1;
constexpr std::size_t side_bottom = 2;
constexpr std::size_t side_left = 3;
constexpr std::size_t side_count = 4;

// The properties that the library supports, other than custom properties:
// first the longhands, then the shorthands. font-size is first, because em
// in the other properties uses it.
enum class Property : std::uint8_t {
    font_size,
    display,
    box_sizing,
    width,
    height,
    min_width,
    min_height,
    max_width,
    max_height,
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
    background_color,
    rk_nav_up,
    rk_nav_down,
    rk_nav_left,
    rk_nav_right,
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
};

constexpr std::size_t longhand_count = static_cast<std::size_t>(Property::rk_nav_right) + 1;
constexpr std::size_t property_count = static_cast<std::size_t>(Property::gap) + 1;
constexpr std::size_t nav_direction_count = 4;

constexpr bool is_shorthand(Property property) noexcept {
    return static_cast<std::size_t>(property) >= longhand_count;
}

// The longhands that a property sets: its own longhands for a shorthand, and
// the property itself for a longhand.
std::span<const Property> longhands_of(const Property& property) noexcept;

// True for a property that inherits: an element with no declaration for it
// gets the value of its parent.
constexpr bool inherits(Property property) noexcept {
    return property == Property::font_size;
}

// The font size of the root when no style sets it.
constexpr float initial_font_size = 16.0F;
// The initial border width, medium.
constexpr float medium_border_width = 3.0F;

// The size of the screen in CSS px, and the device pixels in one CSS px.
struct Viewport {
    float width;
    float height;
    float pixel_ratio;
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
};

// The computed values of an element. A value that the cascade does not set
// has its initial value.
struct Style {
    float font_size = initial_font_size;
    Display display = Display::block;
    BoxSizing box_sizing = BoxSizing::content_box;
    Length width = keyword_length(LengthType::auto_value);
    Length height = keyword_length(LengthType::auto_value);
    Length min_width = keyword_length(LengthType::auto_value);
    Length min_height = keyword_length(LengthType::auto_value);
    Length max_width = keyword_length(LengthType::none);
    Length max_height = keyword_length(LengthType::none);
    // Top, right, bottom and left (side_top and the other indices).
    std::array<Length, side_count> margin{pixels(0.0F), pixels(0.0F), pixels(0.0F), pixels(0.0F)};
    std::array<Length, side_count> padding{pixels(0.0F), pixels(0.0F), pixels(0.0F), pixels(0.0F)};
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
        ColorValue{.color = {}, .is_current = true},
        ColorValue{.color = {}, .is_current = true},
        ColorValue{.color = {}, .is_current = true},
        ColorValue{.color = {}, .is_current = true},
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
    Color background_color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    // The id of the element that gamepad focus moves to in each direction
    // (up, down, left, right), with no '#'. Empty for auto.
    std::array<std::string_view, nav_direction_count> nav{};
    // The custom properties of the element: a range in the custom property
    // list of the computed styles.
    std::uint32_t first_custom = 0;
    std::uint32_t custom_count = 0;

    // The computed border width of a side: 0 when the side has no style.
    [[nodiscard]] float border_width(std::size_t side) const noexcept {
        const BorderStyle line = std::span(border_style)[side];
        return line == BorderStyle::none || line == BorderStyle::hidden
                   ? 0.0F
                   : std::span(border_widths)[side];
    }
};

// Why the cascade does not use a value.
enum class ValueResult : std::uint8_t {
    invalid,
    too_large,
    unknown_property,
    // A display value that the library does not support yet. The style gets
    // display: block, with a warning.
    display_as_block,
};

// Finds a property by its name, in any ASCII case. Gives
// ValueResult::unknown_property for a name that the library does not
// support.
std::expected<Property, ValueResult> find_property(std::string_view name) noexcept;

// What a valid value of `property` looks like, for a warning.
std::string_view expected_value(Property property) noexcept;

// Sets `property` of `style` from the tokens of a value: no white space at
// the start or the end, no var() and no CSS-wide keyword. A shorthand sets
// each of its longhands.
std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             const ValueContext& context, Style& style) noexcept;

// Copies the value of the longhand `property` from one style to another.
void copy_value(Property property, const Style& from, Style& target) noexcept;

// The target id of a -rk-nav-* property.
inline std::string_view& nav_target(Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

inline std::string_view nav_target(const Style& style, Property property) noexcept {
    return std::span(style.nav)[static_cast<std::size_t>(property) -
                                static_cast<std::size_t>(Property::rk_nav_up)];
}

// The largest length in pixels. Each integer up to it has an exact float, and
// a sum of a few such lengths stays finite.
constexpr float max_length = 16777216.0F;

// The name of a keyword value, as a browser gives it.
std::string_view keyword_name(Display value) noexcept;
std::string_view keyword_name(BoxSizing value) noexcept;
std::string_view keyword_name(BorderStyle value) noexcept;
std::string_view keyword_name(FlexDirection value) noexcept;
std::string_view keyword_name(FlexWrap value) noexcept;
std::string_view keyword_name(Alignment value) noexcept;

namespace detail {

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

template <class Writer> void write_length(Writer& writer, Length length) noexcept {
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
    }
}

template <class Writer> void write_byte(Writer& writer, std::uint8_t value) noexcept {
    write_decimal(writer, value, 0, 0);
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

} // namespace detail

// The longhands that hold a length, other than the border widths: the
// computed length of `property` in `style`, or null for another property.
const Length* length_value(Property property, const Style& style) noexcept;

// Writes the computed value of the longhand `property` as a browser gives
// it, for example "10px" or "rgb(255, 0, 0)".
template <class Writer>
void write_value(Property property, const Style& style, Writer& writer) noexcept {
    if (const Length* length = length_value(property, style); length != nullptr) {
        detail::write_length(writer, *length);
        return;
    }
    const auto side_of = [property](Property first) noexcept {
        return static_cast<std::size_t>(property) - static_cast<std::size_t>(first);
    };
    switch (property) {
    case Property::font_size:
        detail::write_length(writer, style.font_size);
        return;
    case Property::display:
        writer.append(keyword_name(style.display));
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
        // The library has no color property yet, so currentcolor is its
        // initial value, opaque black.
        constexpr std::uint8_t opaque = 0xFF;
        detail::write_color(writer, color.is_current
                                        ? Color{.red = 0, .green = 0, .blue = 0, .alpha = opaque}
                                        : color.color);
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
    case Property::background_color:
        detail::write_color(writer, style.background_color);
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
    default:
        // The length properties are above, and a shorthand has no computed
        // value of its own.
        return;
    }
}

} // namespace rakit::ui
