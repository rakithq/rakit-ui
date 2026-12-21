#include "core/color.hpp"

#include "core/color_mixes.hpp"
#include "core/color_space.hpp"
#include "core/css_tokenizer.hpp"
#include "core/error.hpp"
#include "core/source_cursor.hpp"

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
namespace {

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

// The largest value of an 8-bit channel.
constexpr double max_channel = 255.0;

// The alpha channel of an opaque color.
constexpr std::uint8_t opaque = 0xFF;

// The kinds of the arguments of a color function.
enum class ArgumentKind : std::uint8_t {
    number,
    percentage,
    // A hue with a unit, in degrees.
    angle,
    // The keyword none: a missing value, which is 0 in the result.
    none,
};

struct Argument {
    ArgumentKind kind;
    double value;
};

// The arguments of a color function: three values, and an alpha value or
// not.
struct Arguments {
    std::array<Argument, 3> values;
    Argument alpha;
    bool has_alpha;
    // True for the legacy form with commas: rgb(255, 0, 0).
    bool legacy;
};

// One argument token: a number, a percentage, an angle or none.
std::expected<Argument, ColorError> read_argument(const Token& token) noexcept {
    constexpr double degrees_per_grad = 0.9;
    constexpr double degrees_per_radian = 57.29577951308232;
    constexpr double degrees_per_turn = 360.0;
    switch (token.type) {
    case TokenType::number:
        return Argument{.kind = ArgumentKind::number, .value = token.number};
    case TokenType::percentage:
        return Argument{.kind = ArgumentKind::percentage, .value = token.number};
    case TokenType::ident:
        if (equals_ignoring_ascii_case(token.value, "none")) {
            return Argument{.kind = ArgumentKind::none, .value = 0.0};
        }
        break;
    case TokenType::dimension: {
        constexpr std::array<std::pair<std::string_view, double>, 4> units = {
            {
                {"deg", 1.0},
                {"grad", degrees_per_grad},
                {"rad", degrees_per_radian},
                {"turn", degrees_per_turn},
            },
        };
        for (const auto& [unit, factor] : units) {
            if (equals_ignoring_ascii_case(token.value, unit)) {
                return Argument{.kind = ArgumentKind::angle, .value = token.number * factor};
            }
        }
        break;
    }
    default:
        break;
    }
    return std::unexpected(ColorError::invalid);
}

// Reads the arguments of a color function one token at a time. The legacy
// form has commas between three or four values. The modern form has three
// values, and then '/' and the alpha value or not.
class ArgumentReader {
  public:
    explicit ArgumentReader(bool legacy) noexcept { arguments_.legacy = legacy; }

    // Gives false when the token cannot come at this place.
    bool add(const Token& token) noexcept {
        if (token.type == TokenType::whitespace) {
            return true;
        }
        const bool separator = arguments_.legacy
                                   ? token.type == TokenType::comma
                                   : token.type == TokenType::delim && token.value == "/";
        return separator ? add_separator() : add_value(token);
    }

    [[nodiscard]] std::expected<Arguments, ColorError> finish() const noexcept {
        if (expect_value_ || count_ < arguments_.values.size()) {
            return std::unexpected(ColorError::invalid);
        }
        return arguments_;
    }

  private:
    bool add_separator() noexcept {
        // In the modern form, '/' comes only after the third value.
        if (expect_value_ || (!arguments_.legacy && count_ != arguments_.values.size())) {
            return false;
        }
        expect_value_ = true;
        return true;
    }

    bool add_value(const Token& token) noexcept {
        // Each value of the legacy form, and the alpha value of both forms,
        // comes after a separator.
        const bool after_separator = arguments_.legacy || count_ == arguments_.values.size();
        if ((after_separator && !expect_value_) || count_ > arguments_.values.size()) {
            return false;
        }
        const std::expected<Argument, ColorError> argument = read_argument(token);
        if (!argument) {
            return false;
        }
        if (count_ < arguments_.values.size()) {
            arguments_.values.at(count_) = *argument;
        } else {
            arguments_.alpha = *argument;
            arguments_.has_alpha = true;
        }
        ++count_;
        expect_value_ = false;
        return true;
    }

    Arguments arguments_{};
    std::size_t count_ = 0;
    bool expect_value_ = true;
};

// Reads the arguments of a function: `inside` is the tokens between its
// parentheses. A comma selects the legacy form.
std::expected<Arguments, ColorError> read_arguments(std::span<const Token> inside) noexcept {
    ArgumentReader reader(std::ranges::any_of(
        inside, [](const Token& token) noexcept { return token.type == TokenType::comma; }));
    for (const Token& token : inside) {
        if (!reader.add(token)) {
            return std::unexpected(ColorError::invalid);
        }
    }
    return reader.finish();
}

// A number of a color as a double. As in Chrome, the largest float limits
// its size, so that the color math never gives infinity.
double finite(double value) noexcept {
    constexpr auto limit = static_cast<double>(std::numeric_limits<float>::max());
    return std::clamp(value, -limit, limit);
}

// The 8-bit value of a channel from 0 to 1, rounded to the nearest whole
// number. NaN gives 0. The color math has an error far below `rounding`,
// which must not move a value such as 127.5 down.
std::uint8_t to_byte(double value) noexcept {
    constexpr double half = 0.5;
    constexpr double rounding = 1e-9;
    if (!(value > 0.0)) {
        return 0;
    }
    return static_cast<std::uint8_t>((std::min(value, 1.0) * max_channel) + half + rounding);
}

SpaceColor from_bytes(std::uint8_t red, std::uint8_t green, std::uint8_t blue,
                      std::uint8_t alpha) noexcept {
    return SpaceColor{
        .space = ColorSpace::srgb,
        .values = {red / max_channel, green / max_channel, blue / max_channel},
        .alpha = alpha / max_channel,
        .missing = {},
    };
}

// True when the kind of `argument` is one of `kinds`. The legacy form has no
// none.
template <std::size_t Count>
bool is_one_of(const Argument& argument, const std::array<ArgumentKind, Count>& kinds,
               bool legacy) noexcept {
    if (legacy && argument.kind == ArgumentKind::none) {
        return false;
    }
    return std::ranges::find(kinds, argument.kind) != kinds.end();
}

// The kinds of a component that is not a hue, and of an alpha value.
constexpr std::array<ArgumentKind, 3> number_kinds = {
    ArgumentKind::number,
    ArgumentKind::percentage,
    ArgumentKind::none,
};

constexpr std::array<ArgumentKind, 3> hue_kinds = {
    ArgumentKind::number,
    ArgumentKind::angle,
    ArgumentKind::none,
};

// The value of a component that takes a number or a percentage. 100% is the
// number `full`.
double component_value(const Argument& argument, double full) noexcept {
    constexpr double hundred = 100.0;
    return finite(argument.kind == ArgumentKind::percentage ? argument.value * full / hundred
                                                            : argument.value);
}

// Starts a color from its function: the space, the alpha value from 0 to 1,
// and the components that are none. A color with no alpha value is opaque.
std::expected<SpaceColor, ColorError> start_color(ColorSpace space,
                                                  const Arguments& arguments) noexcept {
    SpaceColor color{.space = space, .values = {}, .alpha = 1.0, .missing = {}};
    for (std::size_t index = 0; index < arguments.values.size(); ++index) {
        color.missing.at(index) = arguments.values.at(index).kind == ArgumentKind::none;
    }
    if (arguments.has_alpha) {
        if (!is_one_of(arguments.alpha, number_kinds, arguments.legacy)) {
            return std::unexpected(ColorError::invalid);
        }
        color.alpha = std::clamp(component_value(arguments.alpha, 1.0), 0.0, 1.0);
        color.missing[alpha_component] = arguments.alpha.kind == ArgumentKind::none;
    }
    return color;
}

std::expected<SpaceColor, ColorError> parse_rgb(const Arguments& arguments) noexcept {
    for (const Argument& value : arguments.values) {
        // The legacy form has only numbers or only percentages.
        if (!is_one_of(value, number_kinds, arguments.legacy) ||
            (arguments.legacy && value.kind != arguments.values[0].kind)) {
            return std::unexpected(ColorError::invalid);
        }
    }
    std::expected<SpaceColor, ColorError> color = start_color(ColorSpace::srgb, arguments);
    if (color) {
        for (std::size_t index = 0; index < arguments.values.size(); ++index) {
            const double value = component_value(arguments.values.at(index), max_channel);
            color->values.at(index) = std::clamp(value, 0.0, max_channel) / max_channel;
        }
    }
    return color;
}

// True when the arguments are a hue and two percentages, as in hsl() and
// hwb(). The modern form also takes numbers, which are the same as
// percentages.
bool is_hue_and_percentages(const Arguments& arguments) noexcept {
    constexpr std::array<ArgumentKind, 1> legacy_kinds = {ArgumentKind::percentage};
    const auto is_percentage = [&](const Argument& argument) noexcept {
        return arguments.legacy ? is_one_of(argument, legacy_kinds, true)
                                : is_one_of(argument, number_kinds, false);
    };
    return is_one_of(arguments.values[0], hue_kinds, arguments.legacy) &&
           is_percentage(arguments.values[1]) && is_percentage(arguments.values[2]);
}

// hsl() and hwb(). hwb() has only the modern form.
std::expected<SpaceColor, ColorError> parse_hue_function(const Arguments& arguments,
                                                         ColorSpace space) noexcept {
    constexpr double hundred = 100.0;
    if (!is_hue_and_percentages(arguments) || (space == ColorSpace::hwb && arguments.legacy)) {
        return std::unexpected(ColorError::invalid);
    }
    std::expected<SpaceColor, ColorError> color = start_color(space, arguments);
    if (color) {
        const double second = component_value(arguments.values[1], hundred) / hundred;
        const double third = component_value(arguments.values[2], hundred) / hundred;
        // As in Chrome, the lightness has no limits, and white and black have
        // only the lower limit 0.
        color->values = {
            wrapped_hue(arguments.values[0].value),
            space == ColorSpace::hsl ? std::clamp(second, 0.0, 1.0) : std::max(second, 0.0),
            space == ColorSpace::hsl ? third : std::max(third, 0.0),
        };
    }
    return color;
}

// The numbers that are 100% in lab(), lch(), oklab() or oklch(): of the
// lightness, and of a and b or the chroma.
struct LabRange {
    double lightness;
    double color;
};

// lab(), lch(), oklab() and oklch(). They have only the modern form.
std::expected<SpaceColor, ColorError> parse_lab(const Arguments& arguments,
                                                ColorSpace space) noexcept {
    constexpr LabRange lab_range = {.lightness = 100.0, .color = 125.0};
    constexpr LabRange lch_range = {.lightness = 100.0, .color = 150.0};
    constexpr LabRange oklab_range = {.lightness = 1.0, .color = 0.4};
    LabRange range = oklab_range;
    if (space == ColorSpace::lab) {
        range = lab_range;
    } else if (space == ColorSpace::lch) {
        range = lch_range;
    }
    const bool polar = space == ColorSpace::lch || space == ColorSpace::oklch;
    if (arguments.legacy || !is_one_of(arguments.values[0], number_kinds, false) ||
        !is_one_of(arguments.values[1], number_kinds, false) ||
        !is_one_of(arguments.values[2], polar ? hue_kinds : number_kinds, false)) {
        return std::unexpected(ColorError::invalid);
    }
    std::expected<SpaceColor, ColorError> color = start_color(space, arguments);
    if (color) {
        const double lightness = component_value(arguments.values[0], range.lightness);
        const double second = component_value(arguments.values[1], range.color);
        color->values = {
            std::clamp(lightness, 0.0, range.lightness),
            polar ? std::max(second, 0.0) : second,
            polar ? wrapped_hue(arguments.values[2].value)
                  : component_value(arguments.values[2], range.color),
        };
    }
    return color;
}

using NamedSpace = std::pair<std::string_view, ColorSpace>;

// The space of `name` in a list, or null. A loop and not
// std::ranges::find_if, whose iterator is not a pointer with all standard
// libraries.
const ColorSpace* find_space(std::span<const NamedSpace> spaces, std::string_view name) noexcept {
    for (const NamedSpace& entry : spaces) {
        if (equals_ignoring_ascii_case(name, entry.first)) {
            return &entry.second;
        }
    }
    return nullptr;
}

// The color spaces of the color() function.
constexpr std::array<NamedSpace, 9> predefined_spaces = {
    {
        {"srgb", ColorSpace::srgb},
        {"srgb-linear", ColorSpace::srgb_linear},
        {"display-p3", ColorSpace::display_p3},
        {"a98-rgb", ColorSpace::a98_rgb},
        {"prophoto-rgb", ColorSpace::prophoto_rgb},
        {"rec2020", ColorSpace::rec2020},
        {"xyz", ColorSpace::xyz_d65},
        {"xyz-d50", ColorSpace::xyz_d50},
        {"xyz-d65", ColorSpace::xyz_d65},
    },
};

// Reads color(): `inside` is the name of a color space and three values with
// no limits.
std::expected<SpaceColor, ColorError>
parse_predefined_color(std::span<const Token> inside) noexcept {
    while (!inside.empty() && inside.front().type == TokenType::whitespace) {
        inside = inside.subspan(1);
    }
    if (inside.empty() || inside.front().type != TokenType::ident) {
        return std::unexpected(ColorError::invalid);
    }
    const ColorSpace* space = find_space(predefined_spaces, inside.front().value);
    const std::expected<Arguments, ColorError> arguments = read_arguments(inside.subspan(1));
    if (space == nullptr || !arguments || arguments->legacy) {
        return std::unexpected(ColorError::invalid);
    }
    std::expected<SpaceColor, ColorError> color = start_color(*space, *arguments);
    for (std::size_t index = 0; index < arguments->values.size(); ++index) {
        const Argument& value = arguments->values.at(index);
        if (!color || !is_one_of(value, number_kinds, false)) {
            return std::unexpected(ColorError::invalid);
        }
        color->values.at(index) = component_value(value, 1.0);
    }
    return color;
}

// The color functions with three values, and the space of each.
constexpr std::array<NamedSpace, 9> color_functions = {
    {
        {"rgb", ColorSpace::srgb},
        {"rgba", ColorSpace::srgb},
        {"hsl", ColorSpace::hsl},
        {"hsla", ColorSpace::hsl},
        {"hwb", ColorSpace::hwb},
        {"lab", ColorSpace::lab},
        {"lch", ColorSpace::lch},
        {"oklab", ColorSpace::oklab},
        {"oklch", ColorSpace::oklch},
    },
};

// Reads a color function that has only numbers. `inside` is the tokens
// between its parentheses.
std::expected<SpaceColor, ColorError> parse_color_function(std::string_view name,
                                                           std::span<const Token> inside) noexcept {
    if (equals_ignoring_ascii_case(name, "color")) {
        return parse_predefined_color(inside);
    }
    const ColorSpace* space = find_space(color_functions, name);
    if (space == nullptr) {
        return std::unexpected(ColorError::invalid);
    }
    const std::expected<Arguments, ColorError> arguments = read_arguments(inside);
    if (!arguments) {
        return std::unexpected(arguments.error());
    }
    switch (*space) {
    case ColorSpace::srgb:
        return parse_rgb(*arguments);
    case ColorSpace::hsl:
    case ColorSpace::hwb:
        return parse_hue_function(*arguments, *space);
    default:
        return parse_lab(*arguments, *space);
    }
}

// Reads a color name or transparent.
std::expected<SpaceColor, ColorError> parse_named_color(std::string_view name) noexcept {
    if (equals_ignoring_ascii_case(name, "transparent")) {
        return from_bytes(0, 0, 0, 0);
    }
    constexpr unsigned red_shift = 16;
    constexpr unsigned green_shift = 8;
    constexpr std::uint32_t byte_mask = 0xFF;
    for (const NamedColor& named : named_colors) {
        if (equals_ignoring_ascii_case(name, named.name)) {
            return from_bytes(static_cast<std::uint8_t>((named.rgb >> red_shift) & byte_mask),
                              static_cast<std::uint8_t>((named.rgb >> green_shift) & byte_mask),
                              static_cast<std::uint8_t>(named.rgb & byte_mask), opaque);
        }
    }
    return std::unexpected(ColorError::invalid);
}

// Reads the digits of a hex color, without the '#'.
std::expected<SpaceColor, ColorError> parse_hex_color(std::string_view text) noexcept {
    if (!std::ranges::all_of(text, is_hex_digit)) {
        return std::unexpected(ColorError::invalid);
    }
    // In the short forms, each digit stands for two equal digits: #f80 is
    // #ff8800. Without an alpha digit, the color is opaque.
    constexpr std::size_t short_rgb = 3;
    constexpr std::size_t short_rgba = 4;
    constexpr std::size_t long_rgb = 6;
    constexpr std::size_t long_rgba = 8;
    const bool short_form = text.size() == short_rgb || text.size() == short_rgba;
    if (!short_form && text.size() != long_rgb && text.size() != long_rgba) {
        return std::unexpected(ColorError::invalid);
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
    return from_bytes(channel(0), channel(1), channel(2), channel(3));
}

// Reads the component values of color-mix() one at a time: one token, or a
// function and its arguments.
class ComponentReader {
  public:
    explicit ComponentReader(std::span<const Token> tokens) noexcept : tokens_(tokens) { skip(); }

    // The next component value, or no tokens at the end.
    [[nodiscard]] std::span<const Token> peek() const noexcept {
        if (tokens_.empty()) {
            return {};
        }
        return tokens_.first(opens_block(tokens_.front().type) ? block_end(tokens_, 0) : 1);
    }

    std::span<const Token> take() noexcept {
        const std::span<const Token> component = peek();
        tokens_ = tokens_.subspan(component.size());
        skip();
        return component;
    }

    // Takes the next component value when it has the type `type`.
    bool take_if(TokenType type) noexcept {
        const std::span<const Token> component = peek();
        return !component.empty() && component.front().type == type && !take().empty();
    }

    // Takes the next component value when it is the identifier `word`.
    bool take_word(std::string_view word) noexcept {
        const std::span<const Token> component = peek();
        return !component.empty() && is_ident(component.front(), word) && !take().empty();
    }

    [[nodiscard]] bool at_end() const noexcept { return tokens_.empty(); }

  private:
    void skip() noexcept {
        while (!tokens_.empty() && tokens_.front().type == TokenType::whitespace) {
            tokens_ = tokens_.subspan(1);
        }
    }

    std::span<const Token> tokens_;
};

// The color spaces of color-mix() that color() does not have.
constexpr std::array<std::pair<std::string_view, ColorSpace>, 6> other_mix_spaces = {
    {
        {"lab", ColorSpace::lab},
        {"oklab", ColorSpace::oklab},
        {"lch", ColorSpace::lch},
        {"oklch", ColorSpace::oklch},
        {"hsl", ColorSpace::hsl},
        {"hwb", ColorSpace::hwb},
    },
};

constexpr std::array<std::pair<std::string_view, HueMethod>, 4> hue_methods = {
    {
        {"shorter", HueMethod::shorter},
        {"longer", HueMethod::longer},
        {"increasing", HueMethod::increasing},
        {"decreasing", HueMethod::decreasing},
    },
};

// Reads the start of color-mix(): `in`, a color space, and a hue method or
// not, up to the first comma. As in Chrome, a color-mix() without this part
// mixes in oklab.
std::expected<MixMethod, ColorError> read_mix_method(ComponentReader& reader) noexcept {
    MixMethod method{.space = ColorSpace::oklab, .hue = HueMethod::shorter};
    if (!reader.take_word("in")) {
        return method;
    }
    bool found = false;
    const auto read_space = [&](const auto& spaces) noexcept {
        for (const auto& [name, space] : spaces) {
            if (!found && reader.take_word(name)) {
                method.space = space;
                found = true;
            }
        }
    };
    read_space(predefined_spaces);
    read_space(other_mix_spaces);
    if (!found) {
        return std::unexpected(ColorError::invalid);
    }
    if (has_hue(method.space)) {
        for (const auto& [name, hue] : hue_methods) {
            if (reader.take_word(name)) {
                method.hue = hue;
                if (!reader.take_word("hue")) {
                    return std::unexpected(ColorError::invalid);
                }
                break;
            }
        }
    }
    if (!reader.take_if(TokenType::comma)) {
        return std::unexpected(ColorError::invalid);
    }
    return method;
}

// A color inside color-mix(), and whether it depends on currentcolor. Then
// its steps are in the ColorMixes too.
struct MixColor {
    SpaceColor color;
    bool has_current;
};

// One of the two colors of color-mix(). The percentage is from 0 to 1.
struct MixPart {
    MixColor color;
    double share;
    bool has_share;
};

// The share of a color: a percentage from 0% to 100%, before or after the
// color. A part with no percentage does not change.
std::expected<void, ColorError> read_share(ComponentReader& reader, MixPart& part) noexcept {
    constexpr double hundred = 100.0;
    const std::span<const Token> component = reader.peek();
    if (component.empty() || component.front().type != TokenType::percentage) {
        return {};
    }
    const double share = component.front().number / hundred;
    if (part.has_share || share < 0.0 || share > 1.0) {
        return std::unexpected(ColorError::invalid);
    }
    part.share = share;
    part.has_share = true;
    reader.take();
    return {};
}

// NOLINTBEGIN(misc-no-recursion): max_mix_depth limits the depth.
std::expected<MixColor, ColorError> parse_space_color(std::span<const Token> component,
                                                      const CurrentColor& current,
                                                      int depth) noexcept;

std::expected<MixPart, ColorError> read_mix_part(ComponentReader& reader,
                                                 const CurrentColor& current, int depth) noexcept {
    MixPart part{};
    const std::expected<void, ColorError> before = read_share(reader, part);
    if (!before) {
        return std::unexpected(before.error());
    }
    const std::expected<MixColor, ColorError> color =
        parse_space_color(reader.take(), current, depth);
    if (!color) {
        return std::unexpected(color.error());
    }
    part.color = *color;
    const std::expected<void, ColorError> after = read_share(reader, part);
    if (!after) {
        return std::unexpected(after.error());
    }
    return part;
}

// Adds the step of a color-mix() after the steps of its two colors. A color
// with no currentcolor has no steps: it is in the step.
std::expected<void, Error> add_mix_step(const MixColor& first, const MixColor& second,
                                        const ColorMix& mix, ColorMixes& mixes) noexcept {
    if (first.has_current && second.has_current) {
        return mixes.add_step(ColorMixStep{
            .kind = ColorMixStep::Kind::mix_stack,
            .color = SpaceColor(),
            .mix = mix,
        });
    }
    if (first.has_current) {
        return mixes.add_step(ColorMixStep{
            .kind = ColorMixStep::Kind::mix_color_second,
            .color = second.color,
            .mix = mix,
        });
    }
    if (second.has_current) {
        return mixes.add_step(ColorMixStep{
            .kind = ColorMixStep::Kind::mix_color_first,
            .color = first.color,
            .mix = mix,
        });
    }
    return {};
}

// Reads color-mix() (CSS Color 5, section 2). `inside` is the tokens between
// its parentheses.
std::expected<MixColor, ColorError>
parse_color_mix(std::span<const Token> inside, const CurrentColor& current, int depth) noexcept {
    ComponentReader reader(inside);
    const std::expected<MixMethod, ColorError> method = read_mix_method(reader);
    if (!method || depth >= max_mix_depth) {
        return std::unexpected(ColorError::invalid);
    }
    std::expected<MixPart, ColorError> first = read_mix_part(reader, current, depth + 1);
    if (!first) {
        return std::unexpected(first.error());
    }
    if (!reader.take_if(TokenType::comma)) {
        return std::unexpected(ColorError::invalid);
    }
    std::expected<MixPart, ColorError> second = read_mix_part(reader, current, depth + 1);
    if (!second) {
        return std::unexpected(second.error());
    }
    if (!reader.at_end()) {
        return std::unexpected(ColorError::invalid);
    }
    // A color with no percentage has the rest up to 100%.
    constexpr double half = 0.5;
    if (!first->has_share) {
        first->share = second->has_share ? 1.0 - second->share : half;
    }
    if (!second->has_share) {
        second->share = 1.0 - first->share;
    }
    // A sum other than 100% keeps the ratio of the colors. A sum below 100%
    // also makes the result more transparent. As in Chrome, two shares of 0%
    // give a transparent color.
    const double sum = first->share + second->share;
    const ColorMix mix{
        .method = *method,
        .progress = sum > 0.0 ? second->share / sum : half,
        .alpha = std::min(sum, 1.0),
    };
    if (current.mixes != nullptr &&
        !add_mix_step(first->color, second->color, mix, *current.mixes)) {
        return std::unexpected(ColorError::out_of_memory);
    }
    return MixColor{
        .color = mix_colors(first->color.color, second->color.color, mix),
        .has_current = first->color.has_current || second->color.has_current,
    };
}

// Reads a color with the full precision of its form. `depth` is the number
// of color-mix() functions around it.
std::expected<MixColor, ColorError> parse_space_color(std::span<const Token> component,
                                                      const CurrentColor& current,
                                                      int depth) noexcept {
    if (component.empty()) {
        return std::unexpected(ColorError::invalid);
    }
    const auto constant = [](const SpaceColor& color) noexcept {
        return MixColor{.color = color, .has_current = false};
    };
    const Token& token = component.front();
    switch (token.type) {
    case TokenType::ident:
        if (equals_ignoring_ascii_case(token.value, "currentcolor")) {
            if (current.mixes != nullptr && !current.mixes->add_step(ColorMixStep())) {
                return std::unexpected(ColorError::out_of_memory);
            }
            return MixColor{.color = to_space_color(current.color), .has_current = true};
        }
        return parse_named_color(token.value).transform(constant);
    case TokenType::hash:
        return parse_hex_color(token.value).transform(constant);
    case TokenType::function: {
        std::span<const Token> inside = component.subspan(1);
        if (!inside.empty() && inside.back().type == TokenType::close_paren) {
            inside = inside.first(inside.size() - 1);
        }
        return equals_ignoring_ascii_case(token.value, "color-mix")
                   ? parse_color_mix(inside, current, depth)
                   : parse_color_function(token.value, inside).transform(constant);
    }
    default:
        return std::unexpected(ColorError::invalid);
    }
}

// NOLINTEND(misc-no-recursion)

// True for a function of the legacy syntax: rgb(), hsl(), hwb() and their
// other names.
bool is_legacy_function(std::string_view name) noexcept {
    return std::ranges::any_of(color_functions, [name](const auto& entry) noexcept {
        const auto& [function, space] = entry;
        return equals_ignoring_ascii_case(name, function) &&
               (space == ColorSpace::srgb || space == ColorSpace::hsl || space == ColorSpace::hwb);
    });
}

} // namespace

SpaceColor to_space_color(Color color) noexcept {
    return from_bytes(color.red, color.green, color.blue, color.alpha);
}

Color to_color(const SpaceColor& color) noexcept {
    const SpaceColor srgb = convert_color(color, ColorSpace::srgb);
    return Color{
        .red = to_byte(srgb.values[0]),
        .green = to_byte(srgb.values[1]),
        .blue = to_byte(srgb.values[2]),
        .alpha = to_byte(srgb.alpha),
    };
}

std::expected<ColorValue, ColorError> parse_color(std::span<const Token> component,
                                                  const CurrentColor& current) noexcept {
    if (component.size() == 1 && is_ident(component.front(), "currentcolor")) {
        return ColorValue{.color = Color(), .is_current = true, .mix = 0};
    }
    const std::expected<MixColor, ColorError> color = parse_space_color(component, current, 0);
    if (!color) {
        if (current.mixes != nullptr) {
            current.mixes->cancel();
        }
        return std::unexpected(color.error());
    }
    ColorValue value{.color = to_color(color->color), .is_current = false, .mix = 0};
    const Token& token = component.front();
    // As in Chrome, a legacy function with none is not a legacy color.
    const bool has_none =
        std::ranges::any_of(color->color.missing, [](bool missing) noexcept { return missing; });
    value.color.legacy =
        token.type != TokenType::function || (is_legacy_function(token.value) && !has_none);
    if (color->has_current && current.mixes != nullptr) {
        const std::expected<std::uint16_t, ColorMixFailure> number = current.mixes->finish();
        if (!number && number.error() == ColorMixFailure::out_of_memory) {
            return std::unexpected(ColorError::out_of_memory);
        }
        // A mix that does not fit in the table keeps the color of the element
        // that has its declaration.
        value.mix = number.value_or(std::uint16_t{0});
    }
    return value;
}

} // namespace rakit::ui
