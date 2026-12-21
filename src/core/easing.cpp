#include "core/easing.hpp"

#include "core/css_tokenizer.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

struct KeywordInfo {
    std::string_view name;
    EasingKeyword keyword;
};

constexpr std::array<KeywordInfo, 7> keywords = {
    KeywordInfo{.name = "linear", .keyword = EasingKeyword::linear},
    KeywordInfo{.name = "ease", .keyword = EasingKeyword::ease},
    KeywordInfo{.name = "ease-in", .keyword = EasingKeyword::ease_in},
    KeywordInfo{.name = "ease-out", .keyword = EasingKeyword::ease_out},
    KeywordInfo{.name = "ease-in-out", .keyword = EasingKeyword::ease_in_out},
    KeywordInfo{.name = "step-start", .keyword = EasingKeyword::step_start},
    KeywordInfo{.name = "step-end", .keyword = EasingKeyword::step_end},
};

struct PositionInfo {
    std::string_view name;
    StepPosition position;
};

constexpr std::array<PositionInfo, 6> positions = {
    PositionInfo{.name = "jump-start", .position = StepPosition::jump_start},
    PositionInfo{.name = "jump-end", .position = StepPosition::jump_end},
    PositionInfo{.name = "jump-none", .position = StepPosition::jump_none},
    PositionInfo{.name = "jump-both", .position = StepPosition::jump_both},
    PositionInfo{.name = "start", .position = StepPosition::start},
    PositionInfo{.name = "end", .position = StepPosition::end},
};

constexpr float hundred = 100.0F;

// The control points of the keywords (CSS Easing 2, section 3.2).
constexpr std::array<float, 4> linear_curve = {0.0F, 0.0F, 1.0F, 1.0F};
constexpr std::array<float, 4> ease_in_curve = {0.42F, 0.0F, 1.0F, 1.0F};
constexpr std::array<float, 4> ease_out_curve = {0.0F, 0.0F, 0.58F, 1.0F};
constexpr std::array<float, 4> ease_in_out_curve = {0.42F, 0.0F, 0.58F, 1.0F};

// The largest size of a number of linear() and of the y of cubic-bezier():
// larger values give no useful curve, and they could overflow a float.
constexpr double max_control = 1e6;

// The number of a token whose size is at most max_control. The result of a
// math function goes to that range, and another number past it has no value.
std::expected<double, EasingError> control_number(const Token& token) noexcept {
    const double number = std::clamp(token.number, -max_control, max_control);
    if (number != token.number && !token.computed) {
        return std::unexpected(EasingError::invalid);
    }
    return number;
}

// The timing function of a keyword (CSS Easing 2, sections 2.2 and 3.2).
Easing keyword_easing(EasingKeyword keyword) noexcept {
    Easing easing;
    easing.keyword = keyword;
    switch (keyword) {
    case EasingKeyword::none:
    case EasingKeyword::ease:
        break;
    case EasingKeyword::linear:
        easing.bezier = linear_curve;
        break;
    case EasingKeyword::ease_in:
        easing.bezier = ease_in_curve;
        break;
    case EasingKeyword::ease_out:
        easing.bezier = ease_out_curve;
        break;
    case EasingKeyword::ease_in_out:
        easing.bezier = ease_in_out_curve;
        break;
    case EasingKeyword::step_start:
        easing.kind = EasingKind::steps;
        easing.position = StepPosition::start;
        break;
    case EasingKeyword::step_end:
        easing.kind = EasingKind::steps;
        easing.position = StepPosition::end;
        break;
    }
    return easing;
}

// The arguments of a function component, split at the commas, each with no
// white space at the start or the end. Gives false for more than
// `arguments.size()` arguments or for an empty argument.
bool split_arguments(std::span<const Token> component, std::span<std::span<const Token>> arguments,
                     std::size_t& count) noexcept {
    std::span<const Token> inside = component.subspan(1);
    if (!inside.empty() && inside.back().type == TokenType::close_paren) {
        inside = inside.first(inside.size() - 1);
    }
    count = 0;
    std::size_t position = 0;
    while (position <= inside.size()) {
        const std::size_t start = position;
        while (position < inside.size() && inside[position].type != TokenType::comma) {
            position =
                opens_block(inside[position].type) ? block_end(inside, position) : position + 1;
        }
        const std::span<const Token> argument =
            trim_white_space(inside.subspan(start, position - start));
        if (argument.empty() || count == arguments.size()) {
            return false;
        }
        arguments[count++] = argument;
        // Past the comma, or past the end.
        ++position;
    }
    return true;
}

// The number of a single number token, or no value.
std::expected<double, EasingError> single_number(std::span<const Token> argument) noexcept {
    if (argument.size() != 1 || argument[0].type != TokenType::number) {
        return std::unexpected(EasingError::invalid);
    }
    return control_number(argument[0]);
}

// True for a number token with no fraction and no exponent: an <integer>.
// The result of a math function is a number that the parser makes an
// integer.
bool is_integer(const Token& token) noexcept {
    return token.type == TokenType::number &&
           (token.computed || token.text.find_first_of(".eE") == std::string_view::npos);
}

std::expected<Easing, EasingError> parse_cubic_bezier(std::span<const Token> component) noexcept {
    std::array<std::span<const Token>, 4> arguments{};
    std::size_t count = 0;
    if (!split_arguments(component, arguments, count) || count != arguments.size()) {
        return std::unexpected(EasingError::invalid);
    }
    Easing easing;
    easing.keyword = EasingKeyword::none;
    for (std::size_t index = 0; index < count; ++index) {
        const std::expected<double, EasingError> number = single_number(arguments.at(index));
        if (!number) {
            return std::unexpected(number.error());
        }
        // The x of each control point is a time: from 0 to 1.
        const bool is_x = index % 2 == 0;
        if (is_x && (*number < 0.0 || *number > 1.0)) {
            return std::unexpected(EasingError::invalid);
        }
        easing.bezier.at(index) = static_cast<float>(*number);
    }
    return easing;
}

std::expected<Easing, EasingError> parse_steps(std::span<const Token> component) noexcept {
    std::array<std::span<const Token>, 2> arguments{};
    std::size_t count = 0;
    if (!split_arguments(component, arguments, count) || arguments[0].size() != 1 ||
        !is_integer(arguments[0][0])) {
        return std::unexpected(EasingError::invalid);
    }
    Easing easing;
    easing.kind = EasingKind::steps;
    easing.keyword = EasingKeyword::none;
    if (count == 2) {
        const std::span<const Token> word = arguments[1];
        bool found = false;
        for (const PositionInfo& info : positions) {
            if (word.size() == 1 && is_ident(word[0], info.name)) {
                easing.position = info.position;
                found = true;
            }
        }
        if (!found) {
            return std::unexpected(EasingError::invalid);
        }
    }
    constexpr double max_steps = 1e6;
    const double minimum = easing.position == StepPosition::jump_none ? 2.0 : 1.0;
    double number = arguments[0][0].number;
    if (arguments[0][0].computed) {
        // To the nearest integer in the range.
        constexpr double half = 0.5;
        number = static_cast<double>(
            static_cast<std::uint32_t>(std::clamp(number, 1.0, max_steps) + half));
    }
    if (number < minimum || number > max_steps) {
        return std::unexpected(EasingError::invalid);
    }
    easing.steps = static_cast<std::uint32_t>(number);
    return easing;
}

// One argument of linear(): an output and 0, 1 or 2 inputs.
struct LinearStop {
    float output;
    std::array<float, 2> inputs;
    std::size_t input_count;
};

// Reads `<number> && <percentage>{0,2}`: the percentages are next to each
// other, before or after the number.
std::expected<LinearStop, EasingError> read_linear_stop(std::span<const Token> argument) noexcept {
    LinearStop stop{.output = 0.0F, .inputs = {}, .input_count = 0};
    bool has_output = false;
    // Where the percentages are: before (1) or after (2) the number.
    int side = 0;
    for (const Token& token : argument) {
        if (token.type == TokenType::whitespace) {
            continue;
        }
        const std::expected<double, EasingError> number = control_number(token);
        if (!number) {
            return std::unexpected(number.error());
        }
        if (token.type == TokenType::number && !has_output) {
            stop.output = static_cast<float>(*number);
            has_output = true;
            continue;
        }
        const int here = has_output ? 2 : 1;
        if (token.type != TokenType::percentage || stop.input_count == 2 ||
            (side != 0 && side != here)) {
            return std::unexpected(EasingError::invalid);
        }
        side = here;
        stop.inputs.at(stop.input_count++) = static_cast<float>(*number);
    }
    if (!has_output) {
        return std::unexpected(EasingError::invalid);
    }
    return stop;
}

// Fills in the inputs that the author did not give (CSS Easing 2, section
// 2.1.1): 0% and 100% at the ends, no input less than an input before it,
// and inputs spread evenly between two given inputs. `given` is true for
// each point with an input.
void fill_inputs(std::span<LinearPoint> points, std::span<bool> given) noexcept {
    if (!given.front()) {
        points.front().input = 0.0F;
        given.front() = true;
    }
    if (!given.back()) {
        points.back().input = hundred;
        given.back() = true;
    }
    float largest = points.front().input;
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (given[index]) {
            largest = points[index].input > largest ? points[index].input : largest;
            points[index].input = largest;
        }
    }
    std::size_t start = 0;
    for (std::size_t index = 1; index < points.size(); ++index) {
        if (!given[index]) {
            continue;
        }
        const float first = points[start].input;
        const float last = points[index].input;
        const auto gaps = static_cast<float>(index - start);
        for (std::size_t between = start + 1; between < index; ++between) {
            points[between].input =
                first + ((last - first) * static_cast<float>(between - start) / gaps);
        }
        start = index;
    }
}

// Adds the points of one stop: one point, or one for each input.
std::expected<void, EasingError> add_linear_stop(const LinearStop& stop, LinearPoints* points,
                                                 std::span<bool> given,
                                                 std::size_t& count) noexcept {
    const std::size_t added = stop.input_count == 0 ? 1 : stop.input_count;
    if (count + added > max_linear_points) {
        return std::unexpected(EasingError::too_many_points);
    }
    for (std::size_t index = 0; index < added; ++index) {
        if (points != nullptr) {
            points->points.at(count) = LinearPoint{
                .output = stop.output,
                .input = stop.input_count == 0 ? 0.0F : stop.inputs.at(index),
            };
        }
        given[count] = stop.input_count != 0;
        ++count;
    }
    return {};
}

std::expected<Easing, EasingError> parse_linear(std::span<const Token> component,
                                                LinearPoints* points) noexcept {
    std::span<const Token> inside = component.subspan(1);
    if (!inside.empty() && inside.back().type == TokenType::close_paren) {
        inside = inside.first(inside.size() - 1);
    }
    std::array<bool, max_linear_points> given{};
    std::size_t count = 0;
    std::size_t arguments = 0;
    std::size_t position = 0;
    while (position <= inside.size()) {
        const std::size_t start = position;
        while (position < inside.size() && inside[position].type != TokenType::comma) {
            position =
                opens_block(inside[position].type) ? block_end(inside, position) : position + 1;
        }
        const std::span<const Token> argument =
            trim_white_space(inside.subspan(start, position - start));
        ++position;
        if (argument.empty()) {
            return std::unexpected(EasingError::invalid);
        }
        const std::expected<LinearStop, EasingError> stop = read_linear_stop(argument);
        if (!stop) {
            return std::unexpected(stop.error());
        }
        ++arguments;
        if (const std::expected<void, EasingError> added =
                add_linear_stop(*stop, points, given, count);
            !added) {
            return std::unexpected(added.error());
        }
    }
    if (arguments < 2) {
        return std::unexpected(EasingError::invalid);
    }
    if (points != nullptr) {
        points->count = count;
        fill_inputs(std::span(points->points).first(count), std::span(given).first(count));
    }
    Easing easing;
    easing.kind = EasingKind::linear_points;
    easing.keyword = EasingKeyword::none;
    return easing;
}

// The largest integer that is not more than `value`, for a value in the
// range of int64. <cmath> is not one of the headers of the core.
double floor_of(double value) noexcept {
    const auto whole = static_cast<double>(static_cast<std::int64_t>(value));
    return whole > value ? whole - 1.0 : whole;
}

// The polynomial form ((cubic p + square) p + linear) p of the x or y of a
// cubic Bézier curve from (0, 0) to (1, 1), with the control values `first`
// and `second`.
struct BezierAxis {
    double cubic;
    double square;
    double linear;

    static BezierAxis of(double first, double second) noexcept {
        const double linear = 3.0 * first;
        const double square = (3.0 * (second - first)) - linear;
        return BezierAxis{.cubic = 1.0 - linear - square, .square = square, .linear = linear};
    }

    [[nodiscard]] double at(double parameter) const noexcept {
        return ((((cubic * parameter) + square) * parameter) + linear) * parameter;
    }
    // The derivative: the powers 3 and 2 become factors.
    [[nodiscard]] double slope(double parameter) const noexcept {
        constexpr double cubic_power = 3.0;
        constexpr double square_power = 2.0;
        return (((cubic_power * cubic * parameter) + (square_power * square)) * parameter) + linear;
    }
};

// The y of a cubic-bezier() timing function at `input`, as Chrome finds it:
// Newton steps, then bisection when they do not converge.
double solve_bezier(const std::array<float, 4>& bezier, double input) noexcept {
    const BezierAxis horizontal =
        BezierAxis::of(static_cast<double>(bezier[0]), static_cast<double>(bezier[2]));
    const BezierAxis vertical =
        BezierAxis::of(static_cast<double>(bezier[1]), static_cast<double>(bezier[3]));
    if (input <= 0.0 || input >= 1.0) {
        return input <= 0.0 ? 0.0 : 1.0;
    }
    constexpr double epsilon = 1e-7;
    constexpr int newton_steps = 8;
    double parameter = input;
    for (int step = 0; step < newton_steps; ++step) {
        const double error = horizontal.at(parameter) - input;
        if (error < epsilon && error > -epsilon) {
            return vertical.at(parameter);
        }
        const double slope = horizontal.slope(parameter);
        constexpr double flat = 1e-6;
        if (slope < flat && slope > -flat) {
            break;
        }
        parameter -= error / slope;
    }
    double low = 0.0;
    double high = 1.0;
    parameter = input;
    constexpr int bisection_steps = 64;
    for (int step = 0; step < bisection_steps; ++step) {
        const double value = horizontal.at(parameter);
        const double error = value - input;
        if (error < epsilon && error > -epsilon) {
            break;
        }
        (value < input ? low : high) = parameter;
        constexpr double half = 0.5;
        parameter = (low + high) * half;
    }
    return vertical.at(parameter);
}

// The output of steps() (CSS Easing 2, section 3.1), with the before flag
// off: a transition has no before phase in its progress.
double solve_steps(const Easing& easing, double input) noexcept {
    const auto steps = static_cast<double>(easing.steps);
    double step = floor_of(input * steps);
    const bool jumps_at_start = easing.position == StepPosition::jump_start ||
                                easing.position == StepPosition::start ||
                                easing.position == StepPosition::jump_both;
    if (jumps_at_start) {
        step += 1.0;
    }
    if (input >= 0.0 && step < 0.0) {
        step = 0.0;
    }
    double jumps = steps;
    if (easing.position == StepPosition::jump_both) {
        jumps += 1.0;
    } else if (easing.position == StepPosition::jump_none) {
        jumps -= 1.0;
    }
    if (input <= 1.0 && step > jumps) {
        step = jumps;
    }
    return step / jumps;
}

// The output of linear() (CSS Easing 2, section 2.1.2): the line through the
// two points around the input, which also goes on past the first and the
// last point.
double solve_linear(std::span<const LinearPoint> points, double input) noexcept {
    if (points.size() < 2) {
        return input;
    }
    const auto input_of = [&points](std::size_t index) noexcept {
        return static_cast<double>(points[index].input) / static_cast<double>(hundred);
    };
    std::size_t first = 0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (input_of(index) <= input) {
            first = index;
        }
    }
    if (first == points.size() - 1) {
        --first;
    }
    const double start = input_of(first);
    const double end = input_of(first + 1);
    const auto output_start = static_cast<double>(points[first].output);
    const auto output_end = static_cast<double>(points[first + 1].output);
    if (start == end) {
        return output_end;
    }
    const double progress = (input - start) / (end - start);
    return output_start + ((output_end - output_start) * progress);
}

} // namespace

std::expected<Easing, EasingError> parse_easing(std::span<const Token> component,
                                                LinearPoints* points) noexcept {
    if (component.empty()) {
        return std::unexpected(EasingError::invalid);
    }
    const Token& first = component[0];
    if (component.size() == 1 && first.type == TokenType::ident) {
        for (const KeywordInfo& info : keywords) {
            if (is_ident(first, info.name)) {
                return keyword_easing(info.keyword);
            }
        }
        return std::unexpected(EasingError::invalid);
    }
    if (first.type != TokenType::function) {
        return std::unexpected(EasingError::invalid);
    }
    if (equals_ignoring_ascii_case(first.value, "cubic-bezier")) {
        return parse_cubic_bezier(component);
    }
    if (equals_ignoring_ascii_case(first.value, "steps")) {
        return parse_steps(component);
    }
    if (equals_ignoring_ascii_case(first.value, "linear")) {
        return parse_linear(component, points);
    }
    return std::unexpected(EasingError::invalid);
}

double evaluate_easing(const Easing& easing, std::span<const LinearPoint> points,
                       double input) noexcept {
    switch (easing.kind) {
    case EasingKind::cubic_bezier:
        if (easing.keyword == EasingKeyword::linear) {
            return input;
        }
        return solve_bezier(easing.bezier, input);
    case EasingKind::steps:
        return solve_steps(easing, input);
    case EasingKind::linear_points:
        return solve_linear(points, input);
    }
    return input;
}

} // namespace rakit::ui
