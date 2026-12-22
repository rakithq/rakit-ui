#include "core/math_functions.hpp"

#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/css_units.hpp"
#include "core/length.hpp"
#include "core/length_formulas.hpp"
#include "core/math_operations.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"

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

using Kind = FormulaStep::Kind;

// What a function accepts as its arguments, and what it gives.
enum class Signature : std::uint8_t {
    // Any type, the same for all arguments, and gives that type.
    same,
    // Any type, the same for all arguments, and gives a number or an angle.
    same_to_number,
    same_to_angle,
    // Numbers, and gives a number or an angle.
    numbers,
    numbers_to_angle,
    // An angle or a number of radians, and gives a number.
    angle_to_number,
};

struct FunctionInfo {
    std::string_view name;
    MathFunction function;
    Signature signature;
    std::size_t min_arguments;
    std::size_t max_arguments;
};

// More arguments than this do not fit on the stack of a formula.
constexpr std::size_t any_count = LengthFormulas::max_stack;

constexpr std::array<FunctionInfo, 21> functions = {
    {
        {
            .name = "min",
            .function = MathFunction::min,
            .signature = Signature::same,
            .min_arguments = 1,
            .max_arguments = any_count,
        },
        {
            .name = "max",
            .function = MathFunction::max,
            .signature = Signature::same,
            .min_arguments = 1,
            .max_arguments = any_count,
        },
        {
            .name = "clamp",
            .function = MathFunction::clamp,
            .signature = Signature::same,
            .min_arguments = 3,
            .max_arguments = 3,
        },
        {
            .name = "round",
            .function = MathFunction::round_nearest,
            .signature = Signature::same,
            .min_arguments = 1,
            .max_arguments = 2,
        },
        {
            .name = "mod",
            .function = MathFunction::mod,
            .signature = Signature::same,
            .min_arguments = 2,
            .max_arguments = 2,
        },
        {
            .name = "rem",
            .function = MathFunction::rem,
            .signature = Signature::same,
            .min_arguments = 2,
            .max_arguments = 2,
        },
        {
            .name = "sin",
            .function = MathFunction::sin,
            .signature = Signature::angle_to_number,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "cos",
            .function = MathFunction::cos,
            .signature = Signature::angle_to_number,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "tan",
            .function = MathFunction::tan,
            .signature = Signature::angle_to_number,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "asin",
            .function = MathFunction::asin,
            .signature = Signature::numbers_to_angle,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "acos",
            .function = MathFunction::acos,
            .signature = Signature::numbers_to_angle,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "atan",
            .function = MathFunction::atan,
            .signature = Signature::numbers_to_angle,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "atan2",
            .function = MathFunction::atan2,
            .signature = Signature::same_to_angle,
            .min_arguments = 2,
            .max_arguments = 2,
        },
        {
            .name = "pow",
            .function = MathFunction::pow,
            .signature = Signature::numbers,
            .min_arguments = 2,
            .max_arguments = 2,
        },
        {
            .name = "sqrt",
            .function = MathFunction::sqrt,
            .signature = Signature::numbers,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "hypot",
            .function = MathFunction::hypot,
            .signature = Signature::same,
            .min_arguments = 1,
            .max_arguments = any_count,
        },
        {
            .name = "log",
            .function = MathFunction::log,
            .signature = Signature::numbers,
            .min_arguments = 1,
            .max_arguments = 2,
        },
        {
            .name = "exp",
            .function = MathFunction::exp,
            .signature = Signature::numbers,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "abs",
            .function = MathFunction::abs,
            .signature = Signature::same,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "sign",
            .function = MathFunction::sign,
            .signature = Signature::same_to_number,
            .min_arguments = 1,
            .max_arguments = 1,
        },
        {
            .name = "progress",
            .function = MathFunction::progress,
            .signature = Signature::same_to_number,
            .min_arguments = 3,
            .max_arguments = 3,
        },
    },
};

// Null for another function. calc() is not in the list, because it only
// groups its argument.
const FunctionInfo* find_function(std::string_view name) noexcept {
    for (const FunctionInfo& info : functions) {
        if (equals_ignoring_ascii_case(name, info.name)) {
            return &info;
        }
    }
    return nullptr;
}

bool is_calc(const Token& token) noexcept {
    return token.type == TokenType::function && equals_ignoring_ascii_case(token.value, "calc");
}

bool is_math(const Token& token) noexcept {
    return token.type == TokenType::function &&
           (is_calc(token) || find_function(token.value) != nullptr);
}

bool is_delim(const Token& token, std::string_view character) noexcept {
    return token.type == TokenType::delim && token.value == character;
}

// The type of a part of a calculation (CSS Values 4, section 10.2): the
// power of each base type. A number has only zeros.
struct MathType {
    int length = 0;
    int percent = 0;
    int angle = 0;
    int time = 0;
    // True when a percentage in the part is a length, because the part adds
    // or compares it with a length.
    bool percent_is_length = false;

    [[nodiscard]] bool same_powers(const MathType& other) const noexcept {
        return length == other.length && percent == other.percent && angle == other.angle &&
               time == other.time;
    }
    [[nodiscard]] bool is_number() const noexcept { return same_powers(MathType()); }
    // The type of a value that uses the part. A percentage with other units,
    // as in calc(10% * 10% / 1px), is a length there.
    [[nodiscard]] MathType used() const noexcept {
        MathType type = *this;
        if (percent != 0 && !is_percent()) {
            type.use_percent_as_length();
        }
        return type;
    }
    [[nodiscard]] bool is_length() const noexcept { return same_powers(MathType{.length = 1}); }
    [[nodiscard]] bool is_percent() const noexcept { return same_powers(MathType{.percent = 1}); }
    [[nodiscard]] bool is_angle() const noexcept { return same_powers(MathType{.angle = 1}); }
    [[nodiscard]] bool is_time() const noexcept { return same_powers(MathType{.time = 1}); }

    void use_percent_as_length() noexcept {
        length += percent;
        percent = 0;
        percent_is_length = true;
    }
};

// The type of a sum or a comparison of two parts. Gives false when they do
// not have the same type.
bool unify(MathType& type, MathType other) noexcept {
    if (type.percent_is_length || other.percent_is_length || type.percent != other.percent) {
        type.use_percent_as_length();
        other.use_percent_as_length();
    }
    return type.same_powers(other);
}

MathType multiplied(MathType type, MathType other, int sign) noexcept {
    if (type.percent_is_length || other.percent_is_length) {
        type.use_percent_as_length();
        other.use_percent_as_length();
    }
    type.length += sign * other.length;
    type.percent += sign * other.percent;
    type.angle += sign * other.angle;
    type.time += sign * other.time;
    return type;
}

// A part of a calculation: `fixed` in px, degrees and seconds, plus
// `percent` percent of the basis. An open part is not such a sum: only its
// steps give its value. The steps of a part that is not open are one
// constant step.
struct Part {
    MathType type;
    double fixed = 0.0;
    double percent = 0.0;
    bool open = false;
    // The first step of the part. The part has the steps from here to the
    // end of the list.
    std::size_t first_step = 0;

    // True when the value does not depend on the basis.
    [[nodiscard]] bool is_fixed() const noexcept { return !open && percent == 0.0; }
    // Which half of the sum the part does not have: 0% alone has no fixed
    // half, and 0px alone has no percentage.
    [[nodiscard]] bool has_no_fixed() const noexcept {
        return fixed == 0.0 && (percent != 0.0 || is_only_percent());
    }
    [[nodiscard]] bool has_no_percent() const noexcept { return percent == 0.0 && !has_no_fixed(); }
    // True when the product with `factor` is such a sum too. An infinite
    // factor needs the size of the full sum first: calc((100% - 300px) *
    // infinity) has the sign of the sum.
    [[nodiscard]] bool can_scale(double factor) const noexcept {
        const bool is_finite = factor * 0.0 == 0.0;
        return !open && (is_finite || has_no_fixed() || has_no_percent());
    }
    // True for only a percentage, which has the same sign and order as its
    // number for each basis that is not negative.
    [[nodiscard]] bool is_only_percent() const noexcept {
        return !open && type.is_percent() && !type.percent_is_length;
    }
};

using PartResult = std::expected<Part, ValueResult>;

// Reads and computes one math function: a recursive parser of the grammar in
// CSS Values 4, section 10.8.
class MathParser {
  public:
    MathParser(std::span<const Token> tokens, const ValueContext& context,
               Array<FormulaStep>& steps) noexcept
        : tokens_(tokens), context_(&context), steps_(&steps) {}

    // `tokens` starts with the math function, and has nothing after it.
    PartResult parse() noexcept { return read_operand(); }

  private:
    // The deepest nesting of functions and parentheses, so that the parser
    // stays inside a small stack.
    static constexpr int max_depth = 32;
    // More steps than a formula can have, because the constants of a function
    // become one. The limit keeps the time for a very long value small.
    static constexpr std::size_t max_parse_steps = 2 * LengthFormulas::max_steps;

    [[nodiscard]] bool at_end() const noexcept {
        return index_ >= tokens_.size() || tokens_[index_].type == TokenType::close_paren;
    }

    // Gives true when there is white space.
    bool skip_space() noexcept {
        const std::size_t start = index_;
        while (index_ < tokens_.size() && tokens_[index_].type == TokenType::whitespace) {
            ++index_;
        }
        return index_ != start;
    }

    // Skips a ')'. A function that the text does not close ends with the
    // tokens.
    bool close() noexcept {
        skip_space();
        if (!at_end()) {
            return false;
        }
        ++index_;
        return true;
    }

    static FormulaUnit unit_of(const MathType& type) noexcept {
        if (type.is_angle()) {
            return FormulaUnit::angle;
        }
        if (type.is_time()) {
            return FormulaUnit::time;
        }
        if (type.is_percent()) {
            return FormulaUnit::percent;
        }
        return type.is_length() ? FormulaUnit::length : FormulaUnit::number;
    }

    static FormulaStep constant_step(const Part& part) noexcept {
        return FormulaStep{
            .kind = Kind::constant,
            .unit = unit_of(part.type),
            .value = part.fixed,
            .percent = part.percent,
        };
    }

    [[nodiscard]] std::expected<void, ValueResult> push(const FormulaStep& step) noexcept {
        if (steps_->size() == max_parse_steps) {
            return std::unexpected(ValueResult::invalid);
        }
        if (!steps_->push_back(step)) {
            return std::unexpected(ValueResult::out_of_memory);
        }
        return {};
    }

    // Gives `part`, which is not open, one constant step in place of the
    // steps from its first one.
    PartResult folded(Part part) noexcept {
        steps_->truncate(part.first_step);
        if (const auto pushed = push(constant_step(part)); !pushed) {
            return std::unexpected(pushed.error());
        }
        return part;
    }

    // Gives `part` the last step `step`.
    PartResult opened(Part part, const FormulaStep& step) noexcept {
        part.open = true;
        part.fixed = 0.0;
        part.percent = 0.0;
        if (const auto pushed = push(step); !pushed) {
            return std::unexpected(pushed.error());
        }
        return part;
    }

    void remove_step(std::size_t index) noexcept {
        const std::span<FormulaStep> steps = steps_->span().subspan(index);
        std::ranges::copy(steps.subspan(1), steps.begin());
        steps_->truncate(steps_->size() - 1);
    }

    PartResult constant(MathType type, double fixed, double percent) noexcept {
        return folded(Part{
            .type = type,
            .fixed = fixed,
            .percent = percent,
            .open = false,
            .first_step = steps_->size(),
        });
    }

    // The keywords of CSS Values 4, section 10.7.
    PartResult read_keyword(std::string_view word) noexcept {
        // NOLINTBEGIN(modernize-use-std-numbers): <numbers> is not one of the
        // headers that the core can use.
        constexpr std::array<std::pair<std::string_view, double>, 5> keywords = {
            {
                {"e", 2.718281828459045},
                {"pi", 3.141592653589793},
                {"infinity", std::numeric_limits<double>::infinity()},
                {"-infinity", -std::numeric_limits<double>::infinity()},
                {"nan", std::numeric_limits<double>::quiet_NaN()},
            },
        };
        // NOLINTEND(modernize-use-std-numbers)
        for (const auto& [name, value] : keywords) {
            if (equals_ignoring_ascii_case(word, name)) {
                return constant(MathType(), value, 0.0);
            }
        }
        return std::unexpected(ValueResult::invalid);
    }

    PartResult read_dimension(const Token& token) noexcept {
        const CssUnit unit = find_unit(token.value, *context_);
        MathType type;
        switch (unit.kind) {
        case UnitKind::none:
            return std::unexpected(ValueResult::invalid);
        case UnitKind::length:
            type.length = 1;
            break;
        case UnitKind::angle:
            type.angle = 1;
            break;
        case UnitKind::time:
            type.time = 1;
            break;
        }
        return constant(type, token.number * unit.factor, 0.0);
    }

    // A number, a percentage, a dimension, a keyword, a math function or a
    // sum in parentheses.
    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    PartResult read_operand() noexcept {
        skip_space();
        if (at_end()) {
            return std::unexpected(ValueResult::invalid);
        }
        const Token& token = tokens_[index_++];
        switch (token.type) {
        case TokenType::number:
            return constant(MathType(), token.number, 0.0);
        case TokenType::percentage:
            return constant(MathType{.percent = 1}, 0.0, token.number);
        case TokenType::dimension:
            return read_dimension(token);
        case TokenType::ident:
            return read_keyword(token.value);
        case TokenType::open_paren:
        case TokenType::function:
            break;
        default:
            return std::unexpected(ValueResult::invalid);
        }
        const FunctionInfo* info =
            token.type == TokenType::function ? find_function(token.value) : nullptr;
        if ((token.type == TokenType::function && info == nullptr && !is_calc(token)) ||
            depth_ == max_depth) {
            return std::unexpected(ValueResult::invalid);
        }
        ++depth_;
        PartResult result = info == nullptr ? read_sum() : read_function(*info);
        --depth_;
        if (result && !close()) {
            return std::unexpected(ValueResult::invalid);
        }
        return result;
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    PartResult read_product() noexcept {
        PartResult product = read_operand();
        while (product) {
            const std::size_t before_space = index_;
            skip_space();
            const bool multiplies = !at_end() && is_delim(tokens_[index_], "*");
            if (!multiplies && (at_end() || !is_delim(tokens_[index_], "/"))) {
                // The white space is a part of a '+' or '-' after it.
                index_ = before_space;
                break;
            }
            ++index_;
            const PartResult operand = read_operand();
            if (!operand) {
                return operand;
            }
            product = multiplies ? multiply(*product, *operand) : divide(*product, *operand);
        }
        return product;
    }

    PartResult multiply(const Part& left, const Part& right) noexcept {
        Part result{
            .type = multiplied(left.type, right.type, 1),
            .first_step = left.first_step,
        };
        const bool left_fixed = left.is_fixed();
        if (!left_fixed && !right.is_fixed()) {
            return opened(result, FormulaStep{.kind = Kind::multiply});
        }
        const Part& factor = left_fixed ? left : right;
        const Part& other = left_fixed ? right : left;
        if (other.can_scale(factor.fixed)) {
            result.fixed = other.has_no_fixed() ? 0.0 : other.fixed * factor.fixed;
            result.percent = other.has_no_percent() ? 0.0 : other.percent * factor.fixed;
            return folded(result);
        }
        if (!factor.type.is_number()) {
            // The constant with a unit comes first, as in Chrome.
            if (!left_fixed) {
                const std::span<FormulaStep> steps = steps_->span().subspan(left.first_step);
                std::ranges::rotate(steps, steps.end() - 1);
            }
            return opened(result, FormulaStep{.kind = Kind::multiply});
        }
        remove_step(left_fixed ? left.first_step : right.first_step);
        return scaled(result, factor.fixed);
    }

    PartResult divide(const Part& left, const Part& right) noexcept {
        Part result{
            .type = multiplied(left.type, right.type, -1),
            .first_step = left.first_step,
        };
        if (right.is_fixed()) {
            if (left.can_scale(1.0 / right.fixed)) {
                result.fixed = left.has_no_fixed() ? 0.0 : left.fixed / right.fixed;
                result.percent = left.has_no_percent() ? 0.0 : left.percent / right.fixed;
                return folded(result);
            }
            if (right.type.is_number()) {
                steps_->truncate(right.first_step);
                return scaled(result, 1.0 / right.fixed);
            }
        } else if (left.is_only_percent() && right.is_only_percent()) {
            // The basis is on both sides.
            result.fixed = left.percent / right.percent;
            return folded(result);
        }
        return opened(result, FormulaStep{.kind = Kind::divide});
    }

    // Multiplies the open part at the end of the steps by a number.
    PartResult scaled(const Part& part, double factor) noexcept {
        FormulaStep& last = (*steps_)[steps_->size() - 1];
        if (last.kind == Kind::scale) {
            last.value *= factor;
            Part result = part;
            result.open = true;
            return result;
        }
        return opened(part, FormulaStep{.kind = Kind::scale, .value = factor});
    }

    // Reads the "+" or "-" between two parts of a sum, with its white space.
    // Gives 0 at the end of the sum, else 1 or -1.
    std::expected<int, ValueResult> read_sign() noexcept {
        const bool space = skip_space();
        if (at_end() || tokens_[index_].type == TokenType::comma) {
            return 0;
        }
        const bool subtracts = is_delim(tokens_[index_], "-");
        if (!space || (!subtracts && !is_delim(tokens_[index_], "+"))) {
            return std::unexpected(ValueResult::invalid);
        }
        ++index_;
        if (!skip_space()) {
            return std::unexpected(ValueResult::invalid);
        }
        return subtracts ? -1 : 1;
    }

    // Puts a step for the constant of a sum before the open part `first`:
    // the constant comes first, as in Chrome. It gets its value at the end
    // of the sum.
    std::expected<void, ValueResult> make_place_for_constant(const Part& first) noexcept {
        if (const auto pushed = push(FormulaStep()); !pushed) {
            return pushed;
        }
        const std::span<FormulaStep> steps = steps_->span().subspan(first.first_step);
        std::ranges::rotate(steps, steps.end() - 1);
        return {};
    }

    // Reads the next part of `sum` and adds it, or subtracts it when `sign`
    // is -1. Gives true for an open part, whose steps stay.
    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    std::expected<bool, ValueResult> add_part(Part& sum, int sign) noexcept {
        const PartResult part = read_product();
        if (!part) {
            return std::unexpected(part.error());
        }
        if (!unify(sum.type, part->type)) {
            return std::unexpected(ValueResult::invalid);
        }
        if (!part->open) {
            steps_->truncate(part->first_step);
            sum.fixed += sign * part->fixed;
            sum.percent += sign * part->percent;
            return false;
        }
        if (sign < 0) {
            if (const auto pushed = push(FormulaStep{.kind = Kind::negate}); !pushed) {
                return std::unexpected(pushed.error());
            }
        }
        return true;
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    PartResult read_sum() noexcept {
        const PartResult first = read_product();
        if (!first) {
            return first;
        }
        std::expected<int, ValueResult> sign = read_sign();
        if (!sign) {
            return std::unexpected(sign.error());
        }
        if (*sign == 0) {
            return first;
        }
        Part sum = *first;
        std::uint32_t open_parts = sum.open ? 1 : 0;
        bool has_constant = !sum.open;
        if (sum.open) {
            if (const auto made = make_place_for_constant(sum); !made) {
                return std::unexpected(made.error());
            }
        }
        while (*sign != 0) {
            const std::expected<bool, ValueResult> is_open = add_part(sum, *sign);
            if (!is_open) {
                return std::unexpected(is_open.error());
            }
            open_parts += *is_open ? 1U : 0U;
            has_constant = has_constant || !*is_open;
            sign = read_sign();
            if (!sign) {
                return std::unexpected(sign.error());
            }
        }
        return finish_sum(sum, open_parts, has_constant);
    }

    // Ends a sum of two or more parts, whose first step is the place of its
    // constant.
    PartResult finish_sum(const Part& sum, std::uint32_t open_parts, bool has_constant) noexcept {
        if (open_parts == 0) {
            return folded(sum);
        }
        if (has_constant) {
            (*steps_)[sum.first_step] = constant_step(sum);
            ++open_parts;
        } else {
            remove_step(sum.first_step);
        }
        return opened(sum, FormulaStep{.kind = Kind::add, .count = open_parts});
    }

    // Reads the rounding strategy of round() and its comma, when it has one.
    MathFunction read_strategy() noexcept {
        constexpr std::array<std::pair<std::string_view, MathFunction>, 4> strategies = {
            {
                {"nearest", MathFunction::round_nearest},
                {"up", MathFunction::round_up},
                {"down", MathFunction::round_down},
                {"to-zero", MathFunction::round_to_zero},
            },
        };
        const std::size_t start = index_;
        skip_space();
        if (!at_end()) {
            for (const auto& [name, function] : strategies) {
                if (is_ident(tokens_[index_], name)) {
                    ++index_;
                    skip_space();
                    if (!at_end() && tokens_[index_].type == TokenType::comma) {
                        ++index_;
                        return function;
                    }
                    break;
                }
            }
        }
        // With no comma, the keyword is not valid as an argument.
        index_ = start;
        return MathFunction::round_nearest;
    }

    // The arguments of a function: the steps of all of them are at the end
    // of the list.
    struct Arguments {
        std::size_t first_step = 0;
        std::size_t count = 0;
        MathType type{};
        bool all_fixed = true;
        bool all_only_percent = true;
        // clamp() with none for its first or last argument.
        bool no_minimum = false;
        bool no_maximum = false;
    };

    // Reads one argument, and its comma. Gives false after the last one.
    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    std::expected<bool, ValueResult> read_argument(const FunctionInfo& info, std::size_t place,
                                                   Arguments& arguments) noexcept {
        skip_space();
        const bool can_be_none = info.function == MathFunction::clamp && place != 1;
        if (can_be_none && !at_end() && is_ident(tokens_[index_], "none")) {
            (place == 0 ? arguments.no_minimum : arguments.no_maximum) = true;
            ++index_;
            skip_space();
        } else {
            const PartResult part = read_sum();
            if (!part) {
                return std::unexpected(part.error());
            }
            if (arguments.count == 0) {
                arguments.type = part->type;
            } else if (!unify(arguments.type, part->type)) {
                return std::unexpected(ValueResult::invalid);
            }
            const bool numbers = info.signature == Signature::numbers ||
                                 info.signature == Signature::numbers_to_angle;
            if (numbers && !part->type.used().is_number()) {
                return std::unexpected(ValueResult::invalid);
            }
            arguments.all_fixed = arguments.all_fixed && part->is_fixed() &&
                                  part->type.percent == 0 && !part->type.percent_is_length;
            arguments.all_only_percent = arguments.all_only_percent && part->is_only_percent() &&
                                         !context_->basis_can_be_negative;
            ++arguments.count;
        }
        if (at_end()) {
            return false;
        }
        if (tokens_[index_].type != TokenType::comma) {
            return std::unexpected(ValueResult::invalid);
        }
        ++index_;
        return true;
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_depth limits the depth.
    PartResult read_function(const FunctionInfo& info) noexcept {
        Arguments arguments{.first_step = steps_->size()};
        MathFunction function =
            info.function == MathFunction::round_nearest ? read_strategy() : info.function;
        std::size_t places = 0;
        for (bool more = true; more; ++places) {
            const std::expected<bool, ValueResult> read =
                places == info.max_arguments ? std::unexpected(ValueResult::invalid)
                                             : read_argument(info, places, arguments);
            if (!read) {
                return std::unexpected(read.error());
            }
            more = *read;
        }
        if (places < info.min_arguments) {
            return std::unexpected(ValueResult::invalid);
        }
        if (info.function == MathFunction::round_nearest && places == 1) {
            // Only a number has a default step, of 1.
            if (!arguments.type.used().is_number()) {
                return std::unexpected(ValueResult::invalid);
            }
            if (const PartResult step = constant(MathType(), 1.0, 0.0); !step) {
                return step;
            }
            ++arguments.count;
        }
        if (arguments.no_minimum) {
            // With one argument, min() gives it back.
            function = MathFunction::min;
        } else if (arguments.no_maximum) {
            function = MathFunction::max;
        }
        return apply(info.signature, function, arguments);
    }

    PartResult apply(Signature signature, MathFunction function,
                     const Arguments& arguments) noexcept {
        Part result{.type = arguments.type, .first_step = arguments.first_step};
        switch (signature) {
        case Signature::same:
            break;
        case Signature::same_to_number:
        case Signature::numbers:
            result.type = MathType();
            break;
        case Signature::same_to_angle:
        case Signature::numbers_to_angle:
            result.type = MathType{.angle = 1};
            break;
        case Signature::angle_to_number:
            if (arguments.type.used().is_number()) {
                function = of_number(function);
            } else if (!arguments.type.is_angle()) {
                return std::unexpected(ValueResult::invalid);
            }
            result.type = MathType();
            break;
        }
        if (!arguments.all_fixed && !arguments.all_only_percent) {
            return opened(result, FormulaStep{
                                      .kind = Kind::function,
                                      .function = function,
                                      .count = static_cast<std::uint32_t>(arguments.count),
                                  });
        }
        // Each argument has one constant step.
        std::array<double, any_count> storage{};
        const std::span<double> values = std::span(storage).first(arguments.count);
        for (std::size_t index = 0; index < values.size(); ++index) {
            const FormulaStep& step = (*steps_)[arguments.first_step + index];
            values[index] = arguments.all_fixed ? step.value : step.percent;
        }
        const double value = apply_math(function, values);
        if (arguments.all_fixed || signature != Signature::same) {
            result.fixed = value;
        } else {
            result.percent = value;
        }
        return folded(result);
    }

    static MathFunction of_number(MathFunction function) noexcept {
        switch (function) {
        case MathFunction::sin:
            return MathFunction::sin_of_number;
        case MathFunction::cos:
            return MathFunction::cos_of_number;
        default:
            return MathFunction::tan_of_number;
        }
    }

    std::span<const Token> tokens_;
    const ValueContext* context_;
    Array<FormulaStep>* steps_;
    std::size_t index_ = 0;
    int depth_ = 0;
};

float length_part(double value) noexcept {
    constexpr auto limit = static_cast<double>(max_length);
    return static_cast<float>(std::clamp(value, -limit, limit));
}

// The length of a formula that `steps` give.
std::expected<Length, ValueResult> formula_length(std::span<const FormulaStep> steps,
                                                  const ValueContext& context) noexcept {
    Length length{.value = 0.0F, .type = LengthType::formula};
    if (context.formulas == nullptr) {
        // A check of a value.
        if (!LengthFormulas::fits(steps)) {
            return std::unexpected(ValueResult::invalid);
        }
        return length;
    }
    const std::expected<std::uint16_t, FormulaFailure> number = context.formulas->add(steps);
    if (!number) {
        return std::unexpected(value_result(number.error()));
    }
    length.formula = *number;
    return length;
}

// The token for the result of a math function that starts at `start`.
std::expected<Token, ValueResult> result_token(const Token& start, const Part& part,
                                               std::span<const FormulaStep> steps,
                                               const ValueContext& context,
                                               Array<Length>& lengths) noexcept {
    Token token{
        .type = TokenType::number,
        .hash_is_id = false,
        .computed = true,
        .text = start.text,
        .value = {},
        .number = 0.0,
        .position = start.position,
    };
    const MathType type = part.type.used();
    // One half that is NaN makes the sum NaN.
    const bool is_zero = is_nan(part.fixed) || is_nan(part.percent);
    const double percent = is_zero ? 0.0 : part.percent;
    token.number = is_zero ? 0.0 : part.fixed;
    const bool is_zero_length = is_zero && type.is_length() && type.percent_is_length;
    if ((type.is_percent() && !part.open) || is_zero_length) {
        token.type = TokenType::percentage;
        token.number = percent;
        return token;
    }
    if (type.is_length() || type.is_percent()) {
        if (part.is_fixed() && !type.percent_is_length) {
            token.type = TokenType::dimension;
            token.value = "px";
            return token;
        }
        std::expected<Length, ValueResult> length = Length{
            .value = length_part(token.number),
            .type = LengthType::mixed,
            .percent = length_part(percent),
        };
        if (part.open) {
            length = formula_length(steps, context);
        }
        if (!length) {
            return std::unexpected(length.error());
        }
        token.type = TokenType::math_length;
        token.number = static_cast<double>(lengths.size());
        if (!lengths.push_back(*length)) {
            return std::unexpected(ValueResult::out_of_memory);
        }
        return token;
    }
    // Only a length can wait for its basis.
    if (!part.is_fixed()) {
        return std::unexpected(ValueResult::invalid);
    }
    if (type.is_angle() || type.is_time()) {
        token.type = TokenType::dimension;
        token.value = type.is_angle() ? "deg" : "s";
        return token;
    }
    if (!type.is_number()) {
        return std::unexpected(ValueResult::invalid);
    }
    return token;
}

} // namespace

bool has_math(std::span<const Token> value) noexcept {
    return std::ranges::any_of(value, is_math);
}

std::expected<MathValue, ValueResult> resolve_math(std::span<const Token> value,
                                                   const ValueContext& context,
                                                   MathScratch& scratch) noexcept {
    scratch.tokens.clear();
    scratch.lengths.clear();
    std::size_t index = 0;
    while (index < value.size()) {
        Token token = value[index];
        std::size_t end = index + 1;
        if (is_math(token)) {
            end = block_end(value, index);
            scratch.steps.clear();
            const PartResult part =
                MathParser(value.subspan(index, end - index), context, scratch.steps).parse();
            if (!part) {
                return std::unexpected(part.error());
            }
            const std::expected<Token, ValueResult> result =
                result_token(token, *part, scratch.steps.span(), context, scratch.lengths);
            if (!result) {
                return std::unexpected(result.error());
            }
            token = *result;
        }
        if (!scratch.tokens.push_back(token)) {
            return std::unexpected(ValueResult::out_of_memory);
        }
        index = end;
    }
    return MathValue{.tokens = scratch.tokens.span(), .lengths = scratch.lengths.span()};
}

} // namespace rakit::ui
