#include "core/event_handlers.hpp"

#include "core/array.hpp"
#include "core/decimal.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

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
    // The host had no memory for an argument.
    out_of_memory,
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
    case SyntaxError::out_of_memory:
        return "out of memory";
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

  private:
    void skip_white_space() noexcept {
        while (is_white_space(cursor_.peek())) {
            cursor_.advance();
        }
    }

    std::expected<void, SyntaxError> add(const rkui_value& value) noexcept {
        if (!arguments_->push_back(value)) {
            return std::unexpected(SyntaxError::out_of_memory);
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
    // with a point, and an exponent. It gives the nearest double, as
    // JavaScript does.
    std::expected<void, SyntaxError> read_number() noexcept {
        double sign = 1.0;
        if (cursor_.peek() == '-' || cursor_.peek() == '+') {
            sign = cursor_.peek() == '-' ? -1.0 : 1.0;
            cursor_.advance();
        }
        const std::string_view start = cursor_.rest();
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
        if (!any_digit) {
            return std::unexpected(SyntaxError::no_argument);
        }
        if (cursor_.peek() == 'e' || cursor_.peek() == 'E') {
            cursor_.advance();
            if (cursor_.peek() == '-' || cursor_.peek() == '+') {
                cursor_.advance();
            }
            if (!is_ascii_digit(cursor_.peek())) {
                return std::unexpected(SyntaxError::no_argument);
            }
            skip_digits();
        }
        if (continues_name(cursor_.peek())) {
            return std::unexpected(SyntaxError::no_argument);
        }
        const std::string_view text = start.substr(0, start.size() - cursor_.rest().size());
        return add(number_value(sign * decimal_to_double(text)));
    }

    SourceCursor cursor_;
    SourcePosition start_;
    bool exact_positions_;
    Array<rkui_value>* arguments_;
};

// Reads the handler attribute of `node` for `event` into `calls` and
// `arguments`. An attribute that is not a valid call, or a data-on-click on
// html or body, gives a warning and no call. Gives Error::out_of_memory when
// the host has no memory.
std::expected<void, Error> read_handler(const Dom& dom, NodeIndex index, HandlerEvent event,
                                        Array<HandlerCall>& calls, Array<rkui_value>& arguments,
                                        const DiagnosticSink& diagnostics) noexcept {
    const Node& node = dom.nodes()[index];
    const std::string_view attribute_name =
        event == HandlerEvent::click ? "data-on-click" : "data-on-back";
    const Attribute* attribute = dom.find_attribute(node, attribute_name);
    if (attribute == nullptr) {
        return {};
    }
    // The UI does not use a pointer over html or body (see
    // rkui_pointer_move), so a click there must not run a function too.
    if (event == HandlerEvent::click && Dom::is_html_or_body(node)) {
        diagnostics.report(Severity::warning, attribute->value_position,
                           "data-on-click on html or body has no effect: the UI does not use "
                           "the pointer there, so put it on an element that covers the screen");
        return {};
    }
    const auto first_argument = static_cast<std::uint32_t>(arguments.size());
    CallParser parser(attribute->value, attribute->value_position, attribute->value_is_source_text,
                      arguments);
    const std::expected<std::string_view, SyntaxError> name = parser.parse();
    if (!name && name.error() == SyntaxError::out_of_memory) {
        return std::unexpected(Error::out_of_memory);
    }
    if (!name) {
        arguments.truncate(first_argument);
        diagnostics.report(Severity::warning, parser.position(),
                           MessageBuilder()
                               .append("the ")
                               .append(attribute_name)
                               .append(" value is not valid: ")
                               .append(message_of(name.error()))
                               .view());
        return {};
    }
    return calls.push_back(HandlerCall{
        .node = index,
        .event = event,
        .name = *name,
        .first_argument = first_argument,
        .argument_count = static_cast<std::uint32_t>(arguments.size()) - first_argument,
        .position = attribute->value_position,
    });
}

} // namespace

std::expected<EventHandlers, Error>
EventHandlers::create(const Dom& dom, const HostAllocator& allocator,
                      const DiagnosticSink& diagnostics) noexcept {
    Array<HandlerCall> calls(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    Array<rkui_value> arguments(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (nodes[index].kind != NodeKind::element) {
            continue;
        }
        constexpr std::array<HandlerEvent, 2> events{HandlerEvent::click, HandlerEvent::back};
        for (const HandlerEvent event : events) {
            if (const std::expected<void, Error> read =
                    read_handler(dom, index, event, calls, arguments, diagnostics);
                !read) {
                return std::unexpected(read.error());
            }
        }
    }
    return EventHandlers(std::move(calls), std::move(arguments));
}

const HandlerCall* EventHandlers::find(NodeIndex node, HandlerEvent event) const noexcept {
    const std::span<const HandlerCall> calls = calls_.span();
    for (auto found = std::ranges::lower_bound(calls, node, {}, &HandlerCall::node);
         found != calls.end() && found->node == node; ++found) {
        if (found->event == event) {
            return &*found;
        }
    }
    return nullptr;
}

} // namespace rakit::ui
