#include "core/expression.hpp"

#include "core/array.hpp"
#include "core/decimal.hpp"
#include "core/diagnostics.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

// The deepest expression: the number of levels of parentheses, ! and calls,
// and the depth of the tree of operators. It keeps the stack of the parser
// and of the evaluation small.
constexpr std::uint32_t max_depth = 32;
constexpr std::size_t max_arguments = max_call_arguments;

} // namespace

rkui_value number_value(double number) noexcept {
    return rkui_value{
        .type = RKUI_VALUE_NUMBER,
        .boolean = 0,
        .number = number,
        .string = nullptr,
        .string_length = 0,
    };
}

rkui_value boolean_value(bool boolean) noexcept {
    return rkui_value{
        .type = RKUI_VALUE_BOOLEAN,
        .boolean = boolean ? 1U : 0U,
        .number = 0.0,
        .string = nullptr,
        .string_length = 0,
    };
}

rkui_value string_value(std::string_view text) noexcept {
    return rkui_value{
        .type = RKUI_VALUE_STRING,
        .boolean = 0,
        .number = 0.0,
        // NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage): the length goes with it.
        .string = text.data(),
        .string_length = text.size(),
    };
}

bool is_truthy(const rkui_value& value) noexcept {
    switch (value.type) {
    case RKUI_VALUE_NUMBER:
        // Both comparisons are false for NaN, so NaN is false too.
        return value.number < 0.0 || value.number > 0.0;
    case RKUI_VALUE_STRING:
        return value.string_length != 0;
    default:
        return value.boolean != 0;
    }
}

std::string_view message_of(ExpressionSyntaxError error) noexcept {
    switch (error) {
    case ExpressionSyntaxError::no_value:
        return "expected a value: a name, a number, a text in quotes, true, false or '('";
    case ExpressionSyntaxError::no_end_paren:
        return "expected ')'";
    case ExpressionSyntaxError::no_comma:
        return "expected ',' or ')' after an argument";
    case ExpressionSyntaxError::text_after_expression:
        return "expected an operator or the end";
    case ExpressionSyntaxError::no_end_quote:
        return "the text has no end quote";
    case ExpressionSyntaxError::escape:
        return "a text cannot have a backslash: use the other quote for a quote in the text";
    case ExpressionSyntaxError::single_equals:
        return "use '==' to compare";
    case ExpressionSyntaxError::single_ampersand:
        return "use '&&' for and";
    case ExpressionSyntaxError::single_bar:
        return "use '||' for or";
    case ExpressionSyntaxError::too_deep:
        return "the expression is nested too deep";
    case ExpressionSyntaxError::too_many_arguments:
        return "a call can have at most 32 arguments";
    case ExpressionSyntaxError::out_of_memory:
        return "out of memory";
    }
    return {};
}

// Reads one expression, from the operator with the lowest priority (||) to
// the values. Each level adds its nodes after the nodes of its operands.
class Expressions::Parser {
  public:
    Parser(Expressions& list, std::string_view text, SourcePosition start,
           bool exact_positions) noexcept
        : list_(&list), cursor_(text, start), start_(start), exact_positions_(exact_positions) {}

    std::expected<std::uint32_t, ExpressionSyntax> parse() noexcept {
        const std::expected<std::uint32_t, ExpressionSyntax> root = parse_or();
        if (!root) {
            return root;
        }
        skip_white_space();
        if (!cursor_.at_end()) {
            return fail(ExpressionSyntaxError::text_after_expression);
        }
        return root;
    }

  private:
    using Result = std::expected<std::uint32_t, ExpressionSyntax>;

    [[nodiscard]] SourcePosition position() const noexcept {
        return exact_positions_ ? cursor_.position() : start_;
    }

    [[nodiscard]] std::unexpected<ExpressionSyntax>
    fail(ExpressionSyntaxError error) const noexcept {
        return fail_at(error, position());
    }

    [[nodiscard]] static std::unexpected<ExpressionSyntax> fail_at(ExpressionSyntaxError error,
                                                                   SourcePosition place) noexcept {
        return std::unexpected(ExpressionSyntax{.error = error, .position = place});
    }

    void skip_white_space() noexcept {
        while (is_white_space(cursor_.peek())) {
            cursor_.advance();
        }
    }

    // Adds a node. Gives too_deep when the tree gets deeper than max_depth.
    Result add(Node node) noexcept {
        std::uint32_t depth = 0;
        if (node.kind == Kind::call) {
            for (std::uint32_t index = 0; index < node.second; ++index) {
                depth = std::max<std::uint32_t>(
                    depth, list_->nodes_[list_->arguments_[node.first + index]].depth);
            }
        } else {
            for (const std::uint32_t operand : {node.first, node.second}) {
                if (operand != no_operand) {
                    depth = std::max<std::uint32_t>(depth, list_->nodes_[operand].depth);
                }
            }
        }
        ++depth;
        if (depth > max_depth) {
            return fail_at(ExpressionSyntaxError::too_deep, node.position);
        }
        node.depth = static_cast<std::uint8_t>(depth);
        if (!list_->nodes_.push_back(node)) {
            return fail_at(ExpressionSyntaxError::out_of_memory, node.position);
        }
        return static_cast<std::uint32_t>(list_->nodes_.size() - 1);
    }

    [[nodiscard]] Node make(Kind kind, SourcePosition place, std::uint32_t first = no_operand,
                            std::uint32_t second = no_operand) const noexcept {
        return Node{
            .kind = kind,
            .boolean = false,
            .number = 0.0,
            .text = {},
            .first = first,
            .second = second,
            .depth = 0,
            .has_call = kind == Kind::call ||
                        (first != no_operand && list_->nodes_[first].has_call) ||
                        (second != no_operand && list_->nodes_[second].has_call),
            .position = place,
        };
    }

    // NOLINTBEGIN(misc-no-recursion): enter() and add() limit the depth to max_depth.
    Result parse_or() noexcept {
        Result left = parse_and();
        while (left) {
            skip_white_space();
            const SourcePosition place = position();
            if (!cursor_.consume("||")) {
                if (cursor_.peek() == '|') {
                    return fail(ExpressionSyntaxError::single_bar);
                }
                break;
            }
            const Result right = parse_and();
            if (!right) {
                return right;
            }
            left = add(make(Kind::logical_or, place, *left, *right));
        }
        return left;
    }

    Result parse_and() noexcept {
        Result left = parse_equality();
        while (left) {
            skip_white_space();
            const SourcePosition place = position();
            if (!cursor_.consume("&&")) {
                if (cursor_.peek() == '&') {
                    return fail(ExpressionSyntaxError::single_ampersand);
                }
                break;
            }
            const Result right = parse_equality();
            if (!right) {
                return right;
            }
            left = add(make(Kind::logical_and, place, *left, *right));
        }
        return left;
    }

    Result parse_equality() noexcept {
        Result left = parse_relation();
        while (left) {
            skip_white_space();
            const SourcePosition place = position();
            Kind kind = Kind::equal;
            if (cursor_.consume("==")) {
                kind = Kind::equal;
            } else if (cursor_.consume("!=")) {
                kind = Kind::not_equal;
            } else if (cursor_.peek() == '=') {
                return fail(ExpressionSyntaxError::single_equals);
            } else {
                break;
            }
            const Result right = parse_relation();
            if (!right) {
                return right;
            }
            left = add(make(kind, place, *left, *right));
        }
        return left;
    }

    Result parse_relation() noexcept {
        Result left = parse_unary();
        while (left) {
            skip_white_space();
            const SourcePosition place = position();
            Kind kind = Kind::less;
            if (cursor_.consume("<=")) {
                kind = Kind::less_equal;
            } else if (cursor_.consume(">=")) {
                kind = Kind::greater_equal;
            } else if (cursor_.consume("<")) {
                kind = Kind::less;
            } else if (cursor_.consume(">")) {
                kind = Kind::greater;
            } else {
                break;
            }
            const Result right = parse_unary();
            if (!right) {
                return right;
            }
            left = add(make(kind, place, *left, *right));
        }
        return left;
    }

    // Counts one more level of !, parentheses or a call. Gives too_deep at
    // the place of the level that is too deep.
    std::expected<void, ExpressionSyntax> enter() noexcept {
        if (++nesting_ >= max_depth) {
            return fail(ExpressionSyntaxError::too_deep);
        }
        return {};
    }

    Result parse_unary() noexcept {
        skip_white_space();
        if (cursor_.peek() == '!') {
            const SourcePosition place = position();
            if (const std::expected<void, ExpressionSyntax> entered = enter(); !entered) {
                return std::unexpected(entered.error());
            }
            cursor_.advance();
            const Result operand = parse_unary();
            --nesting_;
            if (!operand) {
                return operand;
            }
            return add(make(Kind::logical_not, place, *operand));
        }
        return parse_value();
    }

    Result parse_value() noexcept {
        skip_white_space();
        const char first = cursor_.peek();
        if (first == '(') {
            if (const std::expected<void, ExpressionSyntax> entered = enter(); !entered) {
                return std::unexpected(entered.error());
            }
            cursor_.advance();
            const Result inner = parse_or();
            --nesting_;
            if (!inner) {
                return inner;
            }
            skip_white_space();
            if (!cursor_.consume(")")) {
                return fail(ExpressionSyntaxError::no_end_paren);
            }
            return inner;
        }
        if (first == '\'' || first == '"') {
            return parse_string(first);
        }
        if (starts_expression_name(first)) {
            return parse_name();
        }
        return parse_number();
    }

    // Reads a text in quotes. With no end quote, the error is at the start
    // quote.
    Result parse_string(char quote) noexcept {
        const SourcePosition place = position();
        const std::string_view rest = cursor_.rest().substr(1);
        const std::size_t end = rest.find(quote);
        const std::size_t backslash = rest.substr(0, end).find('\\');
        if (backslash != std::string_view::npos) {
            cursor_.advance(backslash + 1);
            return fail(ExpressionSyntaxError::escape);
        }
        if (end == std::string_view::npos) {
            return fail(ExpressionSyntaxError::no_end_quote);
        }
        cursor_.advance(end + 2);
        Node node = make(Kind::string, place);
        node.text = rest.substr(0, end);
        return add(node);
    }

    // Reads a name with dots between its parts, true, false or a call.
    Result parse_name() noexcept {
        const SourcePosition place = position();
        const std::string_view rest = cursor_.rest();
        std::size_t length = 0;
        while (true) {
            if (length >= rest.size() || !starts_expression_name(rest[length])) {
                return fail_at(ExpressionSyntaxError::no_value, place);
            }
            while (length < rest.size() && continues_expression_name(rest[length])) {
                ++length;
            }
            if (length >= rest.size() || rest[length] != '.') {
                break;
            }
            ++length;
        }
        const std::string_view name = rest.substr(0, length);
        cursor_.advance(length);
        if (name == "true" || name == "false") {
            Node node = make(Kind::boolean, place);
            node.boolean = name == "true";
            return add(node);
        }
        skip_white_space();
        if (cursor_.peek() == '(') {
            return parse_call(name, place);
        }
        Node node = make(Kind::name, place);
        node.text = name;
        return add(node);
    }

    Result parse_call(std::string_view name, SourcePosition place) noexcept {
        if (const std::expected<void, ExpressionSyntax> entered = enter(); !entered) {
            return std::unexpected(entered.error());
        }
        cursor_.advance();
        std::array<std::uint32_t, max_arguments> arguments{};
        std::size_t count = 0;
        skip_white_space();
        if (!cursor_.consume(")")) {
            while (true) {
                skip_white_space();
                if (count == max_arguments) {
                    return fail(ExpressionSyntaxError::too_many_arguments);
                }
                const Result argument = parse_or();
                if (!argument) {
                    return argument;
                }
                arguments.at(count) = *argument;
                ++count;
                skip_white_space();
                if (cursor_.consume(")")) {
                    break;
                }
                if (!cursor_.consume(",")) {
                    return fail(ExpressionSyntaxError::no_comma);
                }
            }
        }
        --nesting_;
        const auto first = static_cast<std::uint32_t>(list_->arguments_.size());
        if (!list_->arguments_.append(std::span<const std::uint32_t>(arguments.data(), count))) {
            return fail_at(ExpressionSyntaxError::out_of_memory, place);
        }
        Node node = make(Kind::call, place);
        node.text = name;
        node.first = first;
        node.second = static_cast<std::uint32_t>(count);
        return add(node);
    }

    // NOLINTEND(misc-no-recursion)

    // Reads a number as JavaScript writes it in decimal: a sign, digits
    // with a point, and an exponent. It gives the nearest double.
    Result parse_number() noexcept {
        const SourcePosition place = position();
        const SourceCursor start = cursor_;
        double sign = 1.0;
        if (cursor_.peek() == '-' || cursor_.peek() == '+') {
            sign = cursor_.peek() == '-' ? -1.0 : 1.0;
            cursor_.advance();
        }
        const std::string_view digits = cursor_.rest();
        bool any_digit = false;
        const auto skip_digits = [&] noexcept {
            while (is_ascii_digit(cursor_.peek())) {
                any_digit = true;
                cursor_.advance();
            }
        };
        skip_digits();
        if (cursor_.peek() == '.') {
            cursor_.advance();
            skip_digits();
        }
        bool valid = any_digit;
        if (valid && (cursor_.peek() == 'e' || cursor_.peek() == 'E')) {
            cursor_.advance();
            if (cursor_.peek() == '-' || cursor_.peek() == '+') {
                cursor_.advance();
            }
            valid = is_ascii_digit(cursor_.peek());
            skip_digits();
        }
        if (!valid || continues_expression_name(cursor_.peek())) {
            cursor_ = start;
            return fail_at(ExpressionSyntaxError::no_value, place);
        }
        Node node = make(Kind::number, place);
        node.number =
            sign * decimal_to_double(digits.substr(0, digits.size() - cursor_.rest().size()));
        return add(node);
    }

    static constexpr std::uint32_t no_operand = 0xFFFFFFFFU;

    Expressions* list_;
    SourceCursor cursor_;
    SourcePosition start_;
    bool exact_positions_;
    std::uint32_t nesting_ = 0;
};

std::expected<ExpressionIndex, ExpressionSyntax>
Expressions::parse(std::string_view text, SourcePosition start, bool exact_positions) noexcept {
    Parser parser(*this, text, start, exact_positions);
    return parser.parse();
}

std::expected<std::size_t, EvaluationError>
Expressions::evaluate_arguments(ExpressionIndex call, const ExpressionScope& scope,
                                std::span<rkui_value> out) const noexcept {
    const Node& node = nodes_[call];
    for (std::uint32_t argument = 0; argument < node.second && argument < out.size(); ++argument) {
        const std::expected<rkui_value, EvaluationError> value =
            evaluate_node(arguments_[node.first + argument], scope);
        if (!value) {
            return std::unexpected(value.error());
        }
        out[argument] = *value;
    }
    return node.second;
}

bool Expressions::has_call(ExpressionIndex expression) const noexcept {
    return nodes_[expression].has_call;
}

std::expected<rkui_value, EvaluationError>
Expressions::evaluate(ExpressionIndex expression, const ExpressionScope& scope) const noexcept {
    return evaluate_node(expression, scope);
}

bool same_value(const rkui_value& left, const rkui_value& right) noexcept {
    if (left.type != right.type) {
        return false;
    }
    switch (left.type) {
    case RKUI_VALUE_NUMBER:
        return left.number == right.number;
    case RKUI_VALUE_STRING:
        return string_of(left) == string_of(right);
    default:
        return left.boolean == right.boolean;
    }
}

rkui_value Expressions::compare(const Node& node, const rkui_value& left_value,
                                const rkui_value& right_value,
                                const ExpressionScope& scope) noexcept {
    if (node.kind == Kind::equal || node.kind == Kind::not_equal) {
        return boolean_value(same_value(left_value, right_value) == (node.kind == Kind::equal));
    }
    if (left_value.type != RKUI_VALUE_NUMBER || right_value.type != RKUI_VALUE_NUMBER) {
        constexpr std::array<std::string_view, 4> operators = {"<", "<=", ">", ">="};
        const EvaluationError error{
            .kind = EvaluationErrorKind::not_a_number,
            .name = operators.at(static_cast<std::size_t>(node.kind) -
                                 static_cast<std::size_t>(Kind::less)),
            .position = node.position,
        };
        if (scope.report != nullptr) {
            scope.report(scope.user_data, error);
        }
        return boolean_value(false);
    }
    switch (node.kind) {
    case Kind::less:
        return boolean_value(left_value.number < right_value.number);
    case Kind::less_equal:
        return boolean_value(left_value.number <= right_value.number);
    case Kind::greater:
        return boolean_value(left_value.number > right_value.number);
    default:
        return boolean_value(left_value.number >= right_value.number);
    }
}

// NOLINTBEGIN(misc-no-recursion): the parser limits the tree depth to max_depth.
std::expected<rkui_value, EvaluationError>
Expressions::evaluate_node(std::uint32_t index, const ExpressionScope& scope) const noexcept {
    const Node& node = nodes_[index];
    switch (node.kind) {
    case Kind::number:
        return number_value(node.number);
    case Kind::string:
        return string_value(node.text);
    case Kind::boolean:
        return boolean_value(node.boolean);
    case Kind::name: {
        const std::expected<rkui_value, NotFound> found = scope.find(scope.user_data, node.text);
        if (!found) {
            return std::unexpected(EvaluationError{
                .kind = EvaluationErrorKind::unknown_value,
                .name = node.text,
                .position = node.position,
            });
        }
        return *found;
    }
    case Kind::call: {
        std::array<rkui_value, max_arguments> arguments{};
        for (std::uint32_t argument = 0; argument < node.second; ++argument) {
            const std::expected<rkui_value, EvaluationError> value =
                evaluate_node(arguments_[node.first + argument], scope);
            if (!value) {
                return value;
            }
            arguments.at(argument) = *value;
        }
        const std::expected<rkui_value, NotFound> result =
            scope.call(scope.user_data, node.text,
                       std::span<const rkui_value>(arguments.data(), node.second), node.position);
        if (!result) {
            return std::unexpected(EvaluationError{
                .kind = EvaluationErrorKind::unknown_function,
                .name = node.text,
                .position = node.position,
            });
        }
        return *result;
    }
    case Kind::logical_not: {
        const std::expected<rkui_value, EvaluationError> operand = evaluate_node(node.first, scope);
        if (!operand) {
            return operand;
        }
        return boolean_value(!is_truthy(*operand));
    }
    case Kind::logical_and:
    case Kind::logical_or: {
        const std::expected<rkui_value, EvaluationError> left = evaluate_node(node.first, scope);
        if (!left) {
            return left;
        }
        // The left side decides when it is false for && or true for ||.
        if (is_truthy(*left) == (node.kind == Kind::logical_or)) {
            return boolean_value(node.kind == Kind::logical_or);
        }
        const std::expected<rkui_value, EvaluationError> right = evaluate_node(node.second, scope);
        if (!right) {
            return right;
        }
        return boolean_value(is_truthy(*right));
    }
    default:
        break;
    }
    const std::expected<rkui_value, EvaluationError> left = evaluate_node(node.first, scope);
    if (!left) {
        return left;
    }
    const std::expected<rkui_value, EvaluationError> right = evaluate_node(node.second, scope);
    if (!right) {
        return right;
    }
    return compare(node, *left, *right, scope);
}

// NOLINTEND(misc-no-recursion)

} // namespace rakit::ui
