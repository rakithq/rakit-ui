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

// The largest value of an 8-bit channel.
constexpr double max_channel = 255.0;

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
std::expected<Argument, ColorFunctionError> read_argument(const Token& token) noexcept {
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
    return std::unexpected(ColorFunctionError::invalid);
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

    [[nodiscard]] std::expected<Arguments, ColorFunctionError> finish() const noexcept {
        if (expect_value_ || count_ < arguments_.values.size()) {
            return std::unexpected(ColorFunctionError::invalid);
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
        const std::expected<Argument, ColorFunctionError> argument = read_argument(token);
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
std::expected<Arguments, ColorFunctionError>
read_arguments(std::span<const Token> component) noexcept {
    std::span<const Token> inside = component.subspan(1);
    if (!inside.empty() && inside.back().type == TokenType::close_paren) {
        inside = inside.first(inside.size() - 1);
    }
    ArgumentReader reader(std::ranges::any_of(
        inside, [](const Token& token) noexcept { return token.type == TokenType::comma; }));
    for (const Token& token : inside) {
        if (!reader.add(token)) {
            return std::unexpected(ColorFunctionError::invalid);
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

std::expected<Color, ColorFunctionError> parse_rgb(const Arguments& arguments) noexcept {
    constexpr double hundred = 100.0;
    for (const Argument& value : arguments.values) {
        if (!is_one_of(value, number_kinds, arguments.legacy)) {
            return std::unexpected(ColorFunctionError::invalid);
        }
        // The legacy form has only numbers or only percentages.
        if (arguments.legacy && value.kind != arguments.values[0].kind) {
            return std::unexpected(ColorFunctionError::invalid);
        }
    }
    if (!has_valid_alpha(arguments)) {
        return std::unexpected(ColorFunctionError::invalid);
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
std::expected<double, ColorFunctionError> read_fraction(const Argument& argument,
                                                        bool legacy) noexcept {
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
        return std::unexpected(ColorFunctionError::invalid);
    }
    return argument.value / hundred;
}

std::expected<Color, ColorFunctionError> parse_hsl(const Arguments& arguments) noexcept {
    const std::expected<double, ColorFunctionError> saturation =
        read_fraction(arguments.values[1], arguments.legacy);
    const std::expected<double, ColorFunctionError> lightness =
        read_fraction(arguments.values[2], arguments.legacy);
    if (!is_one_of(arguments.values[0], hue_kinds, arguments.legacy) || !saturation || !lightness ||
        !has_valid_alpha(arguments)) {
        return std::unexpected(ColorFunctionError::invalid);
    }
    const double hue = wrapped_hue(arguments.values[0].value);
    return to_color(hsl_to_rgb(hue, unit_fraction(*saturation), *lightness),
                    alpha_channel(arguments));
}

// hwb() has only the modern form.
std::expected<Color, ColorFunctionError> parse_hwb(const Arguments& arguments) noexcept {
    const std::expected<double, ColorFunctionError> white_value =
        read_fraction(arguments.values[1], false);
    const std::expected<double, ColorFunctionError> black_value =
        read_fraction(arguments.values[2], false);
    if (arguments.legacy || !is_one_of(arguments.values[0], hue_kinds, false) || !white_value ||
        !black_value || !has_valid_alpha(arguments)) {
        return std::unexpected(ColorFunctionError::invalid);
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

} // namespace

std::expected<Color, ColorFunctionError>
parse_color_function(std::span<const Token> component) noexcept {
    if (component.empty() || component[0].type != TokenType::function) {
        return std::unexpected(ColorFunctionError::invalid);
    }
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
        return std::unexpected(ColorFunctionError::invalid);
    }
    const std::expected<Arguments, ColorFunctionError> arguments = read_arguments(component);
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
    return std::unexpected(ColorFunctionError::invalid);
}

} // namespace rakit::ui
