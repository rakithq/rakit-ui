#include "core/event_handlers.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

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

// A text value that points into `text`, with its length.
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

bool starts_name(char character) noexcept {
    return is_ascii_alpha(character) || character == '_' || character == '$';
}

bool continues_name(char character) noexcept {
    return starts_name(character) || is_ascii_digit(character);
}

// Why an attribute value is not a valid call.
enum class SyntaxError : std::uint8_t {
    no_name,
    no_open_paren,
    no_argument,
    no_comma,
    text_after_call,
    no_end_quote,
    escape,
};

std::string_view message_of(SyntaxError error) noexcept {
    switch (error) {
    case SyntaxError::no_name:
        return "expected a function name, such as start(1)";
    case SyntaxError::no_open_paren:
        return "expected '(' after the function name";
    case SyntaxError::no_argument:
        return "expected a number, a text in quotes, true or false";
    case SyntaxError::no_comma:
        return "expected ',' or ')' after an argument";
    case SyntaxError::text_after_call:
        return "expected nothing after ')'";
    case SyntaxError::no_end_quote:
        return "the text has no end quote";
    case SyntaxError::escape:
        return "a text cannot have a backslash: use the other quote for a quote in the text";
    }
    return {};
}

// Reads one data-on-click value: name(argument, ...), with white space
// between the parts.
class CallParser {
  public:
    CallParser(std::string_view text, SourcePosition start, bool exact_positions,
               Array<rkui_value>& arguments) noexcept
        : cursor_(text, start), start_(start), exact_positions_(exact_positions),
          arguments_(&arguments) {}

    // Reads the call. Adds its arguments to the argument list. On a syntax
    // error, the list keeps the arguments before the error.
    std::expected<std::string_view, SyntaxError> parse() noexcept {
        skip_white_space();
        const std::string_view rest = cursor_.rest();
        std::size_t length = 0;
        if (!starts_name(cursor_.peek())) {
            return std::unexpected(SyntaxError::no_name);
        }
        while (length < rest.size() && continues_name(rest[length])) {
            ++length;
        }
        cursor_.advance(length);
        skip_white_space();
        if (!cursor_.consume("(")) {
            return std::unexpected(SyntaxError::no_open_paren);
        }
        skip_white_space();
        if (!cursor_.consume(")")) {
            while (true) {
                if (const std::expected<void, SyntaxError> read = read_argument(); !read) {
                    return std::unexpected(read.error());
                }
                skip_white_space();
                if (cursor_.consume(")")) {
                    break;
                }
                if (!cursor_.consume(",")) {
                    return std::unexpected(SyntaxError::no_comma);
                }
                skip_white_space();
            }
        }
        skip_white_space();
        if (!cursor_.at_end()) {
            return std::unexpected(SyntaxError::text_after_call);
        }
        return rest.substr(0, length);
    }

    // The place of the next character, or the start of the value when the
    // value is not the same text as the source.
    [[nodiscard]] SourcePosition position() const noexcept {
        return exact_positions_ ? cursor_.position() : start_;
    }

    // True when the parse stopped because the host has no memory.
    [[nodiscard]] bool out_of_memory() const noexcept { return out_of_memory_; }

  private:
    void skip_white_space() noexcept {
        while (is_white_space(cursor_.peek())) {
            cursor_.advance();
        }
    }

    std::expected<void, SyntaxError> add(const rkui_value& value) noexcept {
        if (!arguments_->push_back(value)) {
            out_of_memory_ = true;
            return std::unexpected(SyntaxError::no_argument);
        }
        return {};
    }

    std::expected<void, SyntaxError> read_argument() noexcept {
        const char first = cursor_.peek();
        if (first == '\'' || first == '"') {
            return read_string(first);
        }
        for (const std::string_view word : {std::string_view("true"), std::string_view("false")}) {
            const std::string_view rest = cursor_.rest();
            if (rest.starts_with(word) &&
                (rest.size() == word.size() || !continues_name(rest[word.size()]))) {
                cursor_.advance(word.size());
                return add(boolean_value(word == "true"));
            }
        }
        return read_number();
    }

    // Reads a text in quotes. With no end quote, the cursor stays at the
    // start quote.
    std::expected<void, SyntaxError> read_string(char quote) noexcept {
        const std::string_view rest = cursor_.rest().substr(1);
        const std::size_t end = rest.find(quote);
        const std::size_t backslash = rest.substr(0, end).find('\\');
        if (backslash != std::string_view::npos) {
            cursor_.advance(backslash + 1);
            return std::unexpected(SyntaxError::escape);
        }
        if (end == std::string_view::npos) {
            return std::unexpected(SyntaxError::no_end_quote);
        }
        cursor_.advance(end + 2);
        return add(string_value(rest.substr(0, end)));
    }

    // Reads a number as JavaScript writes it in decimal: a sign, digits
    // with a point, and an exponent.
    std::expected<void, SyntaxError> read_number() noexcept {
        constexpr double base = 10.0;
        double sign = 1.0;
        if (cursor_.peek() == '-' || cursor_.peek() == '+') {
            sign = cursor_.peek() == '-' ? -1.0 : 1.0;
            cursor_.advance();
        }
        double digits = 0.0;
        int scale = 0;
        bool any_digit = false;
        while (is_ascii_digit(cursor_.peek())) {
            digits = (digits * base) + (cursor_.peek() - '0');
            any_digit = true;
            cursor_.advance();
        }
        if (cursor_.peek() == '.') {
            cursor_.advance();
            while (is_ascii_digit(cursor_.peek())) {
                digits = (digits * base) + (cursor_.peek() - '0');
                --scale;
                any_digit = true;
                cursor_.advance();
            }
        }
        if (!any_digit) {
            return std::unexpected(SyntaxError::no_argument);
        }
        if (cursor_.peek() == 'e' || cursor_.peek() == 'E') {
            cursor_.advance();
            int exponent_sign = 1;
            if (cursor_.peek() == '-' || cursor_.peek() == '+') {
                exponent_sign = cursor_.peek() == '-' ? -1 : 1;
                cursor_.advance();
            }
            if (!is_ascii_digit(cursor_.peek())) {
                return std::unexpected(SyntaxError::no_argument);
            }
            // A larger exponent gives infinity or zero in any case.
            constexpr int max_exponent = 1000;
            constexpr int decimal_base = 10;
            int exponent = 0;
            while (is_ascii_digit(cursor_.peek())) {
                exponent =
                    std::min((exponent * decimal_base) + (cursor_.peek() - '0'), max_exponent);
                cursor_.advance();
            }
            scale += exponent_sign * exponent;
        }
        if (continues_name(cursor_.peek())) {
            return std::unexpected(SyntaxError::no_argument);
        }
        // Divide by an exact power of ten where possible, so that a short
        // decimal such as 0.3 gives the nearest double.
        double value = digits;
        for (int step = scale; step < 0; ++step) {
            value /= base;
        }
        for (int step = 0; step < scale; ++step) {
            value *= base;
        }
        return add(number_value(sign * value));
    }

    SourceCursor cursor_;
    SourcePosition start_;
    bool exact_positions_;
    Array<rkui_value>* arguments_;
    bool out_of_memory_ = false;
};

} // namespace

std::expected<EventHandlers, Error>
EventHandlers::create(const Dom& dom, const HostAllocator& allocator,
                      const DiagnosticSink& diagnostics) noexcept {
    Array<HandlerCall> calls(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    Array<rkui_value> arguments(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        const Attribute* attribute = nodes[index].kind == NodeKind::element
                                         ? dom.find_attribute(nodes[index], "data-on-click")
                                         : nullptr;
        if (attribute == nullptr) {
            continue;
        }
        const auto first_argument = static_cast<std::uint32_t>(arguments.size());
        CallParser parser(attribute->value, attribute->value_position,
                          attribute->value_is_source_text, arguments);
        const std::expected<std::string_view, SyntaxError> name = parser.parse();
        if (parser.out_of_memory()) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!name) {
            arguments.truncate(first_argument);
            diagnostics.report(Severity::warning, parser.position(),
                               MessageBuilder()
                                   .append("the data-on-click value is not valid: ")
                                   .append(message_of(name.error()))
                                   .view());
            continue;
        }
        if (const std::expected<void, Error> added = calls.push_back(HandlerCall{
                .node = index,
                .name = *name,
                .first_argument = first_argument,
                .argument_count = static_cast<std::uint32_t>(arguments.size()) - first_argument,
                .position = attribute->value_position,
            });
            !added) {
            return std::unexpected(added.error());
        }
    }
    return EventHandlers(std::move(calls), std::move(arguments));
}

const HandlerCall* EventHandlers::find_click(NodeIndex node) const noexcept {
    const std::span<const HandlerCall> calls = calls_.span();
    const auto found = std::ranges::lower_bound(calls, node, {}, &HandlerCall::node);
    return found != calls.end() && found->node == node ? &*found : nullptr;
}

} // namespace rakit::ui
