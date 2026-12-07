#include "core/html_parser.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "core/templates.hpp"
#include "core/utf8.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

bool is_name_char(char character) noexcept {
    return is_ascii_alpha(character) || is_ascii_digit(character) || character == '-' ||
           character == '_' || character == ':' || character == '.';
}

constexpr std::string_view reference_chars =
    "#0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr char32_t no_code_point = 0xFFFFFFFF;

// The code point of a number in a character reference, such as "65" or
// "x41", or no_code_point.
char32_t decode_number(std::string_view digits) noexcept {
    constexpr std::uint32_t decimal = 10;
    constexpr std::uint32_t hexadecimal = 16;
    std::uint32_t base = decimal;
    if (digits.starts_with('x') || digits.starts_with('X')) {
        base = hexadecimal;
        digits.remove_prefix(1);
    }
    if (digits.empty()) {
        return no_code_point;
    }
    std::uint32_t value = 0;
    for (const char character : digits) {
        if (!(base == hexadecimal ? is_hex_digit(character) : is_ascii_digit(character))) {
            return no_code_point;
        }
        value = (value * base) + hex_digit_value(character);
        if (value > max_code_point) {
            return no_code_point;
        }
    }
    // Zero and the UTF-16 surrogates are not characters.
    if (value == 0 || (value >= first_surrogate && value <= last_surrogate)) {
        return no_code_point;
    }
    return value;
}

// The code point of the part of a character reference between '&' and ';',
// or no_code_point. The library knows the names that HTML needs for markup
// characters, and the no-break space.
char32_t decode_reference(std::string_view body) noexcept {
    if (body.starts_with('#')) {
        return decode_number(body.substr(1));
    }
    struct NamedReference {
        std::string_view name;
        char32_t code_point;
    };
    constexpr char32_t no_break_space = 0xA0;
    constexpr std::array<NamedReference, 6> named = {
        NamedReference{.name = "amp", .code_point = '&'},
        NamedReference{.name = "lt", .code_point = '<'},
        NamedReference{.name = "gt", .code_point = '>'},
        NamedReference{.name = "quot", .code_point = '"'},
        NamedReference{.name = "apos", .code_point = '\''},
        NamedReference{.name = "nbsp", .code_point = no_break_space},
    };
    for (const NamedReference& reference : named) {
        if (reference.name == body) {
            return reference.code_point;
        }
    }
    return no_code_point;
}

// The elements of docs/specs/m1-main-menu.md, the elements of the frame of an
// HTML document, the sections that the user agent sheet makes block, and the
// text elements that it makes bold or italic.
bool is_known_element(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 37> known = {
        "html", "head",    "body",   "title", "meta", "link",   "div",     "span",
        "p",    "h1",      "h2",     "h3",    "h4",   "h5",     "h6",      "img",
        "br",   "button",  "label",  "ul",    "ol",   "li",     "input",   "template",
        "slot", "section", "header", "nav",   "main", "footer", "article", "aside",
        "pre",  "b",       "strong", "i",     "em",
    };
    return std::ranges::find(known, name) != known.end();
}

// The attributes that the elements of is_known_element() use. Each data-
// attribute is known: binding uses them.
bool is_known_attribute(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 25> known = {
        "id",  "class",       "style", "title",   "lang",    "tabindex", "disabled", "src",
        "alt", "type",        "value", "checked", "min",     "max",      "step",     "name",
        "for", "placeholder", "href",  "rel",     "charset", "content",  "media",    "size",
        "slot",
    };
    return name.starts_with("data-") || std::ranges::find(known, name) != known.end();
}

// An element that has no content and no end tag.
bool is_void_element(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 13> void_elements = {
        "area",  "base", "br",   "col",    "embed", "hr",  "img",
        "input", "link", "meta", "source", "track", "wbr",
    };
    return std::ranges::find(void_elements, name) != void_elements.end();
}

// The number of errors that a parse reports before it stops.
constexpr std::uint32_t max_errors = 20;

class Parser {
  public:
    Parser(std::string_view source, const HostAllocator& allocator,
           DiagnosticSink diagnostics) noexcept
        : cursor_(source), source_size_(source.size()), allocator_(allocator),
          diagnostics_(diagnostics),
          nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          attributes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          text_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          last_children_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<Dom, Error> parse() noexcept {
        // Each name, value and text in the tree is at most as long as its
        // source, so one buffer of the source size holds all of them, and it
        // never moves.
        if (const std::expected<void, Error> reserved = text_.reserve(source_size_); !reserved) {
            return std::unexpected(reserved.error());
        }
        // All text that the library keeps and puts in messages is UTF-8, so
        // the file must be UTF-8 first.
        if (const std::size_t invalid = first_invalid_utf8(cursor_.rest());
            invalid != std::string_view::npos) {
            cursor_.advance(invalid);
            return std::unexpected(stop(cursor_.position(), "the file is not valid UTF-8").error());
        }
        while (!cursor_.at_end() && !stopped()) {
            if (const std::expected<void, Error> parsed = parse_next(); !parsed) {
                // The result tells the first failure, as in the C API.
                return std::unexpected(error_count_ != 0 ? Error::parse : parsed.error());
            }
        }
        // The innermost open element is the first one that needs its end tag.
        for (NodeIndex open = open_element_; open != no_node; open = nodes_[open].parent) {
            const Node& node = nodes_[open];
            error(node.position, MessageBuilder()
                                     .append("the element '")
                                     .append(node.name_or_text)
                                     .append("' has no end tag")
                                     .view());
        }
        if (error_count_ != 0) {
            return std::unexpected(Error::parse);
        }
        if (needs_template_expansion(nodes_.span())) {
            return expand_templates(nodes_.span(), attributes_.span(), std::move(text_), allocator_,
                                    diagnostics_);
        }
        return Dom(std::move(nodes_), std::move(attributes_), std::move(text_));
    }

  private:
    std::expected<void, Error> parse_next() noexcept {
        const std::string_view rest = cursor_.rest();
        if (rest.starts_with("<!--")) {
            return skip_comment();
        }
        if (rest.starts_with("<!")) {
            return skip_doctype();
        }
        if (rest.starts_with("</")) {
            return parse_end_tag();
        }
        if (rest.starts_with('<')) {
            if (rest.size() < 2 || !is_ascii_alpha(rest[1])) {
                error(cursor_.position(),
                      "a '<' that does not start a tag must be written as '&lt;'");
                // A browser keeps the '<' as text. After an error the parse
                // gives no tree, so the '<' is only skipped.
                cursor_.advance();
                return {};
            }
            return parse_start_tag();
        }
        return parse_text();
    }

    std::expected<void, Error> skip_comment() noexcept {
        const SourcePosition position = cursor_.position();
        const std::size_t end = cursor_.rest().find("-->", 4);
        if (end == std::string_view::npos) {
            return stop(position, "the comment has no '-->'");
        }
        cursor_.advance(end + 3);
        return {};
    }

    std::expected<void, Error> skip_doctype() noexcept {
        // A browser needs this doctype for standards mode, the only mode
        // that the library follows.
        constexpr std::string_view doctype = "<!doctype html>";
        const std::string_view rest = cursor_.rest();
        if (rest.size() < doctype.size() ||
            !equals_ignoring_ascii_case(rest.substr(0, doctype.size()), doctype)) {
            error(cursor_.position(),
                  "unknown markup: only '<!--' and '<!DOCTYPE html>' can start with '<!'");
            // A browser makes a comment of it, up to the next '>'.
            skip_past('>');
            return {};
        }
        cursor_.advance(doctype.size());
        return {};
    }

    std::expected<void, Error> parse_text() noexcept {
        const SourcePosition position = cursor_.position();
        const std::size_t start = text_.size();
        while (!cursor_.at_end() && cursor_.peek() != '<') {
            store_text_char();
        }
        const std::expected<NodeIndex, Error> node = add_node(
            NodeKind::text, std::string_view(text_.data() + start, text_.size() - start), position);
        if (!node) {
            return std::unexpected(node.error());
        }
        return {};
    }

    std::expected<void, Error> parse_start_tag() noexcept {
        const SourcePosition position = cursor_.position();
        cursor_.advance(); // '<'
        const std::string_view name = read_name();
        if (name == "script") {
            constexpr std::string_view message =
                "the element 'script' is not supported: Rakit UI runs no scripts";
            // As in a browser, the content of a script is not markup.
            const std::size_t end = find_script_end_tag();
            if (end == std::string_view::npos) {
                return stop(position, message);
            }
            error(position, message);
            cursor_.advance(end);
            skip_past('>');
            return {};
        }
        // The expansion of templates warns for a custom tag with no
        // template.
        if (!is_known_element(name) && !is_custom_element_name(name)) {
            warning(position,
                    MessageBuilder().append("unknown element '").append(name).append("'").view());
        }
        const std::expected<NodeIndex, Error> node = add_node(NodeKind::element, name, position);
        if (!node) {
            return std::unexpected(node.error());
        }
        const bool is_void = is_void_element(name);
        while (true) {
            skip_white_space();
            if (cursor_.consume(">")) {
                break;
            }
            const SourcePosition end_position = cursor_.position();
            if (cursor_.consume("/>")) {
                // A browser ignores the slash, so on an element that is not
                // void it would not close the element.
                if (!is_void) {
                    error(end_position, MessageBuilder()
                                            .append("the element '")
                                            .append(name)
                                            .append("' is not void, so it cannot end with '/>'")
                                            .view());
                }
                break;
            }
            if (cursor_.at_end()) {
                return stop(position, MessageBuilder()
                                          .append("the tag '")
                                          .append(name)
                                          .append("' has no '>'")
                                          .view());
            }
            if (!is_name_char(cursor_.peek())) {
                error(cursor_.position(), MessageBuilder()
                                              .append("unexpected character '")
                                              .append(cursor_.code_point())
                                              .append("' in the tag '")
                                              .append(name)
                                              .append("'")
                                              .view());
                if (const std::expected<void, Error> skipped = skip_bad_attribute(); !skipped) {
                    return skipped;
                }
                continue;
            }
            if (const std::expected<void, Error> attribute = parse_attribute(*node); !attribute) {
                return attribute;
            }
        }
        if (!is_void) {
            open_element_ = *node;
        }
        return {};
    }

    std::expected<void, Error> parse_attribute(NodeIndex node) noexcept {
        const SourcePosition name_position = cursor_.position();
        const std::string_view name = read_name();
        skip_white_space();
        SourcePosition value_position = cursor_.position();
        std::string_view value;
        value_had_reference_ = false;
        if (cursor_.consume("=")) {
            skip_white_space();
            value_position = cursor_.position();
            value_had_reference_ = false;
            if (cursor_.peek() == '"' || cursor_.peek() == '\'') {
                // The value starts after its quote.
                ++value_position.column;
            }
            const std::expected<std::string_view, Error> read = read_attribute_value();
            if (!read) {
                return std::unexpected(read.error());
            }
            value = *read;
        }
        if (!is_known_attribute(name)) {
            warning(name_position,
                    MessageBuilder().append("unknown attribute '").append(name).append("'").view());
        }
        const Node& element = nodes_[node];
        for (std::uint32_t i = 0; i < element.attribute_count; ++i) {
            if (attributes_[element.first_attribute + i].name == name) {
                // A browser uses the first value too.
                warning(name_position, MessageBuilder()
                                           .append("the attribute '")
                                           .append(name)
                                           .append("' is already set; the first value is used")
                                           .view());
                return {};
            }
        }
        const std::expected<void, Error> added = attributes_.push_back(Attribute{
            .name = name,
            .value = value,
            .value_position = value_position,
            .value_is_source_text = !value_had_reference_,
        });
        if (!added) {
            return added;
        }
        ++nodes_[node].attribute_count;
        return {};
    }

    std::expected<std::string_view, Error> read_attribute_value() noexcept {
        const std::size_t start = text_.size();
        const char quote = cursor_.peek();
        if (quote == '"' || quote == '\'') {
            const SourcePosition quote_position = cursor_.position();
            cursor_.advance();
            while (!cursor_.at_end() && cursor_.peek() != quote) {
                store_text_char();
            }
            if (cursor_.at_end()) {
                return std::unexpected(
                    stop(quote_position, MessageBuilder()
                                             .append("the attribute value has no closing '")
                                             .append(std::string_view(&quote, 1))
                                             .append("'")
                                             .view())
                        .error());
            }
            cursor_.advance(); // the closing quote
        } else {
            while (!cursor_.at_end() && !is_white_space(cursor_.peek()) && cursor_.peek() != '>') {
                store_text_char();
            }
        }
        return std::string_view(text_.data() + start, text_.size() - start);
    }

    // Skips an attribute whose name starts with a character that cannot be
    // in a name. A browser reads the attribute up to white space, '/', '>' or
    // '=' as its name, so the parser skips that and the value, with no more
    // errors.
    std::expected<void, Error> skip_bad_attribute() noexcept {
        // The first character can be '/' or '='.
        cursor_.advance();
        while (!cursor_.at_end() && !is_white_space(cursor_.peek()) && cursor_.peek() != '/' &&
               cursor_.peek() != '>' && cursor_.peek() != '=') {
            cursor_.advance();
        }
        skip_white_space();
        if (cursor_.consume("=")) {
            skip_white_space();
            if (const std::expected<std::string_view, Error> value = read_attribute_value();
                !value) {
                return std::unexpected(value.error());
            }
        }
        return {};
    }

    // The offset of the next end tag of a script, "</script" in any case
    // and then white space, '/', '>' or the end of the file, or npos.
    [[nodiscard]] std::size_t find_script_end_tag() const noexcept {
        constexpr std::string_view name = "script";
        const std::string_view rest = cursor_.rest();
        const auto is_end_tag = [rest, name](std::size_t offset) noexcept {
            const std::size_t after = offset + 2 + name.size();
            return equals_ignoring_ascii_case(rest.substr(offset + 2, name.size()), name) &&
                   (after >= rest.size() || is_white_space(rest[after]) || rest[after] == '/' ||
                    rest[after] == '>');
        };
        std::size_t end = rest.find("</");
        while (end != std::string_view::npos && !is_end_tag(end)) {
            end = rest.find("</", end + 2);
        }
        return end;
    }

    // Moves past the next `character`, or to the end of the file.
    void skip_past(char character) noexcept {
        const std::size_t found = cursor_.rest().find(character);
        cursor_.advance(found == std::string_view::npos ? cursor_.rest().size() : found + 1);
    }

    void skip_white_space() noexcept {
        while (is_white_space(cursor_.peek())) {
            cursor_.advance();
        }
    }

    std::expected<void, Error> parse_end_tag() noexcept {
        const SourcePosition position = cursor_.position();
        cursor_.advance(2); // "</"
        if (!is_ascii_alpha(cursor_.peek())) {
            error(position, "'</' must be followed by the name of an element");
            // A browser makes a comment of it, up to the next '>'.
            skip_past('>');
            return {};
        }
        const std::string_view name = read_name();
        skip_white_space();
        if (!cursor_.consume(">")) {
            if (!cursor_.rest().contains('>')) {
                return stop(position, MessageBuilder()
                                          .append("the end tag '</")
                                          .append(name)
                                          .append("' has no '>'")
                                          .view());
            }
            error(cursor_.position(), MessageBuilder()
                                          .append("unexpected character '")
                                          .append(cursor_.code_point())
                                          .append("' in the end tag '</")
                                          .append(name)
                                          .append("'")
                                          .view());
            // A browser ignores the rest of the tag, up to the next '>'.
            skip_past('>');
        }
        if (is_void_element(name)) {
            error(position, MessageBuilder()
                                .append("the element '")
                                .append(name)
                                .append("' is void, so it has no end tag")
                                .view());
            return {};
        }
        if (open_element_ == no_node) {
            error(position, MessageBuilder()
                                .append("found '</")
                                .append(name)
                                .append(">', but no element is open")
                                .view());
            return {};
        }
        const std::string_view open_name = nodes_[open_element_].name_or_text;
        NodeIndex closed = open_element_;
        if (name != open_name) {
            error(position, MessageBuilder()
                                .append("expected '</")
                                .append(open_name)
                                .append(">', but found '</")
                                .append(name)
                                .append(">'")
                                .view());
            // As in a browser, the end tag also closes the open elements in
            // the element with its name. When no open element has the name,
            // the end tag has no effect.
            while (closed != no_node && nodes_[closed].name_or_text != name) {
                closed = nodes_[closed].parent;
            }
            if (closed == no_node) {
                return {};
            }
        }
        open_element_ = nodes_[closed].parent;
        return {};
    }

    // Reads a name and stores it in lower case.
    std::string_view read_name() noexcept {
        const std::size_t start = text_.size();
        while (is_name_char(cursor_.peek())) {
            store_char(to_ascii_lower(cursor_.peek()));
            cursor_.advance();
        }
        return {text_.data() + start, text_.size() - start};
    }

    // Stores the next character of text or of an attribute value, and changes
    // a character reference to its character.
    void store_text_char() noexcept {
        if (cursor_.peek() != '&') {
            store_char(cursor_.peek());
            cursor_.advance();
            return;
        }
        // A reference is '&', a name or '#' and a number, then ';'. Without
        // the ';', the '&' is text, as in a browser.
        const std::string_view rest = cursor_.rest();
        const std::size_t end = rest.find_first_not_of(reference_chars, 1);
        if (end == std::string_view::npos || end == 1 || rest[end] != ';') {
            store_char('&');
            cursor_.advance();
            return;
        }
        const std::string_view reference = rest.substr(0, end + 1);
        const char32_t code_point = decode_reference(reference.substr(1, end - 1));
        if (code_point == no_code_point) {
            warning(cursor_.position(), MessageBuilder()
                                            .append("unknown character reference '")
                                            .append(reference)
                                            .append("'")
                                            .view());
            store_char('&');
            cursor_.advance();
            return;
        }
        store_utf8(code_point);
        cursor_.advance(reference.size());
        value_had_reference_ = true;
    }

    // Stores a code point as UTF-8. The reference is always longer than its
    // UTF-8 form, so the buffer has room, see parse().
    void store_utf8(char32_t code_point) noexcept {
        encode_utf8(code_point, [this](char byte) noexcept { store_char(byte); });
    }

    // The buffer has room for each character, see parse(), so this never
    // allocates and never moves the stored text.
    void store_char(char character) noexcept { text_.push_back_within_capacity(character); }

    std::expected<NodeIndex, Error> add_node(NodeKind kind, std::string_view name_or_text,
                                             SourcePosition position) noexcept {
        const auto index = static_cast<NodeIndex>(nodes_.size());
        const std::expected<void, Error> added = nodes_.push_back(Node{
            .kind = kind,
            .name_or_text = name_or_text,
            .parent = open_element_,
            .first_child = no_node,
            .next_sibling = no_node,
            .first_attribute = static_cast<std::uint32_t>(attributes_.size()),
            .attribute_count = 0,
            .position = position,
        });
        if (!added) {
            return std::unexpected(added.error());
        }
        if (const std::expected<void, Error> tracked = last_children_.push_back(no_node);
            !tracked) {
            return std::unexpected(tracked.error());
        }
        // Link the node after the last child of its parent.
        NodeIndex& last = open_element_ == no_node ? last_root_ : last_children_[open_element_];
        if (last != no_node) {
            nodes_[last].next_sibling = index;
        } else if (open_element_ != no_node) {
            nodes_[open_element_].first_child = index;
        }
        last = index;
        return index;
    }

    // Reports an error. The parse continues to find more errors, but gives no
    // tree at the end. After max_errors, the parse stops with one more error,
    // so that a file that is not HTML does not give an error for each line.
    void error(SourcePosition position, std::string_view message) noexcept {
        if (error_count_ > max_errors) {
            return;
        }
        diagnostics_.report(Severity::error, position,
                            error_count_ == max_errors ? "too many errors; the parse stops"
                                                       : message);
        ++error_count_;
    }

    [[nodiscard]] bool stopped() const noexcept { return error_count_ > max_errors; }

    // Reports a warning, unless the parse stopped.
    void warning(SourcePosition position, std::string_view message) const noexcept {
        if (!stopped()) {
            diagnostics_.report(Severity::warning, position, message);
        }
    }

    // Reports an error after which the parse cannot continue, for example
    // markup that the file does not end: an error for each open element
    // would only repeat it.
    std::expected<void, Error> stop(SourcePosition position, std::string_view message) noexcept {
        error(position, message);
        return std::unexpected(Error::parse);
    }

    SourceCursor cursor_;
    std::size_t source_size_;
    HostAllocator allocator_;
    DiagnosticSink diagnostics_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    Array<char> text_;
    // The last child of each node so far, at the index of the node.
    Array<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
    NodeIndex open_element_ = no_node;
    std::uint32_t error_count_ = 0;
    // The attribute value that the parser reads now had a character
    // reference.
    bool value_had_reference_ = false;
};

} // namespace

std::expected<Dom, Error> parse_html(std::string_view source, const HostAllocator& allocator,
                                     const DiagnosticSink& diagnostics) noexcept {
    Parser parser(source, allocator, diagnostics);
    return parser.parse();
}

} // namespace rakit::ui
