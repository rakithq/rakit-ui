#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

// A value of an expression has the C API type, so that the arguments of a
// host function need no copy. A string points into the text of the
// expression or into memory of the scope.
rkui_value number_value(double number) noexcept;
rkui_value boolean_value(bool boolean) noexcept;
rkui_value string_value(std::string_view text) noexcept;

// The text of a string value.
inline std::string_view string_of(const rkui_value& value) noexcept {
    return {value.string, value.string_length};
}

// True for a value that JavaScript takes as true: false, 0, NaN and an empty
// string are false.
bool is_truthy(const rkui_value& value) noexcept;

// True when two values have the same type and value, and for text the same
// bytes. NaN is not the same as NaN.
bool same_value(const rkui_value& left, const rkui_value& right) noexcept;

// True for a character that can start a name of an expression: an ASCII
// letter, '_' or '$', as in JavaScript.
inline bool starts_expression_name(char character) noexcept {
    return is_ascii_alpha(character) || character == '_' || character == '$';
}

// True for a character that can come after the first one in a name.
inline bool continues_expression_name(char character) noexcept {
    return starts_expression_name(character) || is_ascii_digit(character);
}

// The most arguments of a call.
constexpr std::size_t max_call_arguments = 32;

// The index of an expression in an Expressions list.
using ExpressionIndex = std::uint32_t;

// Why an expression text is not valid.
enum class ExpressionSyntaxError : std::uint8_t {
    no_value,
    no_end_paren,
    no_comma,
    text_after_expression,
    no_end_quote,
    escape,
    single_equals,
    single_ampersand,
    single_bar,
    too_deep,
    too_many_arguments,
    // The host had no memory for the expression.
    out_of_memory,
};

// The message of a syntax error, in English.
std::string_view message_of(ExpressionSyntaxError error) noexcept;

struct ExpressionSyntax {
    ExpressionSyntaxError error;
    // The place of the error, or the start of the text when the text is not
    // the same as the source.
    SourcePosition position;
};

// Why the scope has no value for a name or a call.
enum class NotFound : std::uint8_t {
    not_found,
};

// Why an evaluation failed, or what it reported.
enum class EvaluationErrorKind : std::uint8_t {
    unknown_value,
    unknown_function,
    // <, <=, > or >= with a value that is not a number. The comparison
    // gives false, and the evaluation goes on.
    not_a_number,
};

struct EvaluationError {
    EvaluationErrorKind kind;
    // The name of the value or the function, or the operator.
    std::string_view name;
    SourcePosition position;
};

// What an expression reads: values and host functions by name.
struct ExpressionScope {
    using FindFunction = std::expected<rkui_value, NotFound> (*)(void* user_data,
                                                                 std::string_view name) noexcept;
    using CallFunction = std::expected<rkui_value, NotFound> (*)(
        void* user_data, std::string_view name, std::span<const rkui_value> arguments,
        SourcePosition position) noexcept;

    using ReportFunction = void (*)(void* user_data, const EvaluationError& error) noexcept;

    void* user_data;
    FindFunction find;
    CallFunction call;
    // Gets an error after which the evaluation goes on, such as a
    // comparison of a value that is not a number, which gives false.
    ReportFunction report;
};

// The parsed expressions of a document, such as the values of data-if
// attributes and the text in {{ }}.
class Expressions {
  public:
    Expressions(const HostAllocator& allocator, rkui_memory_tag tag) noexcept
        : nodes_(allocator, tag), arguments_(allocator, tag) {}

    // Parses `text`, which starts at `start` in its file. When
    // `exact_positions` is false (the text is not the same as the source),
    // each position is `start`. The views of the expression point into
    // `text`, so it must stay as long as this list.
    std::expected<ExpressionIndex, ExpressionSyntax>
    parse(std::string_view text, SourcePosition start, bool exact_positions) noexcept;

    // Gives the value of an expression, or the first error.
    [[nodiscard]] std::expected<rkui_value, EvaluationError>
    evaluate(ExpressionIndex expression, const ExpressionScope& scope) const noexcept;

    // The name of the function when the expression is a call, else an empty
    // view.
    [[nodiscard]] std::string_view call_name(ExpressionIndex expression) const noexcept {
        return nodes_[expression].kind == Kind::call ? nodes_[expression].text : std::string_view();
    }

    // The name when the expression is only the name of a value, else an
    // empty view.
    [[nodiscard]] std::string_view value_name(ExpressionIndex expression) const noexcept {
        return nodes_[expression].kind == Kind::name ? nodes_[expression].text : std::string_view();
    }

    // Gives the values of the arguments of a call expression into `out`,
    // which has room for 32 values, and gives their number.
    [[nodiscard]] std::expected<std::size_t, EvaluationError>
    evaluate_arguments(ExpressionIndex call, const ExpressionScope& scope,
                       std::span<rkui_value> out) const noexcept;

    // True when the expression calls a host function.
    [[nodiscard]] bool has_call(ExpressionIndex expression) const noexcept;

  private:
    enum class Kind : std::uint8_t {
        number,
        string,
        boolean,
        name,
        call,
        logical_not,
        logical_and,
        logical_or,
        equal,
        not_equal,
        less,
        less_equal,
        greater,
        greater_equal,
    };

    // One part of an expression. The operands of an operator and the
    // arguments of a call come before it in the list.
    struct Node {
        Kind kind;
        bool boolean;
        double number;
        // The text of a string or the name of a value or a function.
        std::string_view text;
        // The operand nodes, or for a call the place of its first argument
        // in arguments_ and the number of arguments.
        std::uint32_t first;
        std::uint32_t second;
        // The depth of the tree under this node, with this node.
        std::uint8_t depth;
        bool has_call;
        SourcePosition position;
    };

    class Parser;

    [[nodiscard]] std::expected<rkui_value, EvaluationError>
    evaluate_node(std::uint32_t index, const ExpressionScope& scope) const noexcept;
    // The value of a comparison of two values. <, <=, > and >= with a value
    // that is not a number report an error and give false.
    [[nodiscard]] static rkui_value compare(const Node& node, const rkui_value& left_value,
                                            const rkui_value& right_value,
                                            const ExpressionScope& scope) noexcept;

    Array<Node> nodes_;
    // The argument lists of the calls: node indices.
    Array<std::uint32_t> arguments_;
};

} // namespace rakit::ui
