#include "core/html_parser.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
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

// UTF-8 (RFC 3629): a code point is a lead byte and 0 to 3 continuation
// bytes. Each continuation byte holds 6 bits of the code point.
constexpr std::uint32_t utf8_continuation_bits = 6;
constexpr std::uint32_t utf8_continuation_tag = 0x80U;
constexpr std::uint32_t utf8_continuation_payload = 0x3FU;
constexpr std::uint32_t utf8_continuation_tag_mask = 0xC0U;

// The largest code point and the UTF-16 surrogates, which are not characters.
constexpr char32_t max_code_point = 0x10FFFF;
constexpr char32_t first_surrogate = 0xD800;
constexpr char32_t last_surrogate = 0xDFFF;

bool is_utf8_continuation_byte(char character) noexcept {
    return (static_cast<unsigned char>(character) & utf8_continuation_tag_mask) ==
           utf8_continuation_tag;
}

// Reads the source from start to end and keeps the line and column of the
// next character.
class Cursor {
  public:
    explicit Cursor(std::string_view source) noexcept : source_(source) {}

    [[nodiscard]] bool at_end() const noexcept { return offset_ == source_.size(); }
    [[nodiscard]] char peek() const noexcept { return at_end() ? '\0' : source_[offset_]; }
    [[nodiscard]] SourcePosition position() const noexcept { return position_; }
    [[nodiscard]] std::string_view rest() const noexcept { return source_.substr(offset_); }

    void advance() noexcept {
        const char character = source_[offset_];
        ++offset_;
        if (character == '\n') {
            ++position_.line;
            position_.column = 1;
        } else if (!is_utf8_continuation_byte(character)) {
            // A UTF-8 continuation byte is part of the code point before it.
            ++position_.column;
        }
    }

    void advance(std::size_t count) noexcept {
        for (std::size_t i = 0; i < count; ++i) {
            advance();
        }
    }

    // The bytes of the next code point, or an empty view at the end.
    [[nodiscard]] std::string_view code_point() const noexcept {
        std::size_t end = offset_ + 1;
        while (end < source_.size() && is_utf8_continuation_byte(source_[end])) {
            ++end;
        }
        return at_end() ? std::string_view() : source_.substr(offset_, end - offset_);
    }

    // Moves past `text` when the source continues with it.
    bool consume(std::string_view text) noexcept {
        if (!rest().starts_with(text)) {
            return false;
        }
        advance(text.size());
        return true;
    }

  private:
    std::string_view source_;
    std::size_t offset_ = 0;
    SourcePosition position_{.line = 1, .column = 1};
};

bool is_ascii_alpha(char character) noexcept {
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z');
}

bool is_ascii_digit(char character) noexcept {
    return character >= '0' && character <= '9';
}

bool is_name_char(char character) noexcept {
    return is_ascii_alpha(character) || is_ascii_digit(character) || character == '-' ||
           character == '_' || character == ':' || character == '.';
}

bool is_white_space(char character) noexcept {
    return character == ' ' || character == '\t' || character == '\n' || character == '\r' ||
           character == '\f';
}

char to_ascii_lower(char character) noexcept {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                : character;
}

// Compares `text` with `lower`, which must be in ASCII lower case.
bool equals_ignoring_ascii_case(std::string_view text, std::string_view lower) noexcept {
    return std::ranges::equal(text, lower,
                              [](char left, char right) { return to_ascii_lower(left) == right; });
}

constexpr std::string_view reference_chars =
    "#0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr char32_t no_code_point = 0xFFFFFFFF;

// The code point of a number in a character reference, such as "65" or
// "x41", or no_code_point.
char32_t decode_number(std::string_view digits) noexcept {
    constexpr std::uint32_t decimal = 10;
    constexpr std::uint32_t hexadecimal = 16;
    constexpr std::uint32_t value_of_hex_a = 10;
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
        const char lower = to_ascii_lower(character);
        std::uint32_t digit = 0;
        if (is_ascii_digit(character)) {
            digit = static_cast<std::uint32_t>(character - '0');
        } else if (base == hexadecimal && lower >= 'a' && lower <= 'f') {
            digit = static_cast<std::uint32_t>(lower - 'a') + value_of_hex_a;
        } else {
            return no_code_point;
        }
        value = (value * base) + digit;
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

// The elements of docs/specs/m1-main-menu.md, and the elements of the frame of
// an HTML document.
bool is_known_element(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 25> known = {
        "html",  "head", "body", "title", "meta",  "link",     "div",  "span", "p",
        "h1",    "h2",   "h3",   "h4",    "h5",    "h6",       "img",  "br",   "button",
        "label", "ul",   "ol",   "li",    "input", "template", "slot",
    };
    return std::ranges::find(known, name) != known.end();
}

// The attributes that the elements of is_known_element() use. Each data-
// attribute is known: binding uses them.
bool is_known_attribute(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 22> known = {
        "id",  "class",       "style", "title",   "lang",    "tabindex", "disabled", "src",
        "alt", "type",        "value", "checked", "min",     "max",      "step",     "name",
        "for", "placeholder", "href",  "rel",     "charset", "content",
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

class Parser {
  public:
    Parser(std::string_view source, const HostAllocator& allocator,
           DiagnosticSink diagnostics) noexcept
        : cursor_(source), source_size_(source.size()), diagnostics_(diagnostics),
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
        while (!cursor_.at_end()) {
            if (const std::expected<void, Error> parsed = parse_next(); !parsed) {
                return std::unexpected(parsed.error());
            }
        }
        if (open_element_ != no_node) {
            // The innermost open element is the first one that needs its end
            // tag.
            const Node& node = nodes_[open_element_];
            return std::unexpected(error(node.position, MessageBuilder()
                                                            .append("the element '")
                                                            .append(node.name_or_text)
                                                            .append("' has no end tag")
                                                            .view())
                                       .error());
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
                return error(cursor_.position(),
                             "a '<' that does not start a tag must be written as '&lt;'");
            }
            return parse_start_tag();
        }
        return parse_text();
    }

    std::expected<void, Error> skip_comment() noexcept {
        const SourcePosition position = cursor_.position();
        const std::size_t end = cursor_.rest().find("-->", 4);
        if (end == std::string_view::npos) {
            return error(position, "the comment has no '-->'");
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
            return error(cursor_.position(),
                         "unknown markup: only '<!--' and '<!DOCTYPE html>' can start with '<!'");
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
            return error(position,
                         "the element 'script' is not supported: Rakit UI runs no scripts");
        }
        if (!is_known_element(name)) {
            diagnostics_.report(
                Severity::warning, position,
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
            if (cursor_.consume("/>")) {
                // A browser ignores the slash, so on an element that is not
                // void it would not close the element.
                if (!is_void) {
                    return error(position, MessageBuilder()
                                               .append("the element '")
                                               .append(name)
                                               .append("' is not void, so it cannot end with '/>'")
                                               .view());
                }
                break;
            }
            if (cursor_.at_end()) {
                return error(position, MessageBuilder()
                                           .append("the tag '")
                                           .append(name)
                                           .append("' has no '>'")
                                           .view());
            }
            if (!is_name_char(cursor_.peek())) {
                return error(cursor_.position(), MessageBuilder()
                                                     .append("unexpected character '")
                                                     .append(cursor_.code_point())
                                                     .append("' in the tag '")
                                                     .append(name)
                                                     .append("'")
                                                     .view());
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
        if (cursor_.consume("=")) {
            skip_white_space();
            value_position = cursor_.position();
            const std::expected<std::string_view, Error> read = read_attribute_value();
            if (!read) {
                return std::unexpected(read.error());
            }
            value = *read;
        }
        if (!is_known_attribute(name)) {
            diagnostics_.report(
                Severity::warning, name_position,
                MessageBuilder().append("unknown attribute '").append(name).append("'").view());
        }
        const Node& element = nodes_[node];
        for (std::uint32_t i = 0; i < element.attribute_count; ++i) {
            if (attributes_[element.first_attribute + i].name == name) {
                // A browser uses the first value too.
                diagnostics_.report(Severity::warning, name_position,
                                    MessageBuilder()
                                        .append("the attribute '")
                                        .append(name)
                                        .append("' is already set; the first value is used")
                                        .view());
                return {};
            }
        }
        const std::expected<void, Error> added = attributes_.push_back(
            Attribute{.name = name, .value = value, .value_position = value_position});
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
                    error(quote_position, MessageBuilder()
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

    void skip_white_space() noexcept {
        while (is_white_space(cursor_.peek())) {
            cursor_.advance();
        }
    }

    std::expected<void, Error> parse_end_tag() noexcept {
        const SourcePosition position = cursor_.position();
        cursor_.advance(2); // "</"
        const std::string_view name = read_name();
        skip_white_space();
        if (!cursor_.consume(">")) {
            return error(position, MessageBuilder()
                                       .append("the end tag '</")
                                       .append(name)
                                       .append("' has no '>'")
                                       .view());
        }
        if (is_void_element(name)) {
            return error(position, MessageBuilder()
                                       .append("the element '")
                                       .append(name)
                                       .append("' is void, so it has no end tag")
                                       .view());
        }
        if (open_element_ == no_node) {
            return error(position, MessageBuilder()
                                       .append("found '</")
                                       .append(name)
                                       .append(">', but no element is open")
                                       .view());
        }
        const std::string_view open_name = nodes_[open_element_].name_or_text;
        if (name != open_name) {
            return error(position, MessageBuilder()
                                       .append("expected '</")
                                       .append(open_name)
                                       .append(">', but found '</")
                                       .append(name)
                                       .append(">'")
                                       .view());
        }
        open_element_ = nodes_[open_element_].parent;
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
            diagnostics_.report(Severity::warning, cursor_.position(),
                                MessageBuilder()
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
    }

    // Stores a code point as UTF-8. The reference is always longer than its
    // UTF-8 form, so the buffer has room, see parse().
    void store_utf8(char32_t code_point) noexcept {
        // The first code point that needs 2, 3 or 4 bytes, and the tag of the
        // lead byte for each length.
        constexpr char32_t two_byte_start = 0x80;
        constexpr char32_t three_byte_start = 0x800;
        constexpr char32_t four_byte_start = 0x10000;
        constexpr std::uint32_t two_byte_tag = 0xC0U;
        constexpr std::uint32_t three_byte_tag = 0xE0U;
        constexpr std::uint32_t four_byte_tag = 0xF0U;
        if (code_point < two_byte_start) {
            store_char(static_cast<char>(code_point));
            return;
        }
        std::uint32_t continuation_count = 3;
        std::uint32_t lead_tag = four_byte_tag;
        if (code_point < three_byte_start) {
            continuation_count = 1;
            lead_tag = two_byte_tag;
        } else if (code_point < four_byte_start) {
            continuation_count = 2;
            lead_tag = three_byte_tag;
        }
        store_char(static_cast<char>(
            lead_tag | (code_point >> (utf8_continuation_bits * continuation_count))));
        while (continuation_count > 0) {
            --continuation_count;
            const std::uint32_t bits = code_point >> (utf8_continuation_bits * continuation_count);
            store_char(
                static_cast<char>(utf8_continuation_tag | (bits & utf8_continuation_payload)));
        }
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

    std::expected<void, Error> error(SourcePosition position, std::string_view message) noexcept {
        diagnostics_.report(Severity::error, position, message);
        return std::unexpected(Error::parse);
    }

    Cursor cursor_;
    std::size_t source_size_;
    DiagnosticSink diagnostics_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    Array<char> text_;
    // The last child of each node so far, at the index of the node.
    Array<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
    NodeIndex open_element_ = no_node;
};

} // namespace

std::expected<Dom, Error> parse_html(std::string_view source, const HostAllocator& allocator,
                                     const DiagnosticSink& diagnostics) noexcept {
    Parser parser(source, allocator, diagnostics);
    return parser.parse();
}

} // namespace rakit::ui
