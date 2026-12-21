#include "core/color.hpp"

#include "core/css_tokenizer.hpp"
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

// Reads the arguments of a function: the tokens after the function token, up
// to the ')'. A comma in the arguments selects the legacy form.
std::expected<Arguments, ColorError> read_arguments(std::span<const Token> component) noexcept {
    std::span<const Token> inside = component.subspan(1);
    if (!inside.empty() && inside.back().type == TokenType::close_paren) {
        inside = inside.first(inside.size() - 1);
    }
    ArgumentReader reader(std::ranges::any_of(
        inside, [](const Token& token) noexcept { return token.type == TokenType::comma; }));
    for (const Token& token : inside) {
        if (!reader.add(token)) {
            return std::unexpected(ColorError::invalid);
        }
    }
    return reader.finish();
}

// A channel value from 0 to 255, rounded to the nearest whole number. NaN
// gives 0.
std::uint8_t to_channel(double value) noexcept {
    constexpr double half = 0.5;
    if (!(value > 0.0)) {
        return 0;
    }
    return static_cast<std::uint8_t>(std::min(value, max_channel) + half);
}

// A fraction limited to the range from 0 to 1. NaN gives 0.
double unit_fraction(double value) noexcept {
    if (!(value > 0.0)) {
        return 0.0;
    }
    return std::min(value, 1.0);
}

// The alpha channel of a color: a number from 0 to 1 or a percentage. A
// color with no alpha value is opaque.
std::uint8_t alpha_channel(const Arguments& arguments) noexcept {
    constexpr double hundred = 100.0;
    if (!arguments.has_alpha) {
        return to_channel(max_channel);
    }
    const Argument& alpha = arguments.alpha;
    const double fraction =
        alpha.kind == ArgumentKind::percentage ? alpha.value / hundred : alpha.value;
    return to_channel(unit_fraction(fraction) * max_channel);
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

// The kinds of an rgb() channel, and of an alpha value.
constexpr std::array<ArgumentKind, 3> number_kinds = {
    ArgumentKind::number,
    ArgumentKind::percentage,
    ArgumentKind::none,
};

bool has_valid_alpha(const Arguments& arguments) noexcept {
    return !arguments.has_alpha || is_one_of(arguments.alpha, number_kinds, arguments.legacy);
}

std::expected<Color, ColorError> parse_rgb(const Arguments& arguments) noexcept {
    constexpr double hundred = 100.0;
    for (const Argument& value : arguments.values) {
        if (!is_one_of(value, number_kinds, arguments.legacy)) {
            return std::unexpected(ColorError::invalid);
        }
        // The legacy form has only numbers or only percentages.
        if (arguments.legacy && value.kind != arguments.values[0].kind) {
            return std::unexpected(ColorError::invalid);
        }
    }
    if (!has_valid_alpha(arguments)) {
        return std::unexpected(ColorError::invalid);
    }
    std::array<std::uint8_t, 3> channels{};
    for (std::size_t index = 0; index < channels.size(); ++index) {
        const Argument& value = arguments.values.at(index);
        channels.at(index) =
            to_channel(value.kind == ArgumentKind::percentage ? value.value * max_channel / hundred
                                                              : value.value);
    }
    return Color{
        .red = channels[0],
        .green = channels[1],
        .blue = channels[2],
        .alpha = alpha_channel(arguments),
    };
}

// A hue in degrees from 0 to 360: the rest after whole turns, exact as
// fmod() is. As in Chrome, a hue above the largest float, infinity or NaN
// gives 0.
double wrapped_hue(double degrees) noexcept {
    constexpr double turn = 360.0;
    constexpr double half = 0.5;
    const bool negative = degrees < 0.0;
    double rest = negative ? -degrees : degrees;
    // Also false for NaN.
    const bool in_range = rest <= static_cast<double>(std::numeric_limits<float>::max());
    if (!in_range) {
        return 0.0;
    }
    // Long division in base 2: each step is a turn times a power of 2. A step
    // at or below the rest and above half of it gives an exact difference.
    double step = turn;
    while (step + step <= rest) {
        step += step;
    }
    while (step >= turn) {
        if (rest >= step) {
            rest -= step;
        }
        step *= half;
    }
    return negative ? turn - rest : rest;
}

struct Rgb {
    double red;
    double green;
    double blue;
};

// The sRGB color of a hue, a saturation from 0 to 1 and a lightness (CSS
// Color 4, section 7.1). Each channel is from 0 to 1 when the lightness is.
// A lightness below 0 gives channels of 0 or less, and above 1 gives
// channels of 1 or more, so to_channel() limits them to black or white.
Rgb hsl_to_rgb(double hue, double saturation, double lightness) noexcept {
    constexpr double sector = 30.0;
    constexpr double sectors = 12.0;
    constexpr double third = 3.0;
    constexpr double ninth = 9.0;
    const double amount = saturation * (lightness < 1.0 - lightness ? lightness : 1.0 - lightness);
    const auto channel = [&](double start) noexcept {
        double place = start + (hue / sector);
        if (place >= sectors) {
            place -= sectors;
        }
        const double rise = place - third;
        const double fall = ninth - place;
        double step = rise < fall ? rise : fall;
        step = step < 1.0 ? step : 1.0;
        step = step > -1.0 ? step : -1.0;
        return lightness - (amount * step);
    };
    constexpr double red_start = 0.0;
    constexpr double green_start = 8.0;
    constexpr double blue_start = 4.0;
    return Rgb{
        .red = channel(red_start),
        .green = channel(green_start),
        .blue = channel(blue_start),
    };
}

Color to_color(const Rgb& rgb, std::uint8_t alpha) noexcept {
    return Color{
        .red = to_channel(rgb.red * max_channel),
        .green = to_channel(rgb.green * max_channel),
        .blue = to_channel(rgb.blue * max_channel),
        .alpha = alpha,
    };
}

constexpr std::array<ArgumentKind, 3> hue_kinds = {
    ArgumentKind::number,
    ArgumentKind::angle,
    ArgumentKind::none,
};

// A percentage of hsl() or hwb() as a fraction of 1, with no limits. The
// modern form also takes a number, which is the same as a percentage.
std::expected<double, ColorError> read_fraction(const Argument& argument, bool legacy) noexcept {
    constexpr double hundred = 100.0;
    constexpr std::array<ArgumentKind, 1> legacy_kinds = {ArgumentKind::percentage};
    constexpr std::array<ArgumentKind, 3> modern_kinds = {
        ArgumentKind::percentage,
        ArgumentKind::number,
        ArgumentKind::none,
    };
    const bool valid =
        legacy ? is_one_of(argument, legacy_kinds, true) : is_one_of(argument, modern_kinds, false);
    if (!valid) {
        return std::unexpected(ColorError::invalid);
    }
    return argument.value / hundred;
}

std::expected<Color, ColorError> parse_hsl(const Arguments& arguments) noexcept {
    const std::expected<double, ColorError> saturation =
        read_fraction(arguments.values[1], arguments.legacy);
    const std::expected<double, ColorError> lightness =
        read_fraction(arguments.values[2], arguments.legacy);
    if (!is_one_of(arguments.values[0], hue_kinds, arguments.legacy) || !saturation || !lightness ||
        !has_valid_alpha(arguments)) {
        return std::unexpected(ColorError::invalid);
    }
    const double hue = wrapped_hue(arguments.values[0].value);
    return to_color(hsl_to_rgb(hue, unit_fraction(*saturation), *lightness),
                    alpha_channel(arguments));
}

// hwb() has only the modern form.
std::expected<Color, ColorError> parse_hwb(const Arguments& arguments) noexcept {
    const std::expected<double, ColorError> white_value = read_fraction(arguments.values[1], false);
    const std::expected<double, ColorError> black_value = read_fraction(arguments.values[2], false);
    if (arguments.legacy || !is_one_of(arguments.values[0], hue_kinds, false) || !white_value ||
        !black_value || !has_valid_alpha(arguments)) {
        return std::unexpected(ColorError::invalid);
    }
    // As in Chrome, white and black have a lower limit of 0 and no upper
    // limit.
    const double white = std::max(*white_value, 0.0);
    const double black = std::max(*black_value, 0.0);
    const std::uint8_t alpha = alpha_channel(arguments);
    // White and black of 1 or more together give a gray.
    if (white + black >= 1.0) {
        const double gray = white / (white + black);
        return to_color(Rgb{.red = gray, .green = gray, .blue = gray}, alpha);
    }
    constexpr double half = 0.5;
    const Rgb pure = hsl_to_rgb(wrapped_hue(arguments.values[0].value), 1.0, half);
    const double rest = 1.0 - white - black;
    return to_color(
        Rgb{
            .red = (pure.red * rest) + white,
            .green = (pure.green * rest) + white,
            .blue = (pure.blue * rest) + white,
        },
        alpha);
}

// Reads rgb(), rgba(), hsl(), hsla() or hwb(). `component` is the function
// token and all tokens up to its ')'.
std::expected<Color, ColorError> parse_color_function(std::span<const Token> component) noexcept {
    const std::string_view name = component[0].value;
    enum class Kind : std::uint8_t { rgb, hsl, hwb };
    Kind kind = Kind::rgb;
    if (equals_ignoring_ascii_case(name, "rgb") || equals_ignoring_ascii_case(name, "rgba")) {
        kind = Kind::rgb;
    } else if (equals_ignoring_ascii_case(name, "hsl") ||
               equals_ignoring_ascii_case(name, "hsla")) {
        kind = Kind::hsl;
    } else if (equals_ignoring_ascii_case(name, "hwb")) {
        kind = Kind::hwb;
    } else {
        return std::unexpected(ColorError::invalid);
    }
    const std::expected<Arguments, ColorError> arguments = read_arguments(component);
    if (!arguments) {
        return std::unexpected(arguments.error());
    }
    switch (kind) {
    case Kind::rgb:
        return parse_rgb(*arguments);
    case Kind::hsl:
        return parse_hsl(*arguments);
    case Kind::hwb:
        return parse_hwb(*arguments);
    }
    return std::unexpected(ColorError::invalid);
}

// Reads a color name or transparent.
std::expected<Color, ColorError> parse_named_color(std::string_view name) noexcept {
    if (equals_ignoring_ascii_case(name, "transparent")) {
        return Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    }
    constexpr unsigned red_shift = 16;
    constexpr unsigned green_shift = 8;
    constexpr std::uint32_t byte_mask = 0xFF;
    for (const NamedColor& named : named_colors) {
        if (equals_ignoring_ascii_case(name, named.name)) {
            return Color{
                .red = static_cast<std::uint8_t>((named.rgb >> red_shift) & byte_mask),
                .green = static_cast<std::uint8_t>((named.rgb >> green_shift) & byte_mask),
                .blue = static_cast<std::uint8_t>(named.rgb & byte_mask),
                .alpha = opaque,
            };
        }
    }
    return std::unexpected(ColorError::invalid);
}

// Reads the digits of a hex color, without the '#'.
std::expected<Color, ColorError> parse_hex_color(std::string_view text) noexcept {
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
    return Color{
        .red = channel(0),
        .green = channel(1),
        .blue = channel(2),
        .alpha = channel(3),
    };
}

} // namespace

std::expected<ColorValue, ColorError> parse_color(std::span<const Token> component) noexcept {
    if (component.empty()) {
        return std::unexpected(ColorError::invalid);
    }
    const Token& token = component[0];
    if (token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, "currentcolor")) {
        return ColorValue{.color = {}, .is_current = true};
    }
    std::expected<Color, ColorError> color = std::unexpected(ColorError::invalid);
    if (token.type == TokenType::function) {
        color = parse_color_function(component);
    } else if (token.type == TokenType::ident) {
        color = parse_named_color(token.value);
    } else if (token.type == TokenType::hash) {
        color = parse_hex_color(token.value);
    }
    if (!color) {
        return std::unexpected(color.error());
    }
    return ColorValue{.color = *color, .is_current = false};
}

} // namespace rakit::ui
