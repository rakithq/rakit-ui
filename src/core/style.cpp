#include "core/style.hpp"

#include "core/css_tokenizer.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

struct PropertyInfo {
    std::string_view name;
    Property property;
};

constexpr std::array<PropertyInfo, property_count> properties = {
    PropertyInfo{.name = "font-size", .property = Property::font_size},
    PropertyInfo{.name = "display", .property = Property::display},
    PropertyInfo{.name = "box-sizing", .property = Property::box_sizing},
    PropertyInfo{.name = "width", .property = Property::width},
    PropertyInfo{.name = "height", .property = Property::height},
    PropertyInfo{.name = "min-width", .property = Property::min_width},
    PropertyInfo{.name = "min-height", .property = Property::min_height},
    PropertyInfo{.name = "max-width", .property = Property::max_width},
    PropertyInfo{.name = "max-height", .property = Property::max_height},
    PropertyInfo{.name = "margin-top", .property = Property::margin_top},
    PropertyInfo{.name = "margin-right", .property = Property::margin_right},
    PropertyInfo{.name = "margin-bottom", .property = Property::margin_bottom},
    PropertyInfo{.name = "margin-left", .property = Property::margin_left},
    PropertyInfo{.name = "padding-top", .property = Property::padding_top},
    PropertyInfo{.name = "padding-right", .property = Property::padding_right},
    PropertyInfo{.name = "padding-bottom", .property = Property::padding_bottom},
    PropertyInfo{.name = "padding-left", .property = Property::padding_left},
    PropertyInfo{.name = "border-top-width", .property = Property::border_top_width},
    PropertyInfo{.name = "border-right-width", .property = Property::border_right_width},
    PropertyInfo{.name = "border-bottom-width", .property = Property::border_bottom_width},
    PropertyInfo{.name = "border-left-width", .property = Property::border_left_width},
    PropertyInfo{.name = "border-top-style", .property = Property::border_top_style},
    PropertyInfo{.name = "border-right-style", .property = Property::border_right_style},
    PropertyInfo{.name = "border-bottom-style", .property = Property::border_bottom_style},
    PropertyInfo{.name = "border-left-style", .property = Property::border_left_style},
    PropertyInfo{.name = "border-top-color", .property = Property::border_top_color},
    PropertyInfo{.name = "border-right-color", .property = Property::border_right_color},
    PropertyInfo{.name = "border-bottom-color", .property = Property::border_bottom_color},
    PropertyInfo{.name = "border-left-color", .property = Property::border_left_color},
    PropertyInfo{.name = "flex-direction", .property = Property::flex_direction},
    PropertyInfo{.name = "flex-wrap", .property = Property::flex_wrap},
    PropertyInfo{.name = "flex-grow", .property = Property::flex_grow},
    PropertyInfo{.name = "flex-shrink", .property = Property::flex_shrink},
    PropertyInfo{.name = "flex-basis", .property = Property::flex_basis},
    PropertyInfo{.name = "row-gap", .property = Property::row_gap},
    PropertyInfo{.name = "column-gap", .property = Property::column_gap},
    PropertyInfo{.name = "justify-content", .property = Property::justify_content},
    PropertyInfo{.name = "align-items", .property = Property::align_items},
    PropertyInfo{.name = "align-self", .property = Property::align_self},
    PropertyInfo{.name = "align-content", .property = Property::align_content},
    PropertyInfo{.name = "background-color", .property = Property::background_color},
    PropertyInfo{.name = "-rk-nav-up", .property = Property::rk_nav_up},
    PropertyInfo{.name = "-rk-nav-down", .property = Property::rk_nav_down},
    PropertyInfo{.name = "-rk-nav-left", .property = Property::rk_nav_left},
    PropertyInfo{.name = "-rk-nav-right", .property = Property::rk_nav_right},
    PropertyInfo{.name = "margin", .property = Property::margin},
    PropertyInfo{.name = "padding", .property = Property::padding},
    PropertyInfo{.name = "border", .property = Property::border},
    PropertyInfo{.name = "border-top", .property = Property::border_top},
    PropertyInfo{.name = "border-right", .property = Property::border_right},
    PropertyInfo{.name = "border-bottom", .property = Property::border_bottom},
    PropertyInfo{.name = "border-left", .property = Property::border_left},
    PropertyInfo{.name = "border-width", .property = Property::border_width},
    PropertyInfo{.name = "border-style", .property = Property::border_style},
    PropertyInfo{.name = "border-color", .property = Property::border_color},
    PropertyInfo{.name = "flex", .property = Property::flex},
    PropertyInfo{.name = "flex-flow", .property = Property::flex_flow},
    PropertyInfo{.name = "gap", .property = Property::gap},
};

// The longhand properties in enum order, so that a longhand can give a span
// of one item.
constexpr std::array<Property, longhand_count> all_longhands = [] {
    std::array<Property, longhand_count> list{};
    for (std::size_t index = 0; index < longhand_count; ++index) {
        list.at(index) = static_cast<Property>(index);
    }
    return list;
}();

constexpr std::array<Property, side_count> margin_longhands = {
    Property::margin_top,
    Property::margin_right,
    Property::margin_bottom,
    Property::margin_left,
};
constexpr std::array<Property, side_count> padding_longhands = {
    Property::padding_top,
    Property::padding_right,
    Property::padding_bottom,
    Property::padding_left,
};
constexpr std::array<Property, side_count> border_width_longhands = {
    Property::border_top_width,
    Property::border_right_width,
    Property::border_bottom_width,
    Property::border_left_width,
};
constexpr std::array<Property, side_count> border_style_longhands = {
    Property::border_top_style,
    Property::border_right_style,
    Property::border_bottom_style,
    Property::border_left_style,
};
constexpr std::array<Property, side_count> border_color_longhands = {
    Property::border_top_color,
    Property::border_right_color,
    Property::border_bottom_color,
    Property::border_left_color,
};
constexpr std::array<Property, side_count * 3> border_longhands = {
    Property::border_top_width,    Property::border_right_width,  Property::border_bottom_width,
    Property::border_left_width,   Property::border_top_style,    Property::border_right_style,
    Property::border_bottom_style, Property::border_left_style,   Property::border_top_color,
    Property::border_right_color,  Property::border_bottom_color, Property::border_left_color,
};
constexpr std::array<std::array<Property, 3>, side_count> border_side_longhands = {
    std::array<Property, 3>{
        Property::border_top_width,
        Property::border_top_style,
        Property::border_top_color,
    },
    std::array<Property, 3>{
        Property::border_right_width,
        Property::border_right_style,
        Property::border_right_color,
    },
    std::array<Property, 3>{
        Property::border_bottom_width,
        Property::border_bottom_style,
        Property::border_bottom_color,
    },
    std::array<Property, 3>{
        Property::border_left_width,
        Property::border_left_style,
        Property::border_left_color,
    },
};
constexpr std::array<Property, 3> flex_longhands = {
    Property::flex_grow,
    Property::flex_shrink,
    Property::flex_basis,
};
constexpr std::array<Property, 2> flex_flow_longhands = {
    Property::flex_direction,
    Property::flex_wrap,
};
constexpr std::array<Property, 2> gap_longhands = {Property::row_gap, Property::column_gap};

std::size_t offset_from(Property property, Property first) noexcept {
    return static_cast<std::size_t>(property) - static_cast<std::size_t>(first);
}

// The parts of a value, split at white space. A function or a block is one
// part.
class Components {
  public:
    static constexpr std::size_t capacity = 8;

    // Gives false when the value has more than `capacity` parts.
    bool split(std::span<const Token> value) noexcept {
        std::size_t index = 0;
        while (index < value.size()) {
            if (value[index].type == TokenType::whitespace) {
                ++index;
                continue;
            }
            if (count_ == capacity) {
                return false;
            }
            const std::size_t end =
                opens_block(value[index].type) ? block_end(value, index) : index + 1;
            parts_.at(count_++) = value.subspan(index, end - index);
            index = end;
        }
        return true;
    }

    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    [[nodiscard]] std::span<const Token> operator[](std::size_t index) const noexcept {
        return parts_.at(index);
    }
    // The token of a part with one token, or null.
    [[nodiscard]] const Token* single(std::size_t index) const noexcept {
        return parts_.at(index).size() == 1 ? parts_.at(index).data() : nullptr;
    }

  private:
    std::array<std::span<const Token>, capacity> parts_{};
    std::size_t count_ = 0;
};

using LengthResult = std::expected<Length, ValueResult>;

struct LengthRules {
    bool allow_negative;
    bool allow_percent;
};

struct UnitInfo {
    std::string_view name;
    // The factor to px. 0 for a unit that depends on the context.
    double to_pixels;
};

constexpr double pixels_per_inch = 96.0;
constexpr double centimeters_per_inch = 2.54;
constexpr double points_per_inch = 72.0;
constexpr double picas_per_inch = 6.0;
constexpr double millimeters_per_centimeter = 10.0;
constexpr double quarters_per_centimeter = 40.0;

constexpr std::array<UnitInfo, 13> units = {
    UnitInfo{.name = "px", .to_pixels = 1.0},
    UnitInfo{.name = "em", .to_pixels = 0.0},
    UnitInfo{.name = "rem", .to_pixels = 0.0},
    UnitInfo{.name = "vw", .to_pixels = 0.0},
    UnitInfo{.name = "vh", .to_pixels = 0.0},
    UnitInfo{.name = "vmin", .to_pixels = 0.0},
    UnitInfo{.name = "vmax", .to_pixels = 0.0},
    UnitInfo{.name = "in", .to_pixels = pixels_per_inch},
    UnitInfo{.name = "cm", .to_pixels = pixels_per_inch / centimeters_per_inch},
    UnitInfo{
        .name = "mm",
        .to_pixels = pixels_per_inch / centimeters_per_inch / millimeters_per_centimeter,
    },
    UnitInfo{
        .name = "q",
        .to_pixels = pixels_per_inch / centimeters_per_inch / quarters_per_centimeter,
    },
    UnitInfo{.name = "pt", .to_pixels = pixels_per_inch / points_per_inch},
    UnitInfo{.name = "pc", .to_pixels = pixels_per_inch / picas_per_inch},
};

// The px in one unit of a length that depends on the context, such as em.
double context_unit(std::string_view unit, const ValueContext& context) noexcept {
    constexpr double hundred = 100.0;
    const auto width = static_cast<double>(context.viewport.width);
    const auto height = static_cast<double>(context.viewport.height);
    if (equals_ignoring_ascii_case(unit, "em")) {
        return static_cast<double>(context.font_size);
    }
    if (equals_ignoring_ascii_case(unit, "rem")) {
        return static_cast<double>(context.root_font_size);
    }
    if (equals_ignoring_ascii_case(unit, "vw")) {
        return width / hundred;
    }
    if (equals_ignoring_ascii_case(unit, "vh")) {
        return height / hundred;
    }
    if (equals_ignoring_ascii_case(unit, "vmin")) {
        return std::min(width, height) / hundred;
    }
    return std::max(width, height) / hundred;
}

// Gives ValueResult::too_large for a value whose size is more than
// max_length. A NaN or an infinite value is too large too.
std::expected<float, ValueResult> limited(double value) noexcept {
    const double size = value < 0.0 ? -value : value;
    if (!(size <= static_cast<double>(max_length))) {
        return std::unexpected(ValueResult::too_large);
    }
    return static_cast<float>(value);
}

// A length such as "10px", "1.5em" or "0", or a percentage such as "50%".
LengthResult parse_length(const Token& token, const ValueContext& context,
                          LengthRules rules) noexcept {
    if (token.type == TokenType::number && token.number == 0.0) {
        return pixels(0.0F);
    }
    const bool percent = token.type == TokenType::percentage && rules.allow_percent;
    if ((!percent && token.type != TokenType::dimension) ||
        (!rules.allow_negative && token.number < 0.0)) {
        return std::unexpected(ValueResult::invalid);
    }
    if (percent) {
        const std::expected<float, ValueResult> value = limited(token.number);
        if (!value) {
            return std::unexpected(value.error());
        }
        return Length{.value = *value, .type = LengthType::percent};
    }
    // CSS units do not depend on case.
    // A loop and not std::ranges::find_if, whose iterator is not a pointer
    // with all standard libraries.
    const UnitInfo* unit = nullptr;
    for (const UnitInfo& info : units) {
        if (equals_ignoring_ascii_case(token.value, info.name)) {
            unit = &info;
            break;
        }
    }
    if (unit == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    const double factor =
        unit->to_pixels != 0.0 ? unit->to_pixels : context_unit(token.value, context);
    const std::expected<float, ValueResult> value = limited(token.number * factor);
    if (!value) {
        return std::unexpected(value.error());
    }
    return pixels(*value);
}

// A width or a height: auto, or a length or percentage of 0 or more.
LengthResult parse_size(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "auto")) {
        return keyword_length(LengthType::auto_value);
    }
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

LengthResult parse_max_size(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "none")) {
        return keyword_length(LengthType::none);
    }
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

LengthResult parse_margin(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "auto")) {
        return keyword_length(LengthType::auto_value);
    }
    return parse_length(token, context, LengthRules{.allow_negative = true, .allow_percent = true});
}

LengthResult parse_padding(const Token& token, const ValueContext& context) noexcept {
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

LengthResult parse_gap(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "normal")) {
        return keyword_length(LengthType::normal);
    }
    return parse_length(token, context,
                        LengthRules{.allow_negative = false, .allow_percent = true});
}

LengthResult parse_flex_basis(const Token& token, const ValueContext& context) noexcept {
    if (is_ident(token, "content")) {
        return keyword_length(LengthType::content);
    }
    return parse_size(token, context);
}

// A border width: thin, medium, thick, or a length of 0 or more.
std::expected<float, ValueResult> parse_line_width(const Token& token,
                                                   const ValueContext& context) noexcept {
    constexpr float thin = 1.0F;
    constexpr float medium = 3.0F;
    constexpr float thick = 5.0F;
    if (is_ident(token, "thin")) {
        return thin;
    }
    if (is_ident(token, "medium")) {
        return medium;
    }
    if (is_ident(token, "thick")) {
        return thick;
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = false});
    if (!length) {
        return std::unexpected(length.error());
    }
    return length->value;
}

// The font size of a keyword such as small, in px, or 0 for another word
// (CSS Fonts 4, section 2.5).
float font_size_keyword(const Token& token) noexcept {
    struct Keyword {
        std::string_view name;
        float pixels;
    };
    constexpr std::array<Keyword, 8> keywords = {
        Keyword{.name = "xx-small", .pixels = 9.0F},  Keyword{.name = "x-small", .pixels = 10.0F},
        Keyword{.name = "small", .pixels = 13.0F},    Keyword{.name = "medium", .pixels = 16.0F},
        Keyword{.name = "large", .pixels = 18.0F},    Keyword{.name = "x-large", .pixels = 24.0F},
        Keyword{.name = "xx-large", .pixels = 32.0F}, Keyword{.name = "xxx-large", .pixels = 48.0F},
    };
    for (const Keyword& keyword : keywords) {
        if (is_ident(token, keyword.name)) {
            return keyword.pixels;
        }
    }
    return 0.0F;
}

// The font size: em and percentages are parts of the font size of the
// parent, in `context.font_size`.
std::expected<float, ValueResult> parse_font_size(const Token& token,
                                                  const ValueContext& context) noexcept {
    // A browser uses this ratio between two sizes for smaller and larger.
    constexpr float relative_ratio = 1.2F;
    constexpr double hundred = 100.0;
    if (const float keyword = font_size_keyword(token); keyword != 0.0F) {
        return keyword;
    }
    if (is_ident(token, "smaller")) {
        return context.font_size / relative_ratio;
    }
    if (is_ident(token, "larger")) {
        return limited(static_cast<double>(context.font_size * relative_ratio));
    }
    const LengthResult length =
        parse_length(token, context, LengthRules{.allow_negative = false, .allow_percent = true});
    if (!length) {
        return std::unexpected(length.error());
    }
    if (length->type == LengthType::percent) {
        return limited(static_cast<double>(context.font_size) * static_cast<double>(length->value) /
                       hundred);
    }
    return length->value;
}

std::expected<float, ValueResult> parse_factor(const Token& token) noexcept {
    if (token.type != TokenType::number || token.number < 0.0) {
        return std::unexpected(ValueResult::invalid);
    }
    return limited(token.number);
}

struct NamedColor {
    std::string_view name;
    std::uint32_t rgb;
};

// The named colors of CSS Color 4, section 6.1.
constexpr std::array<NamedColor, 148> named_colors = {
    {
        {.name = "aliceblue", .rgb = 0xF0F8FF},
        {.name = "antiquewhite", .rgb = 0xFAEBD7},
        {.name = "aqua", .rgb = 0x00FFFF},
        {.name = "aquamarine", .rgb = 0x7FFFD4},
        {.name = "azure", .rgb = 0xF0FFFF},
        {.name = "beige", .rgb = 0xF5F5DC},
        {.name = "bisque", .rgb = 0xFFE4C4},
        {.name = "black", .rgb = 0x000000},
        {.name = "blanchedalmond", .rgb = 0xFFEBCD},
        {.name = "blue", .rgb = 0x0000FF},
        {.name = "blueviolet", .rgb = 0x8A2BE2},
        {.name = "brown", .rgb = 0xA52A2A},
        {.name = "burlywood", .rgb = 0xDEB887},
        {.name = "cadetblue", .rgb = 0x5F9EA0},
        {.name = "chartreuse", .rgb = 0x7FFF00},
        {.name = "chocolate", .rgb = 0xD2691E},
        {.name = "coral", .rgb = 0xFF7F50},
        {.name = "cornflowerblue", .rgb = 0x6495ED},
        {.name = "cornsilk", .rgb = 0xFFF8DC},
        {.name = "crimson", .rgb = 0xDC143C},
        {.name = "cyan", .rgb = 0x00FFFF},
        {.name = "darkblue", .rgb = 0x00008B},
        {.name = "darkcyan", .rgb = 0x008B8B},
        {.name = "darkgoldenrod", .rgb = 0xB8860B},
        {.name = "darkgray", .rgb = 0xA9A9A9},
        {.name = "darkgreen", .rgb = 0x006400},
        {.name = "darkgrey", .rgb = 0xA9A9A9},
        {.name = "darkkhaki", .rgb = 0xBDB76B},
        {.name = "darkmagenta", .rgb = 0x8B008B},
        {.name = "darkolivegreen", .rgb = 0x556B2F},
        {.name = "darkorange", .rgb = 0xFF8C00},
        {.name = "darkorchid", .rgb = 0x9932CC},
        {.name = "darkred", .rgb = 0x8B0000},
        {.name = "darksalmon", .rgb = 0xE9967A},
        {.name = "darkseagreen", .rgb = 0x8FBC8F},
        {.name = "darkslateblue", .rgb = 0x483D8B},
        {.name = "darkslategray", .rgb = 0x2F4F4F},
        {.name = "darkslategrey", .rgb = 0x2F4F4F},
        {.name = "darkturquoise", .rgb = 0x00CED1},
        {.name = "darkviolet", .rgb = 0x9400D3},
        {.name = "deeppink", .rgb = 0xFF1493},
        {.name = "deepskyblue", .rgb = 0x00BFFF},
        {.name = "dimgray", .rgb = 0x696969},
        {.name = "dimgrey", .rgb = 0x696969},
        {.name = "dodgerblue", .rgb = 0x1E90FF},
        {.name = "firebrick", .rgb = 0xB22222},
        {.name = "floralwhite", .rgb = 0xFFFAF0},
        {.name = "forestgreen", .rgb = 0x228B22},
        {.name = "fuchsia", .rgb = 0xFF00FF},
        {.name = "gainsboro", .rgb = 0xDCDCDC},
        {.name = "ghostwhite", .rgb = 0xF8F8FF},
        {.name = "gold", .rgb = 0xFFD700},
        {.name = "goldenrod", .rgb = 0xDAA520},
        {.name = "gray", .rgb = 0x808080},
        {.name = "green", .rgb = 0x008000},
        {.name = "greenyellow", .rgb = 0xADFF2F},
        {.name = "grey", .rgb = 0x808080},
        {.name = "honeydew", .rgb = 0xF0FFF0},
        {.name = "hotpink", .rgb = 0xFF69B4},
        {.name = "indianred", .rgb = 0xCD5C5C},
        {.name = "indigo", .rgb = 0x4B0082},
        {.name = "ivory", .rgb = 0xFFFFF0},
        {.name = "khaki", .rgb = 0xF0E68C},
        {.name = "lavender", .rgb = 0xE6E6FA},
        {.name = "lavenderblush", .rgb = 0xFFF0F5},
        {.name = "lawngreen", .rgb = 0x7CFC00},
        {.name = "lemonchiffon", .rgb = 0xFFFACD},
        {.name = "lightblue", .rgb = 0xADD8E6},
        {.name = "lightcoral", .rgb = 0xF08080},
        {.name = "lightcyan", .rgb = 0xE0FFFF},
        {.name = "lightgoldenrodyellow", .rgb = 0xFAFAD2},
        {.name = "lightgray", .rgb = 0xD3D3D3},
        {.name = "lightgreen", .rgb = 0x90EE90},
        {.name = "lightgrey", .rgb = 0xD3D3D3},
        {.name = "lightpink", .rgb = 0xFFB6C1},
        {.name = "lightsalmon", .rgb = 0xFFA07A},
        {.name = "lightseagreen", .rgb = 0x20B2AA},
        {.name = "lightskyblue", .rgb = 0x87CEFA},
        {.name = "lightslategray", .rgb = 0x778899},
        {.name = "lightslategrey", .rgb = 0x778899},
        {.name = "lightsteelblue", .rgb = 0xB0C4DE},
        {.name = "lightyellow", .rgb = 0xFFFFE0},
        {.name = "lime", .rgb = 0x00FF00},
        {.name = "limegreen", .rgb = 0x32CD32},
        {.name = "linen", .rgb = 0xFAF0E6},
        {.name = "magenta", .rgb = 0xFF00FF},
        {.name = "maroon", .rgb = 0x800000},
        {.name = "mediumaquamarine", .rgb = 0x66CDAA},
        {.name = "mediumblue", .rgb = 0x0000CD},
        {.name = "mediumorchid", .rgb = 0xBA55D3},
        {.name = "mediumpurple", .rgb = 0x9370DB},
        {.name = "mediumseagreen", .rgb = 0x3CB371},
        {.name = "mediumslateblue", .rgb = 0x7B68EE},
        {.name = "mediumspringgreen", .rgb = 0x00FA9A},
        {.name = "mediumturquoise", .rgb = 0x48D1CC},
        {.name = "mediumvioletred", .rgb = 0xC71585},
        {.name = "midnightblue", .rgb = 0x191970},
        {.name = "mintcream", .rgb = 0xF5FFFA},
        {.name = "mistyrose", .rgb = 0xFFE4E1},
        {.name = "moccasin", .rgb = 0xFFE4B5},
        {.name = "navajowhite", .rgb = 0xFFDEAD},
        {.name = "navy", .rgb = 0x000080},
        {.name = "oldlace", .rgb = 0xFDF5E6},
        {.name = "olive", .rgb = 0x808000},
        {.name = "olivedrab", .rgb = 0x6B8E23},
        {.name = "orange", .rgb = 0xFFA500},
        {.name = "orangered", .rgb = 0xFF4500},
        {.name = "orchid", .rgb = 0xDA70D6},
        {.name = "palegoldenrod", .rgb = 0xEEE8AA},
        {.name = "palegreen", .rgb = 0x98FB98},
        {.name = "paleturquoise", .rgb = 0xAFEEEE},
        {.name = "palevioletred", .rgb = 0xDB7093},
        {.name = "papayawhip", .rgb = 0xFFEFD5},
        {.name = "peachpuff", .rgb = 0xFFDAB9},
        {.name = "peru", .rgb = 0xCD853F},
        {.name = "pink", .rgb = 0xFFC0CB},
        {.name = "plum", .rgb = 0xDDA0DD},
        {.name = "powderblue", .rgb = 0xB0E0E6},
        {.name = "purple", .rgb = 0x800080},
        {.name = "rebeccapurple", .rgb = 0x663399},
        {.name = "red", .rgb = 0xFF0000},
        {.name = "rosybrown", .rgb = 0xBC8F8F},
        {.name = "royalblue", .rgb = 0x4169E1},
        {.name = "saddlebrown", .rgb = 0x8B4513},
        {.name = "salmon", .rgb = 0xFA8072},
        {.name = "sandybrown", .rgb = 0xF4A460},
        {.name = "seagreen", .rgb = 0x2E8B57},
        {.name = "seashell", .rgb = 0xFFF5EE},
        {.name = "sienna", .rgb = 0xA0522D},
        {.name = "silver", .rgb = 0xC0C0C0},
        {.name = "skyblue", .rgb = 0x87CEEB},
        {.name = "slateblue", .rgb = 0x6A5ACD},
        {.name = "slategray", .rgb = 0x708090},
        {.name = "slategrey", .rgb = 0x708090},
        {.name = "snow", .rgb = 0xFFFAFA},
        {.name = "springgreen", .rgb = 0x00FF7F},
        {.name = "steelblue", .rgb = 0x4682B4},
        {.name = "tan", .rgb = 0xD2B48C},
        {.name = "teal", .rgb = 0x008080},
        {.name = "thistle", .rgb = 0xD8BFD8},
        {.name = "tomato", .rgb = 0xFF6347},
        {.name = "turquoise", .rgb = 0x40E0D0},
        {.name = "violet", .rgb = 0xEE82EE},
        {.name = "wheat", .rgb = 0xF5DEB3},
        {.name = "white", .rgb = 0xFFFFFF},
        {.name = "whitesmoke", .rgb = 0xF5F5F5},
        {.name = "yellow", .rgb = 0xFFFF00},
        {.name = "yellowgreen", .rgb = 0x9ACD32},
    },
};

// A color as a name, transparent, currentcolor, or in hex: #rgb, #rgba,
// #rrggbb or #rrggbbaa.
std::expected<ColorValue, ValueResult> parse_color(const Token& token) noexcept {
    constexpr std::uint8_t opaque = 0xFF;
    if (token.type == TokenType::ident) {
        if (equals_ignoring_ascii_case(token.value, "transparent")) {
            return ColorValue{
                .color = {.red = 0, .green = 0, .blue = 0, .alpha = 0},
                .is_current = false,
            };
        }
        if (equals_ignoring_ascii_case(token.value, "currentcolor")) {
            return ColorValue{.color = {}, .is_current = true};
        }
        constexpr unsigned red_shift = 16;
        constexpr unsigned green_shift = 8;
        constexpr std::uint32_t byte_mask = 0xFF;
        for (const NamedColor& named : named_colors) {
            if (equals_ignoring_ascii_case(token.value, named.name)) {
                return ColorValue{
                    .color =
                        {
                            .red = static_cast<std::uint8_t>((named.rgb >> red_shift) & byte_mask),
                            .green =
                                static_cast<std::uint8_t>((named.rgb >> green_shift) & byte_mask),
                            .blue = static_cast<std::uint8_t>(named.rgb & byte_mask),
                            .alpha = opaque,
                        },
                    .is_current = false,
                };
            }
        }
        return std::unexpected(ValueResult::invalid);
    }
    const std::string_view text = token.value;
    if (token.type != TokenType::hash || !std::ranges::all_of(text, is_hex_digit)) {
        return std::unexpected(ValueResult::invalid);
    }
    // In the short forms, each digit stands for two equal digits: #f80 is
    // #ff8800. Without an alpha digit, the color is opaque.
    constexpr std::size_t short_rgb = 3;
    constexpr std::size_t short_rgba = 4;
    constexpr std::size_t long_rgb = 6;
    constexpr std::size_t long_rgba = 8;
    const bool short_form = text.size() == short_rgb || text.size() == short_rgba;
    if (!short_form && text.size() != long_rgb && text.size() != long_rgba) {
        return std::unexpected(ValueResult::invalid);
    }
    constexpr std::uint32_t short_form_factor = 0x11;
    constexpr std::uint32_t digit_base = 16;
    const std::size_t digits = short_form ? 1 : 2;
    const auto channel = [&](std::size_t number) noexcept {
        const std::string_view part = text.substr(std::min(number * digits, text.size()), digits);
        if (part.empty()) {
            return opaque;
        }
        return static_cast<std::uint8_t>(short_form ? hex_digit_value(part[0]) * short_form_factor
                                                    : (hex_digit_value(part[0]) * digit_base) +
                                                          hex_digit_value(part[1]));
    };
    return ColorValue{
        .color = {.red = channel(0), .green = channel(1), .blue = channel(2), .alpha = channel(3)},
        .is_current = false,
    };
}

// The background color has no currentcolor yet: the library has no color
// property.
std::expected<Color, ValueResult> parse_background_color(const Token& token) noexcept {
    const std::expected<ColorValue, ValueResult> color = parse_color(token);
    if (!color || color->is_current) {
        return std::unexpected(ValueResult::invalid);
    }
    return color->color;
}

// The target of a -rk-nav-* property: auto (an empty id) or an id selector.
std::expected<std::string_view, ValueResult> parse_nav_target(const Token& token) noexcept {
    if (is_ident(token, "auto")) {
        return std::string_view();
    }
    if (token.type == TokenType::hash && token.hash_is_id) {
        return token.value;
    }
    return std::unexpected(ValueResult::invalid);
}

template <class T, std::size_t Count>
std::expected<T, ValueResult>
parse_keyword(const Token& token,
              const std::array<std::pair<std::string_view, T>, Count>& words) noexcept {
    for (const auto& [name, value] : words) {
        if (is_ident(token, name)) {
            return value;
        }
    }
    return std::unexpected(ValueResult::invalid);
}

constexpr std::array<std::pair<std::string_view, BorderStyle>, 10> border_style_words = {
    {
        {"none", BorderStyle::none},
        {"hidden", BorderStyle::hidden},
        {"dotted", BorderStyle::dotted},
        {"dashed", BorderStyle::dashed},
        {"solid", BorderStyle::solid},
        {"double", BorderStyle::double_line},
        {"groove", BorderStyle::groove},
        {"ridge", BorderStyle::ridge},
        {"inset", BorderStyle::inset},
        {"outset", BorderStyle::outset},
    },
};

constexpr std::array<std::pair<std::string_view, FlexDirection>, 4> flex_direction_words = {
    {
        {"row", FlexDirection::row},
        {"row-reverse", FlexDirection::row_reverse},
        {"column", FlexDirection::column},
        {"column-reverse", FlexDirection::column_reverse},
    },
};

constexpr std::array<std::pair<std::string_view, FlexWrap>, 3> flex_wrap_words = {
    {
        {"nowrap", FlexWrap::nowrap},
        {"wrap", FlexWrap::wrap},
        {"wrap-reverse", FlexWrap::wrap_reverse},
    },
};

constexpr std::array<std::pair<std::string_view, BoxSizing>, 2> box_sizing_words = {
    {
        {"content-box", BoxSizing::content_box},
        {"border-box", BoxSizing::border_box},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 12> justify_content_words = {
    {
        {"normal", Alignment::normal},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"left", Alignment::left},
        {"right", Alignment::right},
        {"space-between", Alignment::space_between},
        {"space-around", Alignment::space_around},
        {"space-evenly", Alignment::space_evenly},
        {"stretch", Alignment::stretch},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 10> align_items_words = {
    {
        {"normal", Alignment::normal},
        {"stretch", Alignment::stretch},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"self-start", Alignment::self_start},
        {"self-end", Alignment::self_end},
        {"baseline", Alignment::baseline},
    },
};

constexpr std::array<std::pair<std::string_view, Alignment>, 11> align_content_words = {
    {
        {"normal", Alignment::normal},
        {"stretch", Alignment::stretch},
        {"flex-start", Alignment::flex_start},
        {"flex-end", Alignment::flex_end},
        {"center", Alignment::center},
        {"start", Alignment::start},
        {"end", Alignment::end},
        {"space-between", Alignment::space_between},
        {"space-around", Alignment::space_around},
        {"space-evenly", Alignment::space_evenly},
        {"baseline", Alignment::baseline},
    },
};

// The display values of CSS Display 3 that the library does not support
// yet. They give display: block with a warning.
constexpr std::array<std::string_view, 21> block_display_words = {
    "inline",
    "inline-block",
    "inline-flex",
    "grid",
    "inline-grid",
    "flow-root",
    "list-item",
    "contents",
    "table",
    "inline-table",
    "table-row",
    "table-cell",
    "table-column",
    "table-row-group",
    "table-column-group",
    "table-header-group",
    "table-footer-group",
    "table-caption",
    "ruby",
    "run-in",
    "flow",
};

std::expected<Display, ValueResult> parse_display(const Token& token) noexcept {
    if (is_ident(token, "block")) {
        return Display::block;
    }
    if (is_ident(token, "flex")) {
        return Display::flex;
    }
    if (is_ident(token, "none")) {
        return Display::none;
    }
    if (std::ranges::any_of(block_display_words, [&](std::string_view word) noexcept {
            return is_ident(token, word);
        })) {
        return std::unexpected(ValueResult::display_as_block);
    }
    return std::unexpected(ValueResult::invalid);
}

// An alignment of one or two words: the baseline keywords can have "first"
// or "last" before them.
std::expected<Alignment, ValueResult>
parse_alignment(const Components& parts,
                std::span<const std::pair<std::string_view, Alignment>> words,
                bool allow_auto) noexcept {
    if (parts.size() == 2) {
        const Token* first = parts.single(0);
        const Token* second = parts.single(1);
        if (first == nullptr || second == nullptr || !is_ident(*second, "baseline") ||
            words.back().second != Alignment::baseline) {
            return std::unexpected(ValueResult::invalid);
        }
        if (is_ident(*first, "first")) {
            return Alignment::baseline;
        }
        if (is_ident(*first, "last")) {
            return Alignment::last_baseline;
        }
        return std::unexpected(ValueResult::invalid);
    }
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    if (allow_auto && is_ident(*token, "auto")) {
        return Alignment::auto_value;
    }
    for (const auto& [name, value] : words) {
        if (is_ident(*token, name)) {
            return value;
        }
    }
    return std::unexpected(ValueResult::invalid);
}

template <class S> auto* length_slot(Property property, S& style) noexcept {
    using Pointer = decltype(&style.width);
    switch (property) {
    case Property::width:
        return &style.width;
    case Property::height:
        return &style.height;
    case Property::min_width:
        return &style.min_width;
    case Property::min_height:
        return &style.min_height;
    case Property::max_width:
        return &style.max_width;
    case Property::max_height:
        return &style.max_height;
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
        return &std::span(style.margin)[offset_from(property, Property::margin_top)];
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
        return &std::span(style.padding)[offset_from(property, Property::padding_top)];
    case Property::flex_basis:
        return &style.flex_basis;
    case Property::row_gap:
        return &style.row_gap;
    case Property::column_gap:
        return &style.column_gap;
    default:
        return Pointer{nullptr};
    }
}

// Sets the four sides of `target` from 1 to 4 values, in the order of CSS:
// top, right, bottom, left; a missing side copies the opposite side.
template <class T, class Parse>
std::expected<void, ValueResult> apply_sides(const Components& parts, Parse parse,
                                             std::array<T, side_count>& target) noexcept {
    if (parts.size() < 1 || parts.size() > side_count) {
        return std::unexpected(ValueResult::invalid);
    }
    std::array<T, side_count> values{};
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const auto value = parse(*token);
        if (!value) {
            return std::unexpected(value.error());
        }
        values.at(index) = *value;
    }
    // From one value: all sides. From two: top and bottom, then right and
    // left. From three: the left side copies the right side.
    if (parts.size() < 2) {
        values[side_right] = values[side_top];
    }
    if (parts.size() < 3) {
        values[side_bottom] = values[side_top];
    }
    if (parts.size() < side_count) {
        values[side_left] = values[side_right];
    }
    target = values;
    return {};
}

// The parts of a border shorthand: a width, a style and a color, each one at
// most once, in any order. A missing part gets its initial value.
struct BorderParts {
    float width = 3.0F;
    BorderStyle style = BorderStyle::none;
    ColorValue color{.color = {}, .is_current = true};
};

std::expected<BorderParts, ValueResult> parse_border(const Components& parts,
                                                     const ValueContext& context) noexcept {
    constexpr std::size_t max_parts = 3;
    if (parts.size() < 1 || parts.size() > max_parts) {
        return std::unexpected(ValueResult::invalid);
    }
    BorderParts result;
    bool has_width = false;
    bool has_style = false;
    bool has_color = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const std::expected<float, ValueResult> width = parse_line_width(*token, context);
        if (width) {
            if (has_width) {
                return std::unexpected(ValueResult::invalid);
            }
            result.width = *width;
            has_width = true;
            continue;
        }
        if (width.error() == ValueResult::too_large) {
            return std::unexpected(ValueResult::too_large);
        }
        if (const auto line = parse_keyword(*token, border_style_words); line) {
            if (has_style) {
                return std::unexpected(ValueResult::invalid);
            }
            result.style = *line;
            has_style = true;
            continue;
        }
        const std::expected<ColorValue, ValueResult> color = parse_color(*token);
        if (!color || has_color) {
            return std::unexpected(ValueResult::invalid);
        }
        result.color = *color;
        has_color = true;
    }
    return result;
}

void set_border_side(Style& style, std::size_t side, const BorderParts& parts) noexcept {
    std::span(style.border_widths)[side] = parts.width;
    std::span(style.border_style)[side] = parts.style;
    std::span(style.border_color)[side] = parts.color;
}

// Sets the flex longhands for "flex: none" and "flex: auto", and gives true
// for them.
bool apply_flex_keyword(const Components& parts, Style& style) noexcept {
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr || (!is_ident(*token, "none") && !is_ident(*token, "auto"))) {
        return false;
    }
    const float factor = is_ident(*token, "auto") ? 1.0F : 0.0F;
    style.flex_grow = factor;
    style.flex_shrink = factor;
    style.flex_basis = keyword_length(LengthType::auto_value);
    return true;
}

// flex: none | auto | [<grow> <shrink>? || <basis>] (CSS Flexbox 1, section
// 7.1).
std::expected<void, ValueResult> apply_flex(const Components& parts, const ValueContext& context,
                                            Style& style) noexcept {
    constexpr std::size_t max_parts = 3;
    if (parts.size() < 1 || parts.size() > max_parts) {
        return std::unexpected(ValueResult::invalid);
    }
    if (apply_flex_keyword(parts, style)) {
        return {};
    }
    // Without a basis, the basis is 0%.
    float grow = 1.0F;
    float shrink = 1.0F;
    Length basis{.value = 0.0F, .type = LengthType::percent};
    std::size_t factors = 0;
    bool has_basis = false;
    // The factors must be next to each other.
    std::size_t last_factor = 0;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        // A zero with no unit is a factor, unless two factors come before
        // it.
        const bool can_be_factor = token->type == TokenType::number &&
                                   (factors == 0 || (factors == 1 && last_factor + 1 == index));
        if (can_be_factor) {
            const std::expected<float, ValueResult> factor = parse_factor(*token);
            if (!factor) {
                return std::unexpected(factor.error());
            }
            (factors == 0 ? grow : shrink) = *factor;
            ++factors;
            last_factor = index;
            continue;
        }
        if (has_basis) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult parsed = parse_flex_basis(*token, context);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        basis = *parsed;
        has_basis = true;
    }
    style.flex_grow = grow;
    style.flex_shrink = shrink;
    style.flex_basis = basis;
    return {};
}

std::expected<void, ValueResult> apply_flex_flow(const Components& parts, Style& style) noexcept {
    if (parts.size() < 1 || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    FlexDirection direction = FlexDirection::row;
    FlexWrap wrap = FlexWrap::nowrap;
    bool has_direction = false;
    bool has_wrap = false;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        if (const auto parsed = parse_keyword(*token, flex_direction_words);
            parsed && !has_direction) {
            direction = *parsed;
            has_direction = true;
        } else if (const auto wrapped = parse_keyword(*token, flex_wrap_words);
                   wrapped && !has_wrap) {
            wrap = *wrapped;
            has_wrap = true;
        } else {
            return std::unexpected(ValueResult::invalid);
        }
    }
    style.flex_direction = direction;
    style.flex_wrap = wrap;
    return {};
}

std::expected<void, ValueResult> apply_gap(const Components& parts, const ValueContext& context,
                                           Style& style) noexcept {
    if (parts.size() < 1 || parts.size() > 2) {
        return std::unexpected(ValueResult::invalid);
    }
    std::array<Length, 2> values{};
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const Token* token = parts.single(index);
        if (token == nullptr) {
            return std::unexpected(ValueResult::invalid);
        }
        const LengthResult parsed = parse_gap(*token, context);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        values.at(index) = *parsed;
    }
    style.row_gap = values[0];
    style.column_gap = parts.size() == 2 ? values[1] : values[0];
    return {};
}

std::expected<void, ValueResult> apply_shorthand(Property property, const Components& parts,
                                                 const ValueContext& context,
                                                 Style& style) noexcept {
    const auto margin = [&](const Token& token) noexcept { return parse_margin(token, context); };
    const auto padding = [&](const Token& token) noexcept { return parse_padding(token, context); };
    const auto width = [&](const Token& token) noexcept {
        return parse_line_width(token, context);
    };
    const auto line = [](const Token& token) noexcept {
        return parse_keyword(token, border_style_words);
    };
    switch (property) {
    case Property::margin:
        return apply_sides(parts, margin, style.margin);
    case Property::padding:
        return apply_sides(parts, padding, style.padding);
    case Property::border_width:
        return apply_sides(parts, width, style.border_widths);
    case Property::border_style:
        return apply_sides(parts, line, style.border_style);
    case Property::border_color:
        return apply_sides(parts, parse_color, style.border_color);
    case Property::border:
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left: {
        const std::expected<BorderParts, ValueResult> border = parse_border(parts, context);
        if (!border) {
            return std::unexpected(border.error());
        }
        for (std::size_t side = 0; side < side_count; ++side) {
            if (property == Property::border ||
                offset_from(property, Property::border_top) == side) {
                set_border_side(style, side, *border);
            }
        }
        return {};
    }
    case Property::flex:
        return apply_flex(parts, context, style);
    case Property::flex_flow:
        return apply_flex_flow(parts, style);
    case Property::gap:
        return apply_gap(parts, context, style);
    default:
        return std::unexpected(ValueResult::invalid);
    }
}

template <class T>
std::expected<void, ValueResult> use_value(const std::expected<T, ValueResult>& parsed,
                                           T& target) noexcept {
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    target = *parsed;
    return {};
}

std::expected<void, ValueResult> apply_longhand(Property property, const Components& parts,
                                                const ValueContext& context,
                                                Style& style) noexcept {
    switch (property) {
    case Property::justify_content:
        return use_value(parse_alignment(parts, justify_content_words, false),
                         style.justify_content);
    case Property::align_items:
        return use_value(parse_alignment(parts, align_items_words, false), style.align_items);
    case Property::align_self:
        return use_value(parse_alignment(parts, align_items_words, true), style.align_self);
    case Property::align_content:
        return use_value(parse_alignment(parts, align_content_words, false), style.align_content);
    default:
        break;
    }
    // Each other longhand has a value of one token.
    const Token* token = parts.size() == 1 ? parts.single(0) : nullptr;
    if (token == nullptr) {
        return std::unexpected(ValueResult::invalid);
    }
    const auto side_of = [property](Property first) noexcept {
        return offset_from(property, first);
    };
    switch (property) {
    case Property::font_size:
        return use_value(parse_font_size(*token, context), style.font_size);
    case Property::display: {
        const std::expected<Display, ValueResult> display = parse_display(*token);
        style.display = display.value_or(Display::block);
        if (!display && display.error() == ValueResult::invalid) {
            return std::unexpected(ValueResult::invalid);
        }
        return display ? std::expected<void, ValueResult>()
                       : std::unexpected(ValueResult::display_as_block);
    }
    case Property::box_sizing:
        return use_value(parse_keyword(*token, box_sizing_words), style.box_sizing);
    case Property::width:
    case Property::height:
    case Property::min_width:
    case Property::min_height:
        return use_value(parse_size(*token, context), *length_slot(property, style));
    case Property::max_width:
    case Property::max_height:
        return use_value(parse_max_size(*token, context), *length_slot(property, style));
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
        return use_value(parse_margin(*token, context), *length_slot(property, style));
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
        return use_value(parse_padding(*token, context), *length_slot(property, style));
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
        return use_value(parse_line_width(*token, context),
                         std::span(style.border_widths)[side_of(Property::border_top_width)]);
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style:
        return use_value(parse_keyword(*token, border_style_words),
                         std::span(style.border_style)[side_of(Property::border_top_style)]);
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color:
        return use_value(parse_color(*token),
                         std::span(style.border_color)[side_of(Property::border_top_color)]);
    case Property::flex_direction:
        return use_value(parse_keyword(*token, flex_direction_words), style.flex_direction);
    case Property::flex_wrap:
        return use_value(parse_keyword(*token, flex_wrap_words), style.flex_wrap);
    case Property::flex_grow:
        return use_value(parse_factor(*token), style.flex_grow);
    case Property::flex_shrink:
        return use_value(parse_factor(*token), style.flex_shrink);
    case Property::flex_basis:
        return use_value(parse_flex_basis(*token, context), style.flex_basis);
    case Property::row_gap:
        return use_value(parse_gap(*token, context), style.row_gap);
    case Property::column_gap:
        return use_value(parse_gap(*token, context), style.column_gap);
    case Property::background_color:
        return use_value(parse_background_color(*token), style.background_color);
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return use_value(parse_nav_target(*token), nav_target(style, property));
    default:
        return std::unexpected(ValueResult::invalid);
    }
}

} // namespace

std::span<const Property> longhands_of(const Property& property) noexcept {
    switch (property) {
    case Property::margin:
        return margin_longhands;
    case Property::padding:
        return padding_longhands;
    case Property::border:
        return border_longhands;
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left:
        return border_side_longhands.at(offset_from(property, Property::border_top));
    case Property::border_width:
        return border_width_longhands;
    case Property::border_style:
        return border_style_longhands;
    case Property::border_color:
        return border_color_longhands;
    case Property::flex:
        return flex_longhands;
    case Property::flex_flow:
        return flex_flow_longhands;
    case Property::gap:
        return gap_longhands;
    default:
        return std::span(all_longhands).subspan(static_cast<std::size_t>(property), 1);
    }
}

std::expected<Property, ValueResult> find_property(std::string_view name) noexcept {
    for (const PropertyInfo& info : properties) {
        if (equals_ignoring_ascii_case(name, info.name)) {
            return info.property;
        }
    }
    return std::unexpected(ValueResult::unknown_property);
}

std::string_view expected_value(Property property) noexcept {
    switch (property) {
    case Property::font_size:
        return "a length or percentage of 0 or more, or a size keyword such as medium";
    case Property::display:
        return "block, flex or none";
    case Property::box_sizing:
        return "content-box or border-box";
    case Property::width:
    case Property::height:
    case Property::min_width:
    case Property::min_height:
        return "auto, or a length or percentage of 0 or more";
    case Property::max_width:
    case Property::max_height:
        return "none, or a length or percentage of 0 or more";
    case Property::margin_top:
    case Property::margin_right:
    case Property::margin_bottom:
    case Property::margin_left:
        return "a length, a percentage or auto";
    case Property::padding_top:
    case Property::padding_right:
    case Property::padding_bottom:
    case Property::padding_left:
        return "a length or percentage of 0 or more";
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width:
        return "thin, medium, thick, or a length of 0 or more";
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style:
        return "a border style such as none or solid";
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color:
        return "a color name, #rgb, #rgba, #rrggbb, #rrggbbaa, transparent or currentcolor";
    case Property::flex_direction:
        return "row, row-reverse, column or column-reverse";
    case Property::flex_wrap:
        return "nowrap, wrap or wrap-reverse";
    case Property::flex_grow:
    case Property::flex_shrink:
        return "a number of 0 or more";
    case Property::flex_basis:
        return "auto, content, or a length or percentage of 0 or more";
    case Property::row_gap:
    case Property::column_gap:
        return "normal, or a length or percentage of 0 or more";
    case Property::justify_content:
        return "a value such as flex-start, center or space-between";
    case Property::align_items:
    case Property::align_self:
        return "a value such as stretch, flex-start or center";
    case Property::align_content:
        return "a value such as stretch, flex-start or space-between";
    case Property::background_color:
        return "a color name, #rgb, #rgba, #rrggbb, #rrggbbaa or transparent";
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return "auto or an id such as #start";
    case Property::margin:
        return "1 to 4 lengths, percentages or auto";
    case Property::padding:
        return "1 to 4 lengths or percentages of 0 or more";
    case Property::border:
    case Property::border_top:
    case Property::border_right:
    case Property::border_bottom:
    case Property::border_left:
        return "a width, a style and a color, each one at most once";
    case Property::border_width:
        return "1 to 4 border widths";
    case Property::border_style:
        return "1 to 4 border styles";
    case Property::border_color:
        return "1 to 4 colors";
    case Property::flex:
        return "none, auto, or a grow factor, a shrink factor and a basis";
    case Property::flex_flow:
        return "a flex direction and a flex wrap, each one at most once";
    case Property::gap:
        return "normal, or 1 or 2 lengths or percentages of 0 or more";
    }
    return {};
}

std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             const ValueContext& context, Style& style) noexcept {
    Components parts;
    if (!parts.split(value) || parts.size() == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    if (!is_shorthand(property)) {
        return apply_longhand(property, parts, context, style);
    }
    // A shorthand sets all of its longhands or none of them.
    Style result = style;
    if (const std::expected<void, ValueResult> applied =
            apply_shorthand(property, parts, context, result);
        !applied) {
        return applied;
    }
    style = result;
    return {};
}

const Length* length_value(Property property, const Style& style) noexcept {
    return length_slot(property, style);
}

void copy_value(Property property, const Style& from, Style& target) noexcept {
    if (Length* length = length_slot(property, target); length != nullptr) {
        *length = *length_slot(property, from);
        return;
    }
    const auto side_of = [property](Property first) noexcept {
        return offset_from(property, first);
    };
    switch (property) {
    case Property::font_size:
        target.font_size = from.font_size;
        return;
    case Property::display:
        target.display = from.display;
        return;
    case Property::box_sizing:
        target.box_sizing = from.box_sizing;
        return;
    case Property::border_top_width:
    case Property::border_right_width:
    case Property::border_bottom_width:
    case Property::border_left_width: {
        const std::size_t side = side_of(Property::border_top_width);
        std::span(target.border_widths)[side] = std::span(from.border_widths)[side];
        return;
    }
    case Property::border_top_style:
    case Property::border_right_style:
    case Property::border_bottom_style:
    case Property::border_left_style: {
        const std::size_t side = side_of(Property::border_top_style);
        std::span(target.border_style)[side] = std::span(from.border_style)[side];
        return;
    }
    case Property::border_top_color:
    case Property::border_right_color:
    case Property::border_bottom_color:
    case Property::border_left_color: {
        const std::size_t side = side_of(Property::border_top_color);
        std::span(target.border_color)[side] = std::span(from.border_color)[side];
        return;
    }
    case Property::flex_direction:
        target.flex_direction = from.flex_direction;
        return;
    case Property::flex_wrap:
        target.flex_wrap = from.flex_wrap;
        return;
    case Property::flex_grow:
        target.flex_grow = from.flex_grow;
        return;
    case Property::flex_shrink:
        target.flex_shrink = from.flex_shrink;
        return;
    case Property::justify_content:
        target.justify_content = from.justify_content;
        return;
    case Property::align_items:
        target.align_items = from.align_items;
        return;
    case Property::align_self:
        target.align_self = from.align_self;
        return;
    case Property::align_content:
        target.align_content = from.align_content;
        return;
    case Property::background_color:
        target.background_color = from.background_color;
        return;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        nav_target(target, property) = nav_target(from, property);
        return;
    default:
        return;
    }
}

std::string_view keyword_name(Display value) noexcept {
    switch (value) {
    case Display::block:
        return "block";
    case Display::flex:
        return "flex";
    case Display::none:
        return "none";
    }
    return {};
}

std::string_view keyword_name(BoxSizing value) noexcept {
    return value == BoxSizing::border_box ? "border-box" : "content-box";
}

std::string_view keyword_name(BorderStyle value) noexcept {
    for (const auto& [name, style] : border_style_words) {
        if (style == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(FlexDirection value) noexcept {
    for (const auto& [name, direction] : flex_direction_words) {
        if (direction == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(FlexWrap value) noexcept {
    for (const auto& [name, wrap] : flex_wrap_words) {
        if (wrap == value) {
            return name;
        }
    }
    return {};
}

std::string_view keyword_name(Alignment value) noexcept {
    switch (value) {
    case Alignment::auto_value:
        return "auto";
    case Alignment::last_baseline:
        return "last baseline";
    case Alignment::self_start:
        return "self-start";
    case Alignment::self_end:
        return "self-end";
    default:
        break;
    }
    for (const auto& [name, alignment] : justify_content_words) {
        if (alignment == value) {
            return name;
        }
    }
    return "baseline";
}

} // namespace rakit::ui
