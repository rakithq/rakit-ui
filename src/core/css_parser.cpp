#include "core/css_parser.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/math_functions.hpp"
#include "core/media_query.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "rakit_ui.h"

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

// The source text from the first to the last token. All tokens must come
// from one source text.
std::string_view source_text(std::span<const Token> tokens) noexcept {
    if (tokens.empty()) {
        return {};
    }
    const Token& last = tokens.back();
    const char* const begin = tokens.front().text.data();
    return {begin, static_cast<std::size_t>(last.text.data() + last.text.size() - begin)};
}

// A range of tokens [begin, end) with no white space at its start and end.
struct TokenRange {
    std::size_t begin;
    std::size_t end;

    [[nodiscard]] bool empty() const noexcept { return begin == end; }
};

TokenRange trim(std::span<const Token> tokens, TokenRange range) noexcept {
    while (range.begin < range.end && tokens[range.begin].type == TokenType::whitespace) {
        ++range.begin;
    }
    while (range.end > range.begin && tokens[range.end - 1].type == TokenType::whitespace) {
        --range.end;
    }
    return range;
}

// The index of the first token of `type` in `range` that is not in a block,
// or range.end.
std::size_t find_top_level(std::span<const Token> tokens, TokenRange range,
                           TokenType type) noexcept {
    std::size_t index = range.begin;
    while (index < range.end) {
        const TokenType current = tokens[index].type;
        if (current == type) {
            return index;
        }
        index = opens_block(current) ? block_end(tokens.first(range.end), index) : index + 1;
    }
    return range.end;
}

// The index of the first ';' or '{' in `range` that is not in a block, or
// range.end.
std::size_t find_semicolon_or_block(std::span<const Token> tokens, TokenRange range) noexcept {
    std::size_t index = range.begin;
    while (index < range.end) {
        const TokenType type = tokens[index].type;
        if (type == TokenType::semicolon || type == TokenType::open_curly) {
            return index;
        }
        index = opens_block(type) ? block_end(tokens.first(range.end), index) : index + 1;
    }
    return range.end;
}

bool is_delim(const Token& token, char character) noexcept {
    return token.type == TokenType::delim && token.value.size() == 1 && token.value[0] == character;
}

bool has_var(std::span<const Token> value) noexcept {
    return std::ranges::any_of(value, [](const Token& token) noexcept {
        return token.type == TokenType::function && equals_ignoring_ascii_case(token.value, "var");
    });
}

// Where a declaration list is. Only the block of a style rule can have nested
// rules: in a style attribute, a block is a part of a declaration.
enum class DeclarationSource : std::uint8_t {
    style_rule,
    style_attribute,
    keyframe,
};

// True for a property that a keyframe can have: a property that an animation
// can change, a shorthand with one, or the timing function to the next
// keyframe.
bool has_keyframe_effect(Property property) noexcept {
    return property == Property::animation_timing_function ||
           std::ranges::any_of(longhands_of(property), is_animatable);
}

// The part of a shorthand in a keyframe that has no effect, or nothing.
// `style` has its value. The style of a border and the family of a font are
// always a part of the value, so they have no warning.
std::string_view lost_keyframe_part(Property property, const Style& style) noexcept {
    if (property == Property::background && style.background_image.type != ImageType::none) {
        return "background-image";
    }
    return property == Property::font && style.font_style != FontStyle::normal ? "font-style" : "";
}

// Reads the declarations of a declaration list (a style attribute or the
// block of a rule) into `out`. `range` is a range of `tokens`.
class DeclarationParser {
  public:
    DeclarationParser(DeclarationSource source, std::span<const Token> tokens,
                      const DiagnosticSink& diagnostics, Array<Declaration>& out,
                      MathScratch& math) noexcept
        : source_(source), tokens_(tokens), diagnostics_(diagnostics), out_(&out), math_(&math) {}

    // Reads the declarations at the start of `range`, and gives the index
    // after them. In a style rule, they end at the first nested rule or
    // at-rule.
    std::expected<std::size_t, Error> parse(TokenRange range) noexcept {
        std::size_t index = range.begin;
        while (index < range.end) {
            const TokenRange rest = trim(tokens_, TokenRange{.begin = index, .end = range.end});
            if (rest.empty()) {
                break;
            }
            if (tokens_[rest.begin].type == TokenType::semicolon) {
                index = rest.begin + 1;
                continue;
            }
            if (tokens_[rest.begin].type == TokenType::at_keyword) {
                if (source_ == DeclarationSource::style_rule) {
                    return rest.begin;
                }
                index = skip_at_rule(rest);
                continue;
            }
            // The scan stops at the first block, so that a long list of nested
            // rules with no ';' takes linear time.
            const std::size_t stop = find_semicolon_or_block(tokens_, rest);
            if (source_ == DeclarationSource::style_rule && stop != rest.end &&
                tokens_[stop].type == TokenType::open_curly && is_nested_rule(rest, stop)) {
                return rest.begin;
            }
            const std::size_t end = find_top_level(
                tokens_, TokenRange{.begin = stop, .end = rest.end}, TokenType::semicolon);
            if (const std::expected<void, Error> parsed =
                    parse_declaration(TokenRange{.begin = rest.begin, .end = end});
                !parsed) {
                return std::unexpected(parsed.error());
            }
            index = end;
        }
        return range.end;
    }

    // Skips an at-rule with a warning: it ends after its ';' or its block.
    // Gives the index after it.
    std::size_t skip_at_rule(TokenRange range) noexcept {
        const Token& keyword = tokens_[range.begin];
        // A @charset rule only names the encoding, and the file is UTF-8.
        if (!equals_ignoring_ascii_case(keyword.value, "charset")) {
            diagnostics_.report(Severity::warning, keyword.position,
                                MessageBuilder()
                                    .append("the at-rule '")
                                    .append(keyword.text)
                                    .append("' is not supported")
                                    .view());
        }
        return skip_block(range);
    }

    // Skips an at-rule with no warning. Gives the index after it.
    [[nodiscard]] std::size_t skip_block(TokenRange range) const noexcept {
        const std::size_t stop = find_semicolon_or_block(
            tokens_, TokenRange{.begin = range.begin + 1, .end = range.end});
        if (stop == range.end) {
            return range.end;
        }
        return tokens_[stop].type == TokenType::semicolon
                   ? stop + 1
                   : block_end(tokens_.first(range.end), stop);
    }

    // Reads one declaration, such as "width: 1px", with no ';'. `range` is
    // not empty, and has no white space at its start.
    std::expected<void, Error> parse_declaration(TokenRange range) noexcept {
        const std::span<const Token> all = tokens_.subspan(range.begin, range.end - range.begin);
        const std::size_t colon = find_top_level(tokens_, range, TokenType::colon);
        if (colon == range.end) {
            warn(all.front().position, MessageBuilder()
                                           .append("expected ':' after '")
                                           .append(source_text(all))
                                           .append("'")
                                           .view());
            return {};
        }
        const TokenRange name_range = trim(tokens_, TokenRange{.begin = range.begin, .end = colon});
        if (name_range.empty()) {
            warn(tokens_[colon].position, "expected a property name before ':'");
            return {};
        }
        const std::span<const Token> name_tokens =
            tokens_.subspan(name_range.begin, name_range.end - name_range.begin);
        const bool single_ident =
            name_tokens.size() == 1 && name_tokens[0].type == TokenType::ident;
        // The name with its escapes decoded, or the source text for a name
        // that is not one ident.
        const std::string_view name =
            single_ident ? name_tokens[0].value : source_text(name_tokens);
        const bool is_custom = single_ident && name.starts_with("--");
        const std::expected<Property, ValueResult> found = find_property(name);
        const Property property = found.value_or(Property::width);
        const std::string_view problem =
            name_problem(is_custom, single_ident && found.has_value(), property);
        if (!problem.empty()) {
            warn(name_tokens[0].position, MessageBuilder()
                                              .append("the property '")
                                              .append(source_text(name_tokens))
                                              .append(problem)
                                              .view());
            return {};
        }

        TokenRange value_range = trim(tokens_, TokenRange{.begin = colon + 1, .end = range.end});
        const bool important = take_important(value_range);
        const std::span<const Token> value =
            tokens_.subspan(value_range.begin, value_range.end - value_range.begin);
        const SourcePosition position =
            value.empty() ? tokens_[colon].position : value.front().position;
        if (important && source_ == DeclarationSource::keyframe) {
            warn(position, "a declaration with !important has no effect in a keyframe");
            return {};
        }
        const bool uses_var = has_var(value);
        if (!is_custom && !uses_var && css_wide_keyword(value) == CssWideKeyword::none) {
            if (const std::expected<void, ValueResult> applied = check(property, value); !applied) {
                if (applied.error() == ValueResult::out_of_memory) {
                    return std::unexpected(Error::out_of_memory);
                }
                MessageBuilder message;
                append_value_warning(message, value, name, property, applied.error());
                warn(position, message.view());
                // Some values still apply, for example a display value that
                // is not supported yet, as block.
                if (!keeps_value(applied.error())) {
                    return {};
                }
            } else if (source_ == DeclarationSource::keyframe) {
                warn_lost_part(name_tokens, property);
            }
        }
        return out_->push_back(Declaration{
            .is_custom = is_custom,
            .property = property,
            .name = name,
            .first_token = static_cast<std::uint32_t>(value_range.begin),
            .token_count = static_cast<std::uint32_t>(value.size()),
            .important = important,
            .has_var = uses_var,
            .has_math = !is_custom && has_math(value),
            .position = position,
        });
    }

  private:
    void warn(SourcePosition position, std::string_view message) const noexcept {
        diagnostics_.report(Severity::warning, position, message);
    }

    // Warns when a part of a shorthand that check() read has no effect in a
    // keyframe.
    void warn_lost_part(std::span<const Token> name, Property property) const noexcept {
        const std::string_view part = lost_keyframe_part(property, checked_style_);
        if (!part.empty()) {
            warn(name.front().position, MessageBuilder()
                                            .append("the ")
                                            .append(part)
                                            .append(" of '")
                                            .append(source_text(name))
                                            .append("' has no effect in a keyframe")
                                            .view());
        }
    }

    // Removes a !important from the end of a value. Gives true when it had one.
    [[nodiscard]] bool take_important(TokenRange& value) const noexcept {
        if (value.end - value.begin < 2 || !is_ident(tokens_[value.end - 1], "important")) {
            return false;
        }
        const TokenRange before =
            trim(tokens_, TokenRange{.begin = value.begin, .end = value.end - 1});
        if (before.empty() || !is_delim(tokens_[before.end - 1], '!')) {
            return false;
        }
        value = trim(tokens_, TokenRange{.begin = value.begin, .end = before.end - 1});
        return true;
    }

    // The end of the warning for a property that cannot be here, or nothing.
    [[nodiscard]] std::string_view name_problem(bool is_custom, bool is_known,
                                                Property property) const noexcept {
        if (!is_custom && !is_known) {
            return "' is not supported";
        }
        if (source_ == DeclarationSource::keyframe &&
            (is_custom || !has_keyframe_effect(property))) {
            return "' has no effect in a keyframe";
        }
        return {};
    }

    // True when the item at the start of `range`, with its first '{' at
    // `open`, is a nested rule and not a declaration. As in the CSS Syntax
    // rules, a declaration has a block only in the value of a custom property,
    // or as its full value.
    [[nodiscard]] bool is_nested_rule(TokenRange range, std::size_t open) const noexcept {
        const Token& name = tokens_[range.begin];
        const TokenRange after_name =
            trim(tokens_, TokenRange{.begin = range.begin + 1, .end = open});
        if (name.type != TokenType::ident || after_name.empty() ||
            tokens_[after_name.begin].type != TokenType::colon) {
            return true;
        }
        if (name.value.starts_with("--")) {
            return false;
        }
        const bool block_is_first = after_name.end == after_name.begin + 1;
        const TokenRange after_block =
            trim(tokens_,
                 TokenRange{.begin = block_end(tokens_.first(range.end), open), .end = range.end});
        const bool block_is_last =
            after_block.empty() || tokens_[after_block.begin].type == TokenType::semicolon;
        return !block_is_first || !block_is_last;
    }

    // Checks a value with no var() and no CSS-wide keyword.
    std::expected<void, ValueResult> check(Property property,
                                           std::span<const Token> value) noexcept {
        ValueContext context;
        if (has_math(value)) {
            const std::expected<MathValue, ValueResult> computed =
                resolve_math(value, context, *math_);
            if (!computed) {
                return std::unexpected(computed.error());
            }
            value = computed->tokens;
            context.math_lengths = computed->lengths;
        }
        return apply_value(property, value, context, checked_style_);
    }

    DeclarationSource source_;
    std::span<const Token> tokens_;
    DiagnosticSink diagnostics_;
    Array<Declaration>* out_;
    MathScratch* math_;
    // Gets the value of each declaration that check() reads. Only the result of
    // the check counts, so all declarations share it.
    Style checked_style_;
};

// The specificity parts are 10 bits each; a larger count stays at the
// largest value, as in a browser.
constexpr std::uint32_t specificity_bits = 10;
constexpr std::uint32_t max_specificity_part = (1U << specificity_bits) - 1;

// A pseudo-element that a browser reads. The library does not draw them yet,
// so a selector with one matches nothing.
struct PseudoElement {
    std::string_view name;
    // True when one ':' is also valid, as in CSS 2.
    bool one_colon = false;
    // True when :hover, :active and :focus can come after it.
    bool has_states = false;
};

// The pseudo-elements that the parser knows, with the rules of Chrome 159. A
// browser drops a rule with a name that it does not know, such as
// ::-moz-placeholder in Chrome. The parser does not read names with an
// argument yet, such as ::part().
constexpr std::array pseudo_elements = {
    PseudoElement{.name = "before", .one_colon = true},
    PseudoElement{.name = "after", .one_colon = true},
    PseudoElement{.name = "first-line", .one_colon = true},
    PseudoElement{.name = "first-letter", .one_colon = true},
    PseudoElement{.name = "placeholder"},
    PseudoElement{.name = "selection"},
    PseudoElement{.name = "marker"},
    PseudoElement{.name = "backdrop"},
    PseudoElement{.name = "target-text"},
    PseudoElement{.name = "spelling-error"},
    PseudoElement{.name = "grammar-error"},
    PseudoElement{.name = "view-transition"},
    PseudoElement{.name = "cue", .has_states = true},
    PseudoElement{.name = "file-selector-button", .has_states = true},
    PseudoElement{.name = "details-content", .has_states = true},
};

// Chrome reads each name with this prefix, also one that it does not have.
constexpr std::string_view webkit_prefix = "-webkit-";
constexpr PseudoElement webkit_pseudo_element{.name = webkit_prefix, .has_states = true};

// The pseudo-element with the name of `token`, or null.
const PseudoElement* find_pseudo_element(const Token& token) noexcept {
    if (token.type != TokenType::ident) {
        return nullptr;
    }
    if (equals_ignoring_ascii_case(token.value.substr(0, webkit_prefix.size()), webkit_prefix)) {
        return &webkit_pseudo_element;
    }
    for (const PseudoElement& known : pseudo_elements) {
        if (equals_ignoring_ascii_case(token.value, known.name)) {
            return &known;
        }
    }
    return nullptr;
}

// The pseudo-classes with no argument.
struct PseudoClassName {
    std::string_view name;
    PseudoClass pseudo_class;
};

constexpr std::array pseudo_classes = {
    PseudoClassName{.name = "hover", .pseudo_class = PseudoClass::hover},
    PseudoClassName{.name = "active", .pseudo_class = PseudoClass::active},
    PseudoClassName{.name = "disabled", .pseudo_class = PseudoClass::disabled},
    PseudoClassName{.name = "enabled", .pseudo_class = PseudoClass::enabled},
    PseudoClassName{.name = "focus", .pseudo_class = PseudoClass::focus},
    PseudoClassName{.name = "focus-visible", .pseudo_class = PseudoClass::focus_visible},
    PseudoClassName{.name = "focus-within", .pseudo_class = PseudoClass::focus_within},
    PseudoClassName{.name = "checked", .pseudo_class = PseudoClass::checked},
    PseudoClassName{.name = "root", .pseudo_class = PseudoClass::root},
    PseudoClassName{.name = "host", .pseudo_class = PseudoClass::host},
    PseudoClassName{.name = "first-child", .pseudo_class = PseudoClass::first_child},
    PseudoClassName{.name = "last-child", .pseudo_class = PseudoClass::last_child},
    PseudoClassName{.name = "only-child", .pseudo_class = PseudoClass::only_child},
    PseudoClassName{.name = "only-of-type", .pseudo_class = PseudoClass::only_of_type},
    PseudoClassName{.name = "empty", .pseudo_class = PseudoClass::empty},
    PseudoClassName{.name = "required", .pseudo_class = PseudoClass::required},
    PseudoClassName{.name = "optional", .pseudo_class = PseudoClass::optional},
    PseudoClassName{.name = "read-only", .pseudo_class = PseudoClass::read_only},
    PseudoClassName{.name = "read-write", .pseudo_class = PseudoClass::read_write},
    PseudoClassName{.name = "placeholder-shown", .pseudo_class = PseudoClass::placeholder_shown},
    PseudoClassName{.name = "indeterminate", .pseudo_class = PseudoClass::indeterminate},
    PseudoClassName{.name = "valid", .pseudo_class = PseudoClass::valid},
    PseudoClassName{.name = "invalid", .pseudo_class = PseudoClass::invalid},
};

// True for a pseudo-class that can come after a pseudo-element with states.
bool is_pointer_or_focus_state(PseudoClass pseudo_class) noexcept {
    return pseudo_class == PseudoClass::hover || pseudo_class == PseudoClass::active ||
           pseudo_class == PseudoClass::focus || pseudo_class == PseudoClass::focus_visible ||
           pseudo_class == PseudoClass::focus_within;
}

// The pseudo-classes that count siblings.
struct SiblingCountName {
    std::string_view name;
    SiblingCount count;
};

constexpr std::array counting_functions = {
    SiblingCountName{.name = "nth-child", .count = SiblingCount::child},
    SiblingCountName{.name = "nth-last-child", .count = SiblingCount::last_child},
    SiblingCountName{.name = "nth-of-type", .count = SiblingCount::of_type},
    SiblingCountName{.name = "nth-last-of-type", .count = SiblingCount::last_of_type},
};

// The pseudo-classes with a selector list.
struct ListTestName {
    std::string_view name;
    ListTest test;
};

constexpr std::array list_functions = {
    ListTestName{.name = "is", .test = ListTest::any},
    ListTestName{.name = "where", .test = ListTest::any_with_no_specificity},
    ListTestName{.name = "not", .test = ListTest::none},
    ListTestName{.name = "host", .test = ListTest::host},
};

// True when a selector that is not valid drops out of the list, and not the
// full rule.
bool is_forgiving(ListTest test) noexcept {
    return test == ListTest::any || test == ListTest::any_with_no_specificity;
}

// The item of `names` with the name `name` in any ASCII case, or null.
template <class Names>
const Names::value_type* find_name(const Names& names, std::string_view name) noexcept {
    for (const auto& known : names) {
        if (equals_ignoring_ascii_case(name, known.name)) {
            return &known;
        }
    }
    return nullptr;
}

// True for an attribute whose value compares in any ASCII case in an HTML
// document (HTML, "Case-sensitivity of selectors").
bool has_value_of_any_case(std::string_view attribute) noexcept {
    constexpr std::array<std::string_view, 46> names = {
        "accept",     "accept-charset", "align",     "alink",    "axis",     "bgcolor", "charset",
        "checked",    "clear",          "codetype",  "color",    "compact",  "declare", "defer",
        "dir",        "direction",      "disabled",  "enctype",  "face",     "frame",   "hreflang",
        "http-equiv", "lang",           "language",  "link",     "media",    "method",  "multiple",
        "nohref",     "noresize",       "noshade",   "nowrap",   "readonly", "rel",     "rev",
        "rules",      "scope",          "scrolling", "selected", "shape",    "target",  "text",
        "type",       "valign",         "valuetype", "vlink",
    };
    return std::ranges::any_of(names, [attribute](std::string_view name) noexcept {
        return equals_ignoring_ascii_case(attribute, name);
    });
}

// Why a text is not an integer.
enum class NotInteger : std::uint8_t {
    not_valid,
};

// The integer of `text`: a sign or none, then only digits. A number outside
// the 32-bit range becomes the nearest number in it.
std::expected<std::int32_t, NotInteger> parse_integer(std::string_view text) noexcept {
    const bool negative = text.starts_with('-');
    if (negative || text.starts_with('+')) {
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return std::unexpected(NotInteger::not_valid);
    }
    constexpr std::int64_t limit = std::numeric_limits<std::int32_t>::max();
    constexpr std::int64_t decimal = 10;
    std::int64_t value = 0;
    for (const char character : text) {
        if (!is_ascii_digit(character)) {
            return std::unexpected(NotInteger::not_valid);
        }
        value = std::min((value * decimal) + (character - '0'), limit);
    }
    return static_cast<std::int32_t>(negative ? -value : value);
}

// Reads the B of An+B. `rest` is the text after the 'n' in the same token,
// such as "-1" of "2n-1", and `after` are the tokens after it.
std::expected<std::int32_t, NotInteger> read_offset(std::string_view rest,
                                                    std::span<const Token> after) noexcept {
    after = trim_white_space(after);
    if (rest.size() > 1) {
        // "n-1": the token has all of the offset.
        if (!rest.starts_with('-') || !after.empty()) {
            return std::unexpected(NotInteger::not_valid);
        }
        return parse_integer(rest);
    }
    if (!rest.empty() && rest != "-") {
        return std::unexpected(NotInteger::not_valid);
    }
    // A sign that is not in the token of the number.
    bool has_sign = rest == "-";
    bool negative = has_sign;
    if (!has_sign && !after.empty() && (is_delim(after[0], '+') || is_delim(after[0], '-'))) {
        has_sign = true;
        negative = is_delim(after[0], '-');
        after = trim_white_space(after.subspan(1));
    }
    if (after.empty() && !has_sign) {
        return 0;
    }
    if (after.size() != 1 || after[0].type != TokenType::number) {
        return std::unexpected(NotInteger::not_valid);
    }
    // The number needs one sign, in its token or before it.
    const std::string_view text = after[0].text;
    if ((text.starts_with('+') || text.starts_with('-')) == has_sign) {
        return std::unexpected(NotInteger::not_valid);
    }
    return parse_integer(text).transform(
        [negative](std::int32_t value) noexcept { return negative ? -value : value; });
}

// The places step * n + offset of An+B, for each n of 0 or more.
struct Places {
    std::int32_t step;
    std::int32_t offset;
};

// Reads the argument of :nth-child(): odd, even, B or An+B (CSS Syntax 3,
// section 6).
std::expected<Places, NotInteger> read_places(std::span<const Token> argument) noexcept {
    constexpr std::unexpected not_valid(NotInteger::not_valid);
    if (argument.empty()) {
        return not_valid;
    }
    // A '+' can come before a name such as "n", with no white space.
    const bool plus = argument.size() > 1 && is_delim(argument[0], '+') &&
                      argument[1].type == TokenType::ident && !argument[1].value.starts_with('-');
    const Token& first = argument[plus ? 1 : 0];
    const std::span<const Token> after = argument.subspan(plus ? 2 : 1);
    if (!plus && after.empty() && (is_ident(first, "odd") || is_ident(first, "even"))) {
        return Places{.step = 2, .offset = is_ident(first, "odd") ? 1 : 0};
    }
    const auto places_of = [](std::int32_t step) noexcept {
        return
            [step](std::int32_t offset) noexcept { return Places{.step = step, .offset = offset}; };
    };
    if (first.type == TokenType::number && after.empty()) {
        return parse_integer(first.text).transform(places_of(0));
    }
    std::string_view name = first.value;
    std::int32_t step = 1;
    if (first.type == TokenType::dimension) {
        const std::expected<std::int32_t, NotInteger> value =
            parse_integer(first.text.substr(0, first.text.size() - name.size()));
        if (!value) {
            return not_valid;
        }
        step = *value;
    } else if (first.type != TokenType::ident) {
        return not_valid;
    } else if (name.starts_with('-')) {
        step = -1;
        name.remove_prefix(1);
    }
    if (name.empty() || to_ascii_lower(name[0]) != 'n') {
        return not_valid;
    }
    return read_offset(name.substr(1), after).transform(places_of(step));
}

constexpr std::uint32_t type_specificity = 1;
constexpr std::uint32_t class_specificity = 1U << specificity_bits;
constexpr std::uint32_t id_specificity = 1U << (2 * specificity_bits);

// The specificity that two parts of a selector have together.
std::uint32_t add_specificity(std::uint32_t left, std::uint32_t right) noexcept {
    std::uint32_t sum = 0;
    for (std::uint32_t shift = 0; shift <= 2 * specificity_bits; shift += specificity_bits) {
        const std::uint32_t part =
            ((left >> shift) & max_specificity_part) + ((right >> shift) & max_specificity_part);
        sum |= std::min(part, max_specificity_part) << shift;
    }
    return sum;
}

} // namespace

// Reads a style sheet from its tokens.
class StyleSheetParser {
  public:
    StyleSheetParser(StyleSheet& sheet, const DiagnosticSink& diagnostics,
                     const HostAllocator& allocator, rkui_memory_tag tag) noexcept
        : sheet_(&sheet), tokens_(sheet.tokens_.span()), diagnostics_(diagnostics),
          math_(allocator, tag) {}

    std::expected<void, Error> parse() noexcept {
        return parse_rules(TokenRange{.begin = 0, .end = tokens_.size()}, BlockContext());
    }

    // Reads all tokens as one selector list, into one rule with no
    // declarations. Gives false when the list is empty, not valid or not
    // supported.
    std::expected<bool, Error> parse_selector_query() noexcept {
        const TokenRange all = trim(tokens_, TokenRange{.begin = 0, .end = tokens_.size()});
        if (all.empty()) {
            return false;
        }
        const std::expected<bool, Error> parsed = parse_selector_list(all, BlockContext());
        if (!parsed || !*parsed) {
            return parsed;
        }
        return sheet_->rules_
            .push_back(Rule{
                .first_selector = first_selector_,
                .selector_count = selector_count_,
                .first_declaration = 0,
                .declaration_count = 0,
                .media_block = 0,
                .layer = 0,
            })
            .transform([] noexcept { return true; });
    }

  private:
    // The deepest nesting of blocks. A deeper rule is skipped, so that the
    // parser stays inside a small stack.
    static constexpr int max_block_depth = 16;

    // What the rules of a block get from the rules around the block.
    struct BlockContext {
        // The media block of the rules (its index plus one), or 0.
        std::uint32_t media_block = 0;
        // The layer of the rules (the index of its use plus one), or 0.
        std::uint32_t layer = 0;
        // The number of blocks around the rules.
        int depth = 0;
        // True in a style rule: the block can have declarations, and '&' is
        // the selector list of that rule.
        bool in_style_rule = false;
        std::uint32_t first_selector = 0;
        std::uint32_t selector_count = 0;
    };

    // Reads the rules of `range`: the full sheet, or the block of an at-rule
    // such as @media.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<void, Error> parse_rules(TokenRange range, const BlockContext& context) noexcept {
        DeclarationParser declarations(DeclarationSource::style_rule, tokens_, diagnostics_,
                                       sheet_->declarations_, math_);
        std::size_t index = range.begin;
        while (index < range.end) {
            const TokenType type = tokens_[index].type;
            if (type == TokenType::whitespace || type == TokenType::cdo || type == TokenType::cdc) {
                ++index;
                continue;
            }
            const TokenRange rest{.begin = index, .end = range.end};
            const std::expected<std::size_t, Error> next =
                type == TokenType::at_keyword ? parse_at_rule(rest, context, declarations)
                                              : parse_style_rule(rest, context);
            if (!next) {
                return std::unexpected(next.error());
            }
            index = *next;
        }
        return {};
    }

    // Reads the at-rule at the start of `range`, or skips it with a warning
    // when the library does not support it. Gives the index after it.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_at_rule(TokenRange range, const BlockContext& context,
                                                    DeclarationParser& declarations) noexcept {
        const Token& keyword = tokens_[range.begin];
        const bool is_font_face = equals_ignoring_ascii_case(keyword.value, "font-face");
        const bool is_property = equals_ignoring_ascii_case(keyword.value, "property");
        const bool is_keyframes = equals_ignoring_ascii_case(keyword.value, "keyframes");
        if (equals_ignoring_ascii_case(keyword.value, "media")) {
            return parse_media_rule(range, context);
        }
        if (equals_ignoring_ascii_case(keyword.value, "layer")) {
            return parse_layer_rule(range, context);
        }
        if (equals_ignoring_ascii_case(keyword.value, "supports")) {
            return parse_supports_rule(range, context);
        }
        if (context.in_style_rule && (is_font_face || is_property || is_keyframes)) {
            warn(keyword.position, MessageBuilder()
                                       .append("the at-rule '")
                                       .append(keyword.text)
                                       .append("' is not supported in a style rule")
                                       .view());
            return declarations.skip_block(range);
        }
        if (is_property) {
            return parse_property_rule(range, context);
        }
        if (is_keyframes) {
            return parse_keyframes_rule(range, context);
        }
        if (!is_font_face) {
            return declarations.skip_at_rule(range);
        }
        // An @font-face rule in an @media block applies at all viewport
        // sizes, so the library does not use it there.
        if (context.media_block != 0) {
            warn(keyword.position, "an @font-face rule in an @media rule is not "
                                   "supported: put it at the top of the style sheet");
            return declarations.skip_block(range);
        }
        return parse_font_face(range);
    }

    // The parts of an at-rule, such as "@media screen { ... }".
    struct AtRule {
        // The tokens between the keyword and the block, or the ';'.
        TokenRange prelude;
        // The content of the block, when has_block.
        TokenRange block;
        bool has_block;
        // The index after the rule.
        std::size_t end;
    };

    [[nodiscard]] AtRule read_at_rule(TokenRange range) const noexcept {
        const std::size_t open = find_semicolon_or_block(
            tokens_, TokenRange{.begin = range.begin + 1, .end = range.end});
        AtRule rule{
            .prelude = trim(tokens_, TokenRange{.begin = range.begin + 1, .end = open}),
            .block = {.begin = open, .end = open},
            .has_block = open != range.end && tokens_[open].type == TokenType::open_curly,
            .end = std::min(open + 1, range.end),
        };
        if (rule.has_block) {
            rule.end = std::min(block_end(tokens_, open), range.end);
            rule.block = content_of(open, rule.end);
        }
        return rule;
    }

    // The tokens in the block, the parentheses or the function that starts at
    // `open` and ends before `end`. The file can end before the '}' or ')'.
    [[nodiscard]] TokenRange content_of(std::size_t open, std::size_t end) const noexcept {
        const TokenType close = tokens_[open].type == TokenType::open_curly
                                    ? TokenType::close_curly
                                    : TokenType::close_paren;
        const bool closed = end - 1 != open && tokens_[end - 1].type == close;
        return TokenRange{.begin = open + 1, .end = closed ? end - 1 : end};
    }

    // Gives false, with a warning, when the block of the at-rule with the
    // keyword `keyword` is too deep.
    [[nodiscard]] bool check_depth(const Token& keyword,
                                   const BlockContext& context) const noexcept {
        if (context.depth < max_block_depth) {
            return true;
        }
        warn(keyword.position, MessageBuilder()
                                   .append("the ")
                                   .append(keyword.text)
                                   .append(" rule is nested too deep: it has no effect")
                                   .view());
        return false;
    }

    // Reads the style rule at the start of `range`, and gives the index after
    // it. A rule with no block ends the range.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_style_rule(TokenRange range,
                                                       const BlockContext& context) noexcept {
        const std::size_t open = find_top_level(tokens_, range, TokenType::open_curly);
        const TokenRange prelude = trim(tokens_, TokenRange{.begin = range.begin, .end = open});
        if (open == range.end) {
            warn(tokens_[prelude.begin].position, MessageBuilder()
                                                      .append("expected '{' after '")
                                                      .append(source_text(tokens_of(prelude)))
                                                      .append("'")
                                                      .view());
            return range.end;
        }
        const std::size_t end = std::min(block_end(tokens_, open), range.end);
        if (context.depth >= max_block_depth) {
            warn(tokens_[range.begin].position,
                 MessageBuilder()
                     .append("the rule '")
                     .append(source_text(tokens_of(prelude)))
                     .append("' is nested too deep: it has no effect")
                     .view());
            return end;
        }
        const std::expected<bool, Error> selectors =
            parse_selector_list(TokenRange{.begin = range.begin, .end = open}, context);
        if (!selectors) {
            return std::unexpected(selectors.error());
        }
        // A rule can have a valid list with no selector that can match: its
        // declarations have no use, so they also give no warnings.
        if (!*selectors || selector_count_ == 0) {
            return end;
        }
        BlockContext inner = context;
        inner.in_style_rule = true;
        inner.first_selector = first_selector_;
        inner.selector_count = selector_count_;
        ++inner.depth;
        if (const std::expected<void, Error> parsed =
                parse_style_block(content_of(open, end), inner);
            !parsed) {
            return std::unexpected(parsed.error());
        }
        return end;
    }

    void warn(SourcePosition position, std::string_view message) const noexcept {
        diagnostics_.report(Severity::warning, position, message);
    }

    // Reads an @font-face rule at the start of `range`, and gives the index
    // after it. A rule with no family does not go into the sheet.
    std::expected<std::size_t, Error> parse_font_face(TokenRange range) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block) {
            warn(keyword.position, "the @font-face rule has no block: it has no effect");
            return rule.end;
        }
        FontFaceRule face{
            .family = FontFamily(),
            .min_weight = normal_font_weight,
            .max_weight = normal_font_weight,
            .style = FontStyle::normal,
            .first_source = static_cast<std::uint32_t>(sheet_->font_sources_.size()),
            .source_count = 0,
            .position = keyword.position,
        };
        std::size_t index = rule.block.begin;
        while (index < rule.block.end) {
            const std::size_t stop = find_top_level(
                tokens_, TokenRange{.begin = index, .end = rule.block.end}, TokenType::semicolon);
            if (const std::expected<void, Error> read =
                    read_descriptor(trim(tokens_, TokenRange{.begin = index, .end = stop}), face);
                !read) {
                return std::unexpected(read.error());
            }
            index = stop + 1;
        }
        face.source_count =
            static_cast<std::uint32_t>(sheet_->font_sources_.size()) - face.first_source;
        if (face.family.word_count == 0) {
            warn(keyword.position, "the @font-face rule has no font-family: it has no effect");
            sheet_->font_sources_.truncate(face.first_source);
            return rule.end;
        }
        if (const std::expected<void, Error> added = sheet_->font_faces_.push_back(face); !added) {
            return std::unexpected(added.error());
        }
        return rule.end;
    }

    // Finds the value of the descriptor `range` of an at-rule, such as
    // "inherits: false". Gives false, with a warning that has `example`, when
    // `range` is not a descriptor. `range` is not empty.
    [[nodiscard]] bool find_descriptor_value(TokenRange range, std::string_view example,
                                             TokenRange& value) const noexcept {
        const Token& name = tokens_[range.begin];
        const std::size_t colon = find_top_level(tokens_, range, TokenType::colon);
        if (name.type != TokenType::ident || colon == range.end ||
            !trim(tokens_, TokenRange{.begin = range.begin + 1, .end = colon}).empty()) {
            warn(name.position, MessageBuilder()
                                    .append("expected a descriptor such as '")
                                    .append(example)
                                    .append("'")
                                    .view());
            return false;
        }
        value = trim(tokens_, TokenRange{.begin = colon + 1, .end = range.end});
        return true;
    }

    // Reads an @property rule at the start of `range`, and gives the index
    // after it. A rule that is not valid does not go into the sheet.
    std::expected<std::size_t, Error> parse_property_rule(TokenRange range,
                                                          const BlockContext& context) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block) {
            warn(keyword.position, "the @property rule has no block: it has no effect");
            return rule.end;
        }
        const Token& name = tokens_[rule.prelude.begin];
        if (rule.prelude.end != rule.prelude.begin + 1 || name.type != TokenType::ident ||
            !name.value.starts_with("--") || name.value.size() == 2) {
            warn(keyword.position, "the @property rule needs one name that starts with '--': it "
                                   "has no effect");
            return rule.end;
        }
        PropertyDescriptors read;
        for (std::size_t index = rule.block.begin; index < rule.block.end;) {
            const std::size_t stop = find_top_level(
                tokens_, TokenRange{.begin = index, .end = rule.block.end}, TokenType::semicolon);
            read_property_descriptor(trim(tokens_, TokenRange{.begin = index, .end = stop}), read);
            index = stop + 1;
        }
        if (read.start_value_not_valid) {
            return rule.end;
        }
        // Only the syntax "*" accepts an empty value, or none.
        if (!read.has_syntax || !read.has_inherits ||
            (!read.any_syntax && read.start_value.empty())) {
            warn(keyword.position, "the @property rule needs syntax, inherits and, when its syntax "
                                   "is not '*', initial-value: it has no effect");
            return rule.end;
        }
        if (read.zero_is_length && read.start_value.end == read.start_value.begin + 1) {
            // A minifier writes 0px as 0. Only this rule uses the token.
            Token& value = sheet_->tokens_[read.start_value.begin];
            if (value.type == TokenType::number && value.number == 0.0) {
                value.type = TokenType::dimension;
                value.text = "0px";
                value.value = "px";
            }
        }
        return sheet_->property_rules_
            .push_back(PropertyRule{
                .name = name.value,
                .inherits = read.inherits,
                .any_syntax = read.any_syntax,
                .has_start_value = read.has_start_value,
                .first_token = static_cast<std::uint32_t>(read.start_value.begin),
                .token_count =
                    static_cast<std::uint32_t>(read.start_value.end - read.start_value.begin),
                .media_block = context.media_block,
                .layer = context.layer,
            })
            .transform([&rule] noexcept { return rule.end; });
    }

    // Reads an @keyframes rule at the start of `range`, and gives the index
    // after it. A keyframe that is not valid does not go into the rule.
    std::expected<std::size_t, Error> parse_keyframes_rule(TokenRange range,
                                                           const BlockContext& context) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block) {
            warn(keyword.position, "the @keyframes rule has no block: it has no effect");
            return rule.end;
        }
        const std::string_view name = rule.prelude.end == rule.prelude.begin + 1
                                          ? keyframes_name(tokens_[rule.prelude.begin])
                                          : std::string_view();
        if (name.empty()) {
            warn(keyword.position, "the @keyframes rule needs one name that is not a keyword such "
                                   "as none or inherit: it has no effect");
            return rule.end;
        }
        DeclarationParser declarations(DeclarationSource::keyframe, tokens_, diagnostics_,
                                       sheet_->declarations_, math_);
        const auto first = static_cast<std::uint32_t>(sheet_->keyframes_.size());
        for (std::size_t index = rule.block.begin; index < rule.block.end;) {
            const TokenRange rest =
                trim(tokens_, TokenRange{.begin = index, .end = rule.block.end});
            if (rest.empty()) {
                break;
            }
            if (tokens_[rest.begin].type == TokenType::at_keyword) {
                index = declarations.skip_at_rule(rest);
                continue;
            }
            const std::expected<std::size_t, Error> next = parse_keyframe(rest, declarations);
            if (!next) {
                return next;
            }
            index = *next;
        }
        return sheet_->keyframes_rules_
            .push_back(KeyframesRule{
                .name = name,
                .first_keyframe = first,
                .keyframe_count = static_cast<std::uint32_t>(sheet_->keyframes_.size()) - first,
                .media_block = context.media_block,
                .layer = context.layer,
            })
            .transform([&rule] noexcept { return rule.end; });
    }

    // Reads the keyframe at the start of `range`, such as "50% { width: 1px }",
    // and gives the index after it.
    std::expected<std::size_t, Error> parse_keyframe(TokenRange range,
                                                     DeclarationParser& declarations) noexcept {
        const std::size_t open = find_top_level(tokens_, range, TokenType::open_curly);
        const std::size_t end =
            open == range.end ? range.end : std::min(block_end(tokens_, open), range.end);
        const std::span<const Token> selector =
            tokens_of(trim(tokens_, TokenRange{.begin = range.begin, .end = open}));
        const std::size_t first_keyframe = sheet_->keyframes_.size();
        const std::expected<bool, Error> valid = parse_keyframe_selector(selector);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        if (!*valid || open == range.end) {
            sheet_->keyframes_.truncate(first_keyframe);
            MessageBuilder message;
            message.append("the keyframe selector '");
            write_tokens(selector, message);
            message.append("' is not valid: use from, to, or percentages from 0% to 100%, "
                           "separated by commas");
            warn(tokens_[range.begin].position, message.view());
            return end;
        }
        const auto first = static_cast<std::uint32_t>(sheet_->declarations_.size());
        if (const std::expected<std::size_t, Error> parsed =
                declarations.parse(content_of(open, end));
            !parsed) {
            return parsed;
        }
        const auto count = static_cast<std::uint32_t>(sheet_->declarations_.size()) - first;
        for (Keyframe& keyframe : sheet_->keyframes_.span().subspan(first_keyframe)) {
            keyframe.first_declaration = first;
            keyframe.declaration_count = count;
        }
        return end;
    }

    // Adds a keyframe with no declarations for each place of a keyframe
    // selector. Gives false when the selector is not valid.
    std::expected<bool, Error> parse_keyframe_selector(std::span<const Token> selector) noexcept {
        constexpr double percent = 100.0;
        bool needs_place = true;
        for (const Token& token : selector) {
            if (token.type == TokenType::whitespace) {
                continue;
            }
            if (!needs_place) {
                if (token.type != TokenType::comma) {
                    return false;
                }
                needs_place = true;
                continue;
            }
            double place = 0.0;
            if (is_ident(token, "to")) {
                place = percent;
            } else if (token.type == TokenType::percentage) {
                place = token.number;
            } else if (!is_ident(token, "from")) {
                return false;
            }
            if (place < 0.0 || place > percent) {
                return false;
            }
            if (const std::expected<void, Error> added = sheet_->keyframes_.push_back(Keyframe{
                    .offset = static_cast<float>(place / percent),
                    .first_declaration = 0,
                    .declaration_count = 0,
                });
                !added) {
                return std::unexpected(added.error());
            }
            needs_place = false;
        }
        return !needs_place;
    }

    // The descriptors of an @property rule.
    struct PropertyDescriptors {
        bool has_syntax = false;
        bool any_syntax = false;
        // A 0 with no unit is a length in this syntax, and not a number.
        bool zero_is_length = false;
        bool has_inherits = false;
        bool inherits = false;
        bool has_start_value = false;
        // The start value makes the full rule not valid, as in Chrome.
        bool start_value_not_valid = false;
        TokenRange start_value{.begin = 0, .end = 0};
    };

    // True for the syntax "*", also with white space around it.
    static bool is_any_syntax(std::string_view syntax) noexcept {
        const std::size_t star = syntax.find('*');
        return star != std::string_view::npos &&
               std::ranges::all_of(syntax.substr(0, star), is_white_space) &&
               std::ranges::all_of(syntax.substr(star + 1), is_white_space);
    }

    // Reads one descriptor of an @property rule into `read`. The library does
    // not check the start value against the syntax.
    void read_property_descriptor(TokenRange range, PropertyDescriptors& read) const noexcept {
        TokenRange value_range{.begin = 0, .end = 0};
        if (range.empty() || !find_descriptor_value(range, "inherits: false", value_range)) {
            return;
        }
        const Token& name = tokens_[range.begin];
        const std::span<const Token> value = tokens_of(value_range);
        bool valid = value.size() == 1;
        if (equals_ignoring_ascii_case(name.value, "syntax")) {
            valid = valid && value[0].type == TokenType::string && !value[0].value.empty();
            if (valid) {
                read.has_syntax = true;
                const std::string_view syntax = value[0].value;
                read.any_syntax = is_any_syntax(syntax);
                read.zero_is_length = syntax.find("<length") <
                                      std::min(syntax.find("<number"), syntax.find("<integer"));
            }
        } else if (equals_ignoring_ascii_case(name.value, "inherits")) {
            valid = valid && (is_ident(value[0], "true") || is_ident(value[0], "false"));
            if (valid) {
                read.has_inherits = true;
                read.inherits = is_ident(value[0], "true");
            }
        } else if (equals_ignoring_ascii_case(name.value, "initial-value")) {
            valid = std::ranges::none_of(
                value, [](const Token& token) noexcept { return is_delim(token, '!'); });
            if (valid) {
                valid = !has_var(value) && css_wide_keyword(value) == CssWideKeyword::none;
                read.start_value_not_valid = !valid;
                read.has_start_value = true;
                read.start_value = value_range;
            }
        } else {
            warn(name.position, MessageBuilder()
                                    .append("the @property descriptor '")
                                    .append(name.text)
                                    .append("' is not supported")
                                    .view());
            return;
        }
        if (!valid) {
            const SourcePosition position = value.empty() ? name.position : value.front().position;
            warn_descriptor(name, value, position, "@property");
        }
    }

    // The warning for a value that a descriptor does not accept.
    void warn_descriptor(const Token& name, std::span<const Token> value, SourcePosition position,
                         std::string_view rule) const noexcept {
        MessageBuilder message;
        message.append("the value '");
        write_tokens(value, message);
        message.append("' of the ")
            .append(rule)
            .append(" descriptor '")
            .append(name.text)
            .append("' is not valid");
        warn(position, message.view());
    }

    // Reads one descriptor of an @font-face rule, such as "src: url(a.ttf)".
    std::expected<void, Error> read_descriptor(TokenRange range, FontFaceRule& face) noexcept {
        if (range.empty()) {
            return {};
        }
        const Token& name = tokens_[range.begin];
        const std::size_t colon = find_top_level(tokens_, range, TokenType::colon);
        TokenRange value_range{.begin = 0, .end = 0};
        if (!find_descriptor_value(range, "src: url(font.ttf)", value_range)) {
            return {};
        }
        const std::span<const Token> value = tokens_of(value_range);
        const SourcePosition position =
            value.empty() ? tokens_[colon].position : value.front().position;
        bool valid = !value.empty();
        if (equals_ignoring_ascii_case(name.value, "font-family")) {
            Style scratch;
            valid =
                valid &&
                apply_value(Property::font_family, value, ValueContext(), scratch).has_value() &&
                scratch.font_family_count == 1 && !is_generic_family(scratch.font_families[0]);
            if (valid) {
                face.family = scratch.font_families[0];
            }
        } else if (equals_ignoring_ascii_case(name.value, "src")) {
            return read_sources(value, position);
        } else if (equals_ignoring_ascii_case(name.value, "font-weight")) {
            valid = valid && read_weight_range(value, face);
        } else if (equals_ignoring_ascii_case(name.value, "font-style")) {
            valid = valid && read_face_style(value, face);
        } else if (equals_ignoring_ascii_case(name.value, "font-display")) {
            // The library loads all fonts with the document, so the display
            // policy has no effect.
            return {};
        } else {
            warn(name.position, MessageBuilder()
                                    .append("the @font-face descriptor '")
                                    .append(name.text)
                                    .append("' is not supported")
                                    .view());
            return {};
        }
        if (!valid) {
            warn_descriptor(name, value, position, "@font-face");
        }
        return {};
    }

    // font-weight of @font-face: normal, bold or a number, or two of them for
    // a range.
    static bool read_weight_range(std::span<const Token> value, FontFaceRule& face) noexcept {
        std::array<float, 2> weights{};
        std::size_t count = 0;
        for (const Token& token : value) {
            if (token.type == TokenType::whitespace) {
                continue;
            }
            if (count == weights.size()) {
                return false;
            }
            float weight = 0.0F;
            if (is_ident(token, "normal")) {
                weight = normal_font_weight;
            } else if (is_ident(token, "bold")) {
                weight = bold_font_weight;
            } else if (token.type == TokenType::number &&
                       token.number >= static_cast<double>(min_font_weight) &&
                       token.number <= static_cast<double>(max_font_weight)) {
                weight = static_cast<float>(token.number);
            } else {
                return false;
            }
            weights.at(count++) = weight;
        }
        face.min_weight = weights[0];
        face.max_weight = count == 2 ? weights[1] : weights[0];
        if (face.min_weight > face.max_weight) {
            std::swap(face.min_weight, face.max_weight);
        }
        return true;
    }

    // font-style of @font-face: normal, italic, or oblique with angles that
    // the library does not use.
    static bool read_face_style(std::span<const Token> value, FontFaceRule& face) noexcept {
        const TokenRange all = trim(value, TokenRange{.begin = 0, .end = value.size()});
        const Token& first = value[all.begin];
        if (is_ident(first, "normal") || is_ident(first, "italic")) {
            face.style = is_ident(first, "normal") ? FontStyle::normal : FontStyle::italic;
            return all.end == all.begin + 1;
        }
        if (!is_ident(first, "oblique")) {
            return false;
        }
        for (std::size_t index = all.begin + 1; index < all.end; ++index) {
            const Token& token = value[index];
            if (token.type != TokenType::whitespace &&
                (token.type != TokenType::dimension ||
                 !equals_ignoring_ascii_case(token.value, "deg"))) {
                return false;
            }
        }
        face.style = FontStyle::oblique;
        return true;
    }

    // The src list of @font-face: entries separated by commas. The library
    // keeps each url() with no format() or with the format truetype or
    // opentype. It skips local() and other formats with no warning, as a
    // browser skips a format that it does not support.
    std::expected<void, Error> read_sources(std::span<const Token> value,
                                            SourcePosition position) noexcept {
        std::size_t index = 0;
        while (index < value.size()) {
            const std::size_t comma = find_top_level(
                value, TokenRange{.begin = index, .end = value.size()}, TokenType::comma);
            const TokenRange entry = trim(value, TokenRange{.begin = index, .end = comma});
            index = comma + 1;
            if (entry.empty()) {
                warn(position, "the src of the @font-face rule has an empty entry");
                continue;
            }
            const Token& first = value[entry.begin];
            std::string_view url;
            std::size_t next = entry.begin + 1;
            if (first.type == TokenType::url) {
                url = first.value;
            } else if (first.type == TokenType::function &&
                       equals_ignoring_ascii_case(first.value, "url")) {
                const TokenRange inside = trim(value, TokenRange{
                                                          .begin = entry.begin + 1,
                                                          .end = block_end(value, entry.begin) - 1,
                                                      });
                if (inside.end != inside.begin + 1 ||
                    value[inside.begin].type != TokenType::string) {
                    warn(first.position, "the url() of the @font-face rule is not valid");
                    continue;
                }
                url = value[inside.begin].value;
                next = block_end(value, entry.begin);
            } else if (first.type == TokenType::function &&
                       equals_ignoring_ascii_case(first.value, "local")) {
                // The library has no OS fonts.
                continue;
            } else {
                warn(first.position, "an src entry of the @font-face rule must start with url()");
                continue;
            }
            if (!supported_format(value, TokenRange{.begin = next, .end = entry.end})) {
                continue;
            }
            if (const std::expected<void, Error> added = sheet_->font_sources_.push_back(
                    FontSource{.url = url, .position = first.position});
                !added) {
                return added;
            }
        }
        return {};
    }

    // True when the tokens after the url() of an src entry are empty or a
    // format() of truetype or opentype.
    static bool supported_format(std::span<const Token> value, TokenRange range) noexcept {
        const TokenRange rest = trim(value, range);
        if (rest.empty()) {
            return true;
        }
        const Token& format = value[rest.begin];
        if (format.type != TokenType::function ||
            !equals_ignoring_ascii_case(format.value, "format") ||
            block_end(value, rest.begin) != rest.end) {
            return false;
        }
        const TokenRange inside =
            trim(value, TokenRange{.begin = rest.begin + 1, .end = rest.end - 1});
        if (inside.end != inside.begin + 1) {
            return false;
        }
        const Token& name = value[inside.begin];
        if (name.type != TokenType::string && name.type != TokenType::ident) {
            return false;
        }
        return equals_ignoring_ascii_case(name.value, "truetype") ||
               equals_ignoring_ascii_case(name.value, "opentype");
    }

    // Reads an @media rule at the start of `range`: its query list and the
    // rules of its block. Gives the index after the rule.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_media_rule(TokenRange range,
                                                       const BlockContext& context) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block) {
            warn(keyword.position, "the @media rule has no block: it has no effect");
            return rule.end;
        }
        if (!check_depth(keyword, context)) {
            return rule.end;
        }
        const std::expected<std::uint32_t, Error> root = parse_media_query_list(
            tokens_of(rule.prelude), keyword.position, sheet_->media_nodes_, diagnostics_);
        if (!root) {
            return std::unexpected(root.error());
        }
        if (const std::expected<void, Error> added = sheet_->media_blocks_.push_back(
                MediaBlock{.root = *root, .parent = context.media_block});
            !added) {
            return std::unexpected(added.error());
        }
        BlockContext inner = context;
        inner.media_block = static_cast<std::uint32_t>(sheet_->media_blocks_.size());
        return parse_block(rule, inner);
    }

    // Reads an @supports rule at the start of `range`: its block, when its
    // condition is true. Gives the index after the rule.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_supports_rule(TokenRange range,
                                                          const BlockContext& context) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block || rule.prelude.empty()) {
            warn(keyword.position, rule.has_block
                                       ? "the @supports rule has no condition: it has no effect"
                                       : "the @supports rule has no block: it has no effect");
            return rule.end;
        }
        const std::expected<bool, Error> supported = read_condition(rule.prelude, 0);
        if (!supported) {
            return std::unexpected(supported.error());
        }
        if (!*supported || !check_depth(keyword, context)) {
            return rule.end;
        }
        return parse_block(rule, context);
    }

    // The deepest nesting of parentheses in an @supports condition.
    static constexpr int max_condition_depth = 32;

    // Gives the answer of an @supports condition: "not" with a part in
    // parentheses, or such parts with "and" or with "or" between them. In
    // parentheses, `depth` is more than 0, and it can also be a declaration.
    // Each part of the condition with a mistake is false and gives a warning.
    // `range` has no white space at its ends, and is not empty.
    // NOLINTNEXTLINE(misc-no-recursion): max_condition_depth limits the depth.
    std::expected<bool, Error> read_condition(TokenRange range, int depth) noexcept {
        if (depth > max_condition_depth) {
            return condition_mistake(range);
        }
        const std::size_t next =
            trim(tokens_, TokenRange{.begin = range.begin + 1, .end = range.end}).begin;
        if (depth > 0 && tokens_[range.begin].type == TokenType::ident && next < range.end &&
            tokens_[next].type == TokenType::colon) {
            return supports_declaration(range);
        }
        return read_condition_parts(range, depth);
    }

    // Gives the answer of the parts in parentheses of an @supports condition.
    // The rest is as for read_condition().
    // NOLINTNEXTLINE(misc-no-recursion): max_condition_depth limits the depth.
    std::expected<bool, Error> read_condition_parts(TokenRange range, int depth) noexcept {
        const auto skip_white_space = [this, range](std::size_t index) noexcept {
            return trim(tokens_, TokenRange{.begin = index, .end = range.end}).begin;
        };
        std::size_t index = range.begin;
        const bool negated = is_ident(tokens_[index], "not");
        if (negated) {
            index = skip_white_space(index + 1);
        }
        // The word between the parts: all of them must be the same.
        std::string_view word;
        bool result = true;
        while (true) {
            const TokenType type = index == range.end ? TokenType::whitespace : tokens_[index].type;
            if (type != TokenType::open_paren && type != TokenType::function) {
                return condition_mistake(TokenRange{
                    .begin = index == range.end ? range.begin : index,
                    .end = range.end,
                });
            }
            const std::expected<bool, Error> part = read_condition_part(range, index, depth);
            if (!part) {
                return part;
            }
            result = word == "or" ? result || *part : result && *part;
            index = skip_white_space(index);
            if (index == range.end) {
                return result != negated;
            }
            std::string_view next_word;
            if (is_ident(tokens_[index], "and")) {
                next_word = "and";
            } else if (is_ident(tokens_[index], "or")) {
                next_word = "or";
            }
            const std::size_t after_word = skip_white_space(index + 1);
            if (next_word.empty() || negated || (!word.empty() && word != next_word) ||
                after_word == range.end) {
                return condition_mistake(TokenRange{.begin = index, .end = range.end});
            }
            word = next_word;
            index = after_word;
        }
    }

    // Gives false, with a warning for the part `range` of an @supports
    // condition.
    [[nodiscard]] bool condition_mistake(TokenRange range) const noexcept {
        warn(tokens_[range.begin].position,
             MessageBuilder()
                 .append("the part '")
                 .append(source_text(tokens_of(range)))
                 .append("' of the @supports condition is not valid: it is false")
                 .view());
        return false;
    }

    // Reads the part of an @supports condition at `index`, which is a
    // condition in parentheses or a function such as selector(), and moves
    // `index` after it.
    // NOLINTNEXTLINE(misc-no-recursion): max_condition_depth limits the depth.
    std::expected<bool, Error> read_condition_part(TokenRange range, std::size_t& index,
                                                   int depth) noexcept {
        const std::size_t open = index;
        const Token& first = tokens_[open];
        index = std::min(block_end(tokens_.first(range.end), open), range.end);
        const TokenRange part{.begin = open, .end = index};
        const TokenRange content = trim(tokens_, content_of(open, index));
        const bool is_function = first.type == TokenType::function;
        // A browser has these tests for the formats of web fonts.
        if (is_function && (equals_ignoring_ascii_case(first.value, "font-tech") ||
                            equals_ignoring_ascii_case(first.value, "font-format"))) {
            return false;
        }
        if (content.empty() ||
            (is_function && !equals_ignoring_ascii_case(first.value, "selector"))) {
            return condition_mistake(part);
        }
        return is_function ? supports_selector(content) : read_condition(content, depth + 1);
    }

    // True when the library supports the declaration `range`: it uses the
    // declaration with no warning.
    std::expected<bool, Error> supports_declaration(TokenRange range) noexcept {
        if (find_top_level(tokens_, range, TokenType::semicolon) != range.end) {
            return condition_mistake(range);
        }
        bool warned = false;
        const DiagnosticSink sink(
            [](void* user_data, const Diagnostic& /*diagnostic*/) noexcept {
                *static_cast<bool*>(user_data) = true;
            },
            &warned);
        // The declaration goes into the list of the sheet only for this test.
        const std::size_t count = sheet_->declarations_.size();
        const std::expected<void, Error> parsed =
            DeclarationParser(DeclarationSource::style_rule, tokens_, sink, sheet_->declarations_,
                              math_)
                .parse_declaration(range);
        sheet_->declarations_.truncate(count);
        return parsed.transform([&warned] noexcept { return !warned; });
    }

    // True when the library supports the selector `range`, with all of its
    // parts.
    std::expected<bool, Error> supports_selector(TokenRange range) noexcept {
        const ListEnd start = list_end();
        pseudo_element_ = TokenRange{.begin = 0, .end = 0};
        skipped_ = TokenRange{.begin = 0, .end = 0};
        // '&' is valid, but a relative selector such as "> a" is not.
        set_nesting(BlockContext());
        const std::expected<bool, Error> parsed = read_list(range, false, 0);
        cut(start);
        return parsed.transform([this](bool valid) noexcept {
            return valid && list_size_ == 1 && pseudo_element_.empty() && skipped_.empty();
        });
    }

    // Reads the block of `rule`. `context` is the context around the rule,
    // with the part of the rule itself. Gives the index after the rule.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_block(const AtRule& rule,
                                                  BlockContext context) noexcept {
        ++context.depth;
        if (const std::expected<void, Error> parsed = context.in_style_rule
                                                          ? parse_style_block(rule.block, context)
                                                          : parse_rules(rule.block, context);
            !parsed) {
            return std::unexpected(parsed.error());
        }
        return rule.end;
    }

    // Reads the block of a style rule, or of an at-rule in one: declarations
    // and nested rules. The declarations between two nested rules make a rule
    // of their own, with the selectors of `context`, so that the order of the
    // rules is the order in the text.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<void, Error> parse_style_block(TokenRange range,
                                                 const BlockContext& context) noexcept {
        DeclarationParser declarations(DeclarationSource::style_rule, tokens_, diagnostics_,
                                       sheet_->declarations_, math_);
        std::size_t index = range.begin;
        while (true) {
            const auto first = static_cast<std::uint32_t>(sheet_->declarations_.size());
            std::expected<std::size_t, Error> next =
                declarations.parse(TokenRange{.begin = index, .end = range.end});
            if (!next) {
                return std::unexpected(next.error());
            }
            const auto count = static_cast<std::uint32_t>(sheet_->declarations_.size()) - first;
            if (count != 0) {
                if (const std::expected<void, Error> added = sheet_->rules_.push_back(Rule{
                        .first_selector = context.first_selector,
                        .selector_count = context.selector_count,
                        .first_declaration = first,
                        .declaration_count = count,
                        .media_block = context.media_block,
                        .layer = context.layer,
                    });
                    !added) {
                    return added;
                }
            }
            if (*next == range.end) {
                return {};
            }
            const TokenRange rest{.begin = *next, .end = range.end};
            next = tokens_[rest.begin].type == TokenType::at_keyword
                       ? parse_at_rule(rest, context, declarations)
                       : parse_style_rule(rest, context);
            if (!next) {
                return std::unexpected(next.error());
            }
            index = *next;
        }
    }

    // Reads an @layer rule at the start of `range`: a statement with names, or
    // a block with one name or none. Gives the index after the rule.
    // NOLINTNEXTLINE(misc-no-recursion): max_block_depth limits the depth.
    std::expected<std::size_t, Error> parse_layer_rule(TokenRange range,
                                                       const BlockContext& context) noexcept {
        const Token& keyword = tokens_[range.begin];
        const AtRule rule = read_at_rule(range);
        if (!rule.has_block && rule.prelude.empty()) {
            warn(keyword.position, "the @layer rule has no name and no block: it has no effect");
            return rule.end;
        }
        if (!rule.has_block && context.in_style_rule) {
            warn(keyword.position, "an @layer rule with no block has no effect in a style rule");
            return rule.end;
        }
        if (rule.has_block && !check_depth(keyword, context)) {
            return rule.end;
        }
        if (!has_layer_names(rule)) {
            warn(keyword.position,
                 MessageBuilder()
                     .append("the @layer rule with '")
                     .append(source_text(tokens_of(rule.prelude)))
                     .append(rule.has_block ? "' is not valid: use one name, such as a or a.b"
                                            : "' is not valid: use names, such as a, a.b")
                     .view());
            return rule.end;
        }
        // A block with no name has one item, which is empty.
        BlockContext inner = context;
        for (std::size_t index = rule.prelude.begin; index <= rule.prelude.end;) {
            const std::expected<std::uint32_t, Error> layer =
                add_layer(next_item(rule.prelude, index), context);
            if (!layer) {
                return std::unexpected(layer.error());
            }
            inner.layer = *layer;
        }
        return rule.has_block ? parse_block(rule, inner)
                              : std::expected<std::size_t, Error>(rule.end);
    }

    // True when the names of an @layer rule are valid: a block has one name or
    // none, and a statement has a list.
    [[nodiscard]] bool has_layer_names(const AtRule& rule) const noexcept {
        if (rule.has_block) {
            return rule.prelude.empty() || is_layer_name(rule.prelude);
        }
        std::size_t index = rule.prelude.begin;
        while (index <= rule.prelude.end) {
            if (!is_layer_name(next_item(rule.prelude, index))) {
                return false;
            }
        }
        return true;
    }

    // True for a layer name such as "a" or "a.b", with no white space in it.
    [[nodiscard]] bool is_layer_name(TokenRange range) const noexcept {
        const std::size_t count = range.end - range.begin;
        for (std::size_t offset = 0; offset < count; ++offset) {
            const Token& token = tokens_[range.begin + offset];
            if (offset % 2 == 0 ? token.type != TokenType::ident : !is_delim(token, '.')) {
                return false;
            }
        }
        return count % 2 == 1;
    }

    // Adds a use for each part of the layer name `name`, or one use with no
    // name when it is empty. Gives the last use (its index plus one).
    std::expected<std::uint32_t, Error> add_layer(TokenRange name,
                                                  const BlockContext& context) noexcept {
        std::uint32_t layer = context.layer;
        // The next part is after the '.'.
        const std::size_t end = name.empty() ? name.begin + 1 : name.end;
        for (std::size_t index = name.begin; index < end; index += 2) {
            if (const std::expected<void, Error> added = sheet_->layer_uses_.push_back(LayerUse{
                    .name = name.empty() ? std::string_view() : tokens_[index].value,
                    .parent = layer,
                    .media_block = context.media_block,
                });
                !added) {
                return std::unexpected(added.error());
            }
            layer = static_cast<std::uint32_t>(sheet_->layer_uses_.size());
        }
        return layer;
    }

    // Reads the selector list of a rule in `context`. Gives false, with a warning, when a
    // selector is not valid or not supported: then a browser drops the full
    // rule. When no element can match a selector of the list, the list does
    // not go into the sheet, and selector_count_ is 0.
    std::expected<bool, Error> parse_selector_list(TokenRange range,
                                                   const BlockContext& context) noexcept {
        set_nesting(context);
        first_selector_ = static_cast<std::uint32_t>(sheet_->selectors_.size());
        selector_count_ = 0;
        pseudo_element_ = TokenRange{.begin = 0, .end = 0};
        skipped_ = TokenRange{.begin = 0, .end = 0};
        const ListEnd start = list_end();
        const TokenRange all = trim(tokens_, range);
        if (all.empty()) {
            diagnostics_.report(Severity::warning, tokens_[range.end].position,
                                "expected a selector before '{'");
            return false;
        }
        const std::expected<bool, Error> parsed = read_list(all, false, 0);
        if (!parsed) {
            cut(start);
            return parsed;
        }
        if (!*parsed) {
            warn_selector(failed_.empty() ? all : failed_,
                          "' is not supported: the rule has no effect");
            cut(start);
            return false;
        }
        if (!pseudo_element_.empty()) {
            warn(tokens_[pseudo_element_.begin].position,
                 MessageBuilder()
                     .append("the pseudo-element '")
                     .append(source_text(tokens_of(pseudo_element_)))
                     .append("' is not supported yet")
                     .view());
        }
        if (!skipped_.empty()) {
            warn_selector(skipped_, "' is not supported: it matches nothing");
        }
        if (std::ranges::all_of(
                sheet_->selectors_.span().subspan(first_selector_, list_size_),
                [](const Selector& each) noexcept { return each.matches_nothing; })) {
            cut(start);
            return true;
        }
        selector_count_ = list_size_;
        note_tests(start.simple_selectors);
        return true;
    }

    // Sets the meaning of '&' in the next selectors.
    void set_nesting(const BlockContext& context) noexcept {
        is_nested_ = context.in_style_rule;
        nesting_ =
            SimpleSelector{.kind = SimpleSelectorKind::selector_list, .name = {}, .value = {}};
        nesting_.list_test = ListTest::nesting;
        nesting_.first_selector = context.first_selector;
        nesting_.selector_count = context.selector_count;
        if (!is_nested_) {
            nesting_.kind = SimpleSelectorKind::pseudo_class;
            nesting_.pseudo_class = PseudoClass::top_level_nesting;
        }
    }

    // Tells the sheet what the simple selectors from `first` on test.
    void note_tests(std::size_t first) noexcept {
        for (const SimpleSelector& simple : sheet_->simple_selectors_.span().subspan(first)) {
            const bool pseudo = simple.kind == SimpleSelectorKind::pseudo_class;
            if (simple.kind == SimpleSelectorKind::position ||
                (pseudo && simple.pseudo_class == PseudoClass::only_of_type)) {
                sheet_->tests_places_ = true;
            }
            if (pseudo && simple.pseudo_class == PseudoClass::empty) {
                sheet_->tests_empty_ = true;
            }
        }
    }

    [[nodiscard]] std::span<const Token> tokens_of(TokenRange range) const noexcept {
        return tokens_.subspan(range.begin, range.end - range.begin);
    }

    void warn_selector(TokenRange selector, std::string_view problem) const noexcept {
        warn(tokens_[selector.begin].position, MessageBuilder()
                                                   .append("the selector '")
                                                   .append(source_text(tokens_of(selector)))
                                                   .append(problem)
                                                   .view());
    }

    // The sizes of the selector arrays of the sheet.
    struct ListEnd {
        std::size_t selectors;
        std::size_t compounds;
        std::size_t simple_selectors;
    };

    [[nodiscard]] ListEnd list_end() const noexcept {
        return ListEnd{
            .selectors = sheet_->selectors_.size(),
            .compounds = sheet_->compounds_.size(),
            .simple_selectors = sheet_->simple_selectors_.size(),
        };
    }

    // Removes all that came into the selector arrays after `end`.
    void cut(const ListEnd& end) noexcept {
        sheet_->selectors_.truncate(end.selectors);
        sheet_->compounds_.truncate(end.compounds);
        sheet_->simple_selectors_.truncate(end.simple_selectors);
    }

    // The item of the list `all` that starts at `index`. Moves `index` to
    // the next item, or past the end of `all` after the last one.
    [[nodiscard]] TokenRange next_item(TokenRange all, std::size_t& index) const noexcept {
        const std::size_t comma =
            find_top_level(tokens_, TokenRange{.begin = index, .end = all.end}, TokenType::comma);
        const TokenRange item = trim(tokens_, TokenRange{.begin = index, .end = comma});
        index = comma + 1;
        return item;
    }

    // The deepest nesting of lists in pseudo-classes such as :not(). A deeper
    // list is not supported, so that the parser stays inside a small stack.
    static constexpr int max_list_depth = 16;
    // The largest Selector::list_depth and Selector::size. They keep the
    // matcher inside a small stack, and its work small.
    static constexpr std::uint32_t max_matched_depth = 32;
    static constexpr std::uint32_t max_selector_size = 10000;

    // A selector in an :is() or :where() that is not valid or not supported.
    static constexpr Selector skipped_selector{
        .first_compound = 0,
        .compound_count = 0,
        .specificity = 0,
        .matches_nothing = true,
        .list_depth = 0,
        .size = 0,
    };

    void note_skipped(TokenRange item) noexcept {
        if (skipped_.empty()) {
            skipped_ = item;
        }
    }

    // Reads the selectors of the list `all`, which is not empty, into the
    // sheet one after another, and then the lists in their pseudo-classes.
    // Sets list_size_. When a selector is not valid or not supported, a
    // `forgiving` list, as in :is(), gets skipped_selector in its place; for
    // another list, this sets failed_ and gives false.
    // NOLINTNEXTLINE(misc-no-recursion): max_list_depth limits the depth.
    std::expected<bool, Error> read_list(TokenRange all, bool forgiving, int depth) noexcept {
        const auto first = static_cast<std::uint32_t>(sheet_->selectors_.size());
        for (std::size_t index = all.begin; index <= all.end;) {
            const TokenRange item = next_item(all, index);
            const ListEnd start = list_end();
            const std::expected<bool, Error> parsed = parse_selector(item, depth != 0);
            if (!parsed) {
                return parsed;
            }
            if (*parsed) {
                continue;
            }
            if (!forgiving) {
                failed_ = item;
                return false;
            }
            cut(start);
            note_skipped(item);
            if (const std::expected<void, Error> added =
                    sheet_->selectors_.push_back(skipped_selector);
                !added) {
                return std::unexpected(added.error());
            }
        }
        const auto count = static_cast<std::uint32_t>(sheet_->selectors_.size()) - first;
        std::size_t index = all.begin;
        for (std::uint32_t number = first; number < first + count; ++number) {
            const TokenRange item = next_item(all, index);
            const std::expected<bool, Error> read = read_inner_lists(number, depth);
            if (!read) {
                return read;
            }
            if (*read) {
                continue;
            }
            if (!forgiving) {
                failed_ = item;
                return false;
            }
            note_skipped(item);
            sheet_->selectors_[number] = skipped_selector;
        }
        list_size_ = count;
        return true;
    }

    // Reads the lists in the pseudo-classes of the selector `number`, and
    // sets its specificity and its size. Gives false when such a list makes the selector
    // not valid or not supported.
    // NOLINTNEXTLINE(misc-no-recursion): max_list_depth limits the depth.
    std::expected<bool, Error> read_inner_lists(std::uint32_t number, int depth) noexcept {
        // The arrays can move in each step, so this keeps no references.
        const Selector selector = sheet_->selectors_[number];
        std::uint32_t specificity = 0;
        std::uint32_t list_depth = 0;
        std::uint32_t size = 0;
        for (std::uint32_t offset = 0; offset < selector.compound_count; ++offset) {
            const Compound compound = sheet_->compounds_[selector.first_compound + offset];
            for (std::uint32_t index = compound.first_simple;
                 index < compound.first_simple + compound.simple_count; ++index) {
                ++size;
                if (sheet_->simple_selectors_[index].kind == SimpleSelectorKind::selector_list) {
                    const std::expected<bool, Error> read = read_inner_list(index, depth + 1);
                    if (!read || !*read) {
                        return read;
                    }
                    SimpleSelector& list = sheet_->simple_selectors_[index];
                    for (const Selector& inner : sheet_->selectors_.span().subspan(
                             list.first_selector, list.selector_count)) {
                        size += inner.size;
                        list.has_inner_lists = list.has_inner_lists || inner.list_depth > 0;
                        list_depth = std::max(list_depth, inner.list_depth + 1U);
                        if (size > max_selector_size || list_depth > max_matched_depth) {
                            return false;
                        }
                    }
                }
                specificity =
                    add_specificity(specificity, specificity_of(sheet_->simple_selectors_[index]));
            }
        }
        sheet_->selectors_[number].specificity = specificity;
        sheet_->selectors_[number].list_depth = static_cast<std::uint8_t>(list_depth);
        sheet_->selectors_[number].size =
            static_cast<std::uint16_t>(std::min(size, max_selector_size));
        return true;
    }

    // Reads the list of the simple selector `number` from its tokens.
    // NOLINTNEXTLINE(misc-no-recursion): max_list_depth limits the depth.
    std::expected<bool, Error> read_inner_list(std::uint32_t number, int depth) noexcept {
        const SimpleSelector simple = sheet_->simple_selectors_[number];
        if (simple.list_test == ListTest::nesting) {
            return true;
        }
        const TokenRange all{
            .begin = simple.first_selector,
            .end = std::size_t{simple.first_selector} + simple.selector_count,
        };
        const bool forgiving = is_forgiving(simple.list_test);
        const auto first = static_cast<std::uint32_t>(sheet_->selectors_.size());
        std::uint32_t count = 0;
        if (depth > max_list_depth || (all.empty() && !forgiving)) {
            return false;
        }
        if (!all.empty()) {
            const std::expected<bool, Error> read = read_list(all, forgiving, depth);
            if (!read || !*read) {
                return read;
            }
            count = list_size_;
        }
        // The argument of :host() is one compound selector.
        if (simple.list_test == ListTest::host &&
            (count != 1 || sheet_->selectors_[first].compound_count != 1)) {
            return false;
        }
        sheet_->simple_selectors_[number].first_selector = first;
        sheet_->simple_selectors_[number].selector_count = count;
        return true;
    }

    // The specificity of a simple selector. Its list is already in the sheet.
    [[nodiscard]] std::uint32_t specificity_of(const SimpleSelector& simple) const noexcept {
        switch (simple.kind) {
        case SimpleSelectorKind::universal:
            return 0;
        case SimpleSelectorKind::type:
            return type_specificity;
        case SimpleSelectorKind::id:
            return id_specificity;
        case SimpleSelectorKind::pseudo_class:
            return simple.pseudo_class == PseudoClass::top_level_nesting ? 0 : class_specificity;
        case SimpleSelectorKind::class_name:
        case SimpleSelectorKind::attribute:
        case SimpleSelectorKind::position:
            return class_specificity;
        case SimpleSelectorKind::selector_list:
            break;
        }
        if (simple.list_test == ListTest::any_with_no_specificity) {
            return 0;
        }
        // The list counts as its most specific selector.
        std::uint32_t most = 0;
        for (const Selector& selector :
             sheet_->selectors_.span().subspan(simple.first_selector, simple.selector_count)) {
            // As in Chrome, '&' does not count a selector with a
            // pseudo-element.
            if (simple.list_test != ListTest::nesting || !selector.matches_nothing) {
                most = std::max(most, selector.specificity);
            }
        }
        return simple.list_test == ListTest::host ? add_specificity(class_specificity, most) : most;
    }

    // Reads the pseudo-element at `index` and the states after it, and moves
    // `index` after them. Gives false when there is no pseudo-element.
    bool read_pseudo_element(TokenRange range, std::size_t& index) noexcept {
        std::size_t name = index;
        while (name < range.end && name < index + 2 && tokens_[name].type == TokenType::colon) {
            ++name;
        }
        if (name == index || name == range.end) {
            return false;
        }
        const PseudoElement* const found = find_pseudo_element(tokens_[name]);
        if (found == nullptr || (name == index + 1 && !found->one_colon)) {
            return false;
        }
        // The list gives one warning, for its first pseudo-element.
        if (pseudo_element_.empty()) {
            pseudo_element_ = TokenRange{.begin = index, .end = name + 1};
        }
        index = name + 1;
        while (read_pseudo_element_state(range, index, found->has_states)) {
        }
        return true;
    }

    // Reads a pseudo-class after a pseudo-element, and moves `index` after
    // it: a state such as :hover when `has_states`, or an :is() or :where(),
    // which are valid with any list. Gives false when there is none.
    [[nodiscard]] bool read_pseudo_element_state(TokenRange range, std::size_t& index,
                                                 bool has_states) const noexcept {
        if (index + 1 >= range.end || tokens_[index].type != TokenType::colon) {
            return false;
        }
        const Token& name = tokens_[index + 1];
        if (name.type == TokenType::function) {
            const ListTestName* const list = find_name(list_functions, name.value);
            if (list == nullptr || !is_forgiving(list->test)) {
                return false;
            }
            index = std::min(block_end(tokens_.first(range.end), index + 1), range.end);
            return true;
        }
        const PseudoClassName* const state =
            name.type == TokenType::ident ? find_name(pseudo_classes, name.value) : nullptr;
        if (!has_states || state == nullptr || !is_pointer_or_focus_state(state->pseudo_class)) {
            return false;
        }
        index += 2;
        return true;
    }

    // Reads the pseudo-class at the colon at `index` into `simple`, and moves
    // `index` to its last token. Gives false when the library does not
    // support it. Pseudo-class names do not depend on ASCII case. The list in
    // a pseudo-class such as :not() stays as tokens for read_inner_list().
    [[nodiscard]] bool read_pseudo_class(TokenRange range, std::size_t& index,
                                         SimpleSelector& simple) const noexcept {
        if (tokens_[index].type != TokenType::colon || index + 1 >= range.end) {
            return false;
        }
        const Token& name = tokens_[index + 1];
        simple.name = name.value;
        if (name.type == TokenType::function) {
            return read_pseudo_function(range, ++index, simple);
        }
        if (name.type != TokenType::ident) {
            return false;
        }
        ++index;
        if (const PseudoClassName* const found = find_name(pseudo_classes, name.value);
            found != nullptr) {
            simple.kind = SimpleSelectorKind::pseudo_class;
            simple.pseudo_class = found->pseudo_class;
            return true;
        }
        simple.kind = SimpleSelectorKind::position;
        simple.offset = 1;
        simple.count =
            is_ident(name, "first-of-type") ? SiblingCount::of_type : SiblingCount::last_of_type;
        return is_ident(name, "first-of-type") || is_ident(name, "last-of-type");
    }

    // Reads the pseudo-class with an argument whose function token is at
    // `index`, as read_pseudo_class() does.
    [[nodiscard]] bool read_pseudo_function(TokenRange range, std::size_t& index,
                                            SimpleSelector& simple) const noexcept {
        const std::string_view name = tokens_[index].value;
        const std::size_t end = std::min(block_end(tokens_.first(range.end), index), range.end);
        // A function that the text does not close ends at the end of the
        // text.
        const std::size_t last =
            tokens_[end - 1].type == TokenType::close_paren && end - 1 != index ? end - 1 : end;
        const TokenRange argument = trim(tokens_, TokenRange{.begin = index + 1, .end = last});
        index = end - 1;
        if (const SiblingCountName* const found = find_name(counting_functions, name);
            found != nullptr) {
            simple.kind = SimpleSelectorKind::position;
            simple.count = found->count;
            const std::expected<Places, NotInteger> places = read_places(tokens_of(argument));
            if (!places) {
                return false;
            }
            simple.step = places->step;
            simple.offset = places->offset;
            return true;
        }
        const ListTestName* const found = find_name(list_functions, name);
        if (found == nullptr) {
            return false;
        }
        simple.kind = SimpleSelectorKind::selector_list;
        simple.list_test = found->test;
        simple.first_selector = static_cast<std::uint32_t>(argument.begin);
        simple.selector_count = static_cast<std::uint32_t>(argument.end - argument.begin);
        return true;
    }

    // Reads the operator of an attribute selector at `index`, such as '=' or
    // '^=', and moves `index` after it. Gives AttributeMatch::exists when
    // there is none.
    [[nodiscard]] AttributeMatch read_attribute_match(TokenRange range,
                                                      std::size_t& index) const noexcept {
        if (index < range.end && is_delim(tokens_[index], '=')) {
            ++index;
            return AttributeMatch::equals;
        }
        // The two characters must be together, also with no comment between
        // them.
        if (index + 1 >= range.end || !is_delim(tokens_[index + 1], '=') ||
            tokens_[index].text.data() + 1 != tokens_[index + 1].text.data()) {
            return AttributeMatch::exists;
        }
        struct Operator {
            char character;
            AttributeMatch match;
        };
        constexpr std::array operators = {
            Operator{.character = '~', .match = AttributeMatch::has_word},
            Operator{.character = '|', .match = AttributeMatch::equals_or_starts_with_dash},
            Operator{.character = '^', .match = AttributeMatch::starts_with},
            Operator{.character = '$', .match = AttributeMatch::ends_with},
            Operator{.character = '*', .match = AttributeMatch::contains},
        };
        for (const Operator& known : operators) {
            if (is_delim(tokens_[index], known.character)) {
                index += 2;
                return known.match;
            }
        }
        return AttributeMatch::exists;
    }

    // Reads an attribute selector from the '[' at `index`: [name],
    // [name=value] or [name=value i], where value is an ident or a string,
    // also with another operator such as '^='. Moves `index` to the ']'.
    // Gives false when the tokens are not such a selector.
    [[nodiscard]] bool read_attribute(TokenRange range, std::size_t& index,
                                      SimpleSelector& simple) const noexcept {
        std::size_t cursor = index + 1;
        const auto skip_white_space = [&] noexcept {
            while (cursor < range.end && tokens_[cursor].type == TokenType::whitespace) {
                ++cursor;
            }
        };
        skip_white_space();
        if (cursor >= range.end || tokens_[cursor].type != TokenType::ident) {
            return false;
        }
        simple.kind = SimpleSelectorKind::attribute;
        simple.name = tokens_[cursor].value;
        ++cursor;
        skip_white_space();
        simple.attribute_match = read_attribute_match(range, cursor);
        if (simple.attribute_match != AttributeMatch::exists) {
            skip_white_space();
            if (cursor >= range.end || (tokens_[cursor].type != TokenType::ident &&
                                        tokens_[cursor].type != TokenType::string)) {
                return false;
            }
            simple.value = tokens_[cursor].value;
            simple.any_case = has_value_of_any_case(simple.name);
            ++cursor;
            skip_white_space();
            // Chrome does not read the 's' flag.
            if (cursor < range.end && is_ident(tokens_[cursor], "i")) {
                simple.any_case = true;
                ++cursor;
                skip_white_space();
            }
        }
        if (cursor >= range.end || tokens_[cursor].type != TokenType::close_square) {
            return false;
        }
        index = cursor;
        return true;
    }

    // Reads the simple selector at `index` into `simple`, and moves `index`
    // to its last token. `first` is true at the start of a compound, where a
    // type selector or '*' can be. Gives false when there is none.
    [[nodiscard]] bool read_simple(TokenRange range, std::size_t& index, bool first,
                                   SimpleSelector& simple) const noexcept {
        const Token& token = tokens_[index];
        simple.name = token.value;
        if (token.type == TokenType::ident) {
            simple.kind = SimpleSelectorKind::type;
            return first;
        }
        if (is_delim(token, '*')) {
            simple.kind = SimpleSelectorKind::universal;
            return first;
        }
        if (is_delim(token, '&')) {
            simple = nesting_;
            return true;
        }
        if (token.type == TokenType::hash) {
            simple.kind = SimpleSelectorKind::id;
            return token.hash_is_id;
        }
        if (is_delim(token, '.')) {
            if (index + 1 >= range.end || tokens_[index + 1].type != TokenType::ident) {
                return false;
            }
            ++index;
            simple.kind = SimpleSelectorKind::class_name;
            simple.name = tokens_[index].value;
            return true;
        }
        if (token.type == TokenType::open_square) {
            return read_attribute(range, index, simple);
        }
        return read_pseudo_class(range, index, simple);
    }

    // Reads the simple selectors of one compound from `index`, and moves
    // `index` after them. Gives the number of simple selectors: 0 when the
    // tokens at `index` do not start a compound.
    std::expected<std::uint32_t, Error> parse_compound(TokenRange range,
                                                       std::size_t& index) noexcept {
        std::uint32_t count = 0;
        while (index < range.end) {
            SimpleSelector simple{.kind = SimpleSelectorKind::universal, .name = {}, .value = {}};
            std::size_t last = index;
            if (!read_simple(range, last, count == 0, simple)) {
                break;
            }
            index = last + 1;
            ++count;
            if (const std::expected<void, Error> added =
                    sheet_->simple_selectors_.push_back(simple);
                !added) {
                return std::unexpected(added.error());
            }
        }
        return count;
    }

    // Reads the combinator after a compound at `index`: white space, or '>',
    // '+' or '~' with or without white space around it. Gives false when
    // there is none, or when no compound comes after it.
    bool parse_combinator(TokenRange range, std::size_t& index,
                          Combinator& combinator) const noexcept {
        const std::size_t before = index;
        const auto skip_white_space = [&] noexcept {
            while (index < range.end && tokens_[index].type == TokenType::whitespace) {
                ++index;
            }
        };
        skip_white_space();
        combinator = Combinator::descendant;
        if (index < range.end) {
            if (is_delim(tokens_[index], '>')) {
                combinator = Combinator::child;
            } else if (is_delim(tokens_[index], '+')) {
                combinator = Combinator::next_sibling;
            } else if (is_delim(tokens_[index], '~')) {
                combinator = Combinator::subsequent_sibling;
            }
        }
        if (combinator != Combinator::descendant) {
            ++index;
            skip_white_space();
        }
        return index != before && index != range.end;
    }

    // Starts the selector `range` of a nested rule: a selector with no '&', or
    // with a combinator at its start, gets a '&' before it. Moves `index` to
    // its first compound, and sets the `combinator` before it. Gives false
    // when no compound comes after the combinator.
    std::expected<bool, Error> start_nested(TokenRange range, std::size_t& index,
                                            Combinator& combinator) noexcept {
        const Token& first = tokens_[range.begin];
        const bool is_relative =
            is_delim(first, '>') || is_delim(first, '+') || is_delim(first, '~');
        const bool has_nesting = std::ranges::any_of(
            tokens_of(range), [](const Token& token) noexcept { return is_delim(token, '&'); });
        if (has_nesting && !is_relative) {
            return true;
        }
        const auto first_simple = static_cast<std::uint32_t>(sheet_->simple_selectors_.size());
        if (const std::expected<void, Error> added = sheet_->simple_selectors_.push_back(nesting_);
            !added) {
            return std::unexpected(added.error());
        }
        if (const std::expected<void, Error> added = sheet_->compounds_.push_back(Compound{
                .first_simple = first_simple,
                .simple_count = 1,
                .combinator = Combinator::none,
            });
            !added) {
            return std::unexpected(added.error());
        }
        combinator = Combinator::descendant;
        return !is_relative || parse_combinator(range, index, combinator);
    }

    // True for :host and :host().
    static bool is_host(const SimpleSelector& simple) noexcept {
        return simple.kind == SimpleSelectorKind::selector_list
                   ? simple.list_test == ListTest::host
                   : simple.kind == SimpleSelectorKind::pseudo_class &&
                         simple.pseudo_class == PseudoClass::host;
    }

    // Reads one complex selector, but not the lists in its pseudo-classes
    // (see read_inner_lists()). Gives false when it is not valid or not
    // supported. A selector in the list of a pseudo-class (`inner`) cannot
    // have a pseudo-element.
    std::expected<bool, Error> parse_selector(TokenRange range, bool inner) noexcept {
        if (range.empty()) {
            return false;
        }
        const auto first_compound = static_cast<std::uint32_t>(sheet_->compounds_.size());
        const std::size_t selector_first_simple = sheet_->simple_selectors_.size();
        bool has_pseudo_element = false;
        std::size_t index = range.begin;
        Combinator combinator = Combinator::none;
        if (is_nested_ && !inner) {
            const std::expected<bool, Error> started = start_nested(range, index, combinator);
            if (!started || !*started) {
                return started;
            }
        }
        while (true) {
            const auto first_simple = static_cast<std::uint32_t>(sheet_->simple_selectors_.size());
            const std::expected<std::uint32_t, Error> simple_count = parse_compound(range, index);
            if (!simple_count) {
                return std::unexpected(simple_count.error());
            }
            has_pseudo_element = !inner && read_pseudo_element(range, index);
            if (*simple_count == 0 && !has_pseudo_element) {
                return false;
            }
            if (const std::expected<void, Error> added = sheet_->compounds_.push_back(Compound{
                    .first_simple = first_simple,
                    .simple_count = *simple_count,
                    .combinator = combinator,
                });
                !added) {
                return std::unexpected(added.error());
            }
            if (index == range.end) {
                break;
            }
            // Nothing can come after a pseudo-element.
            if (has_pseudo_element || !parse_combinator(range, index, combinator)) {
                return false;
            }
        }
        // The compounds are stored from right to left. Each compound keeps
        // the combinator to its left, which is the next compound now.
        const std::span<Compound> compounds = sheet_->compounds_.span().subspan(first_compound);
        std::ranges::reverse(compounds);
        const bool has_host = std::ranges::any_of(
            sheet_->simple_selectors_.span().subspan(selector_first_simple), is_host);
        return sheet_->selectors_
            .push_back(Selector{
                .first_compound = first_compound,
                .compound_count = static_cast<std::uint32_t>(compounds.size()),
                .specificity = 0,
                .matches_nothing = has_pseudo_element || has_host,
                .list_depth = 0,
                .size = 0,
            })
            .transform([] noexcept { return true; });
    }

    StyleSheet* sheet_;
    std::span<const Token> tokens_;
    DiagnosticSink diagnostics_;
    MathScratch math_;
    // The selectors of the last selector list of a rule.
    std::uint32_t first_selector_ = 0;
    std::uint32_t selector_count_ = 0;
    // The first pseudo-element of that list, or empty.
    TokenRange pseudo_element_{.begin = 0, .end = 0};
    // The first selector that an :is() or :where() of that list skips, or
    // empty.
    TokenRange skipped_{.begin = 0, .end = 0};
    // The number of selectors of the last read_list(), and the selector that
    // made it give false.
    std::uint32_t list_size_ = 0;
    TokenRange failed_{.begin = 0, .end = 0};
    // True for the selectors of a nested rule, and what '&' is in the
    // selectors that the parser reads now.
    bool is_nested_ = false;
    SimpleSelector nesting_{.kind = SimpleSelectorKind::universal, .name = {}, .value = {}};
};

CssWideKeyword css_wide_keyword(std::span<const Token> value) noexcept {
    if (value.size() != 1) {
        return CssWideKeyword::none;
    }
    if (is_ident(value[0], "inherit")) {
        return CssWideKeyword::inherit;
    }
    if (is_ident(value[0], "initial")) {
        return CssWideKeyword::initial;
    }
    if (is_ident(value[0], "unset")) {
        return CssWideKeyword::unset;
    }
    return CssWideKeyword::none;
}

namespace {

// Says which part of the value of `property`, a background or a
// background-image, has no effect.
void append_background_warning(MessageBuilder& message, std::span<const Token> value,
                               std::string_view name, Property property,
                               ValueResult result) noexcept {
    if (result == ValueResult::background_layers) {
        message.append("the value of '")
            .append(name)
            .append(property == Property::background
                        ? "' has more than 1 layer: the library uses only the first one and the "
                          "color"
                        : "' has more than 1 image: the library uses only the first one");
        return;
    }
    // border-box is last, because it can be the initial value of the clip.
    constexpr std::array<std::string_view, 7> words = {
        "text", "border-area", "content-box", "padding-box", "fixed", "local", "border-box",
    };
    for (const std::string_view word : words) {
        if (has_word(value, word)) {
            message.append("'").append(word).append("' in the value of '").append(name);
            message.append("' is not supported yet: ");
            message.append(word == "text" ? "the background fills the box and not the letters"
                                          : "the library uses the other parts of the value");
            return;
        }
    }
}

} // namespace

void append_value_warning(MessageBuilder& message, std::span<const Token> value,
                          std::string_view name, Property property, ValueResult result) noexcept {
    if (result == ValueResult::display_as_block) {
        message.append("the display value '");
        write_tokens(value, message);
        message.append("' is not supported yet: the element is a block");
        return;
    }
    if (result == ValueResult::too_many_formulas) {
        message.append("the document has too many different math functions with a percentage: "
                       "the value '");
        write_tokens(value, message);
        message.append("' of '").append(name).append("' has no effect");
        return;
    }
    if (result == ValueResult::too_many_track_lists) {
        message.append(
            "the document has too many different lists of columns and rows: the value '");
        write_tokens(value, message);
        message.append("' of '").append(name).append("' has no effect");
        return;
    }
    if (result == ValueResult::list_too_long) {
        const bool shadows = property == Property::text_shadow || property == Property::box_shadow;
        std::size_t limit = max_font_families;
        std::string_view items = " font families";
        if (property == Property::text_shadow) {
            limit = max_text_shadows;
        } else if (property == Property::box_shadow) {
            limit = max_box_shadows;
        } else if (property == Property::transform) {
            limit = max_transform_functions;
            items = " functions";
        }
        message.append("the value of '").append(name).append("' has more than ");
        write_decimal(message, limit, 0, 0);
        message.append(shadows ? " shadows" : items)
            .append(": the library uses only the first ones");
        return;
    }
    if (result == ValueResult::border_style_as_solid) {
        constexpr std::array<std::string_view, 7> styles = {
            "dotted", "dashed", "double", "groove", "ridge", "inset", "outset",
        };
        message.append("the border style '");
        for (const Token& token : value) {
            if (std::ranges::any_of(styles, [&token](std::string_view style) noexcept {
                    return is_ident(token, style);
                })) {
                message.append(token.value);
                break;
            }
        }
        message.append("' is not supported yet: the border is solid");
        return;
    }
    if (result == ValueResult::too_many_stops) {
        message.append("the value of '").append(name).append("' has more than ");
        write_decimal(message, max_gradient_stops, 0, 0);
        message.append(" color stops: the library uses only the first ones");
        return;
    }
    if (result == ValueResult::background_layers || result == ValueResult::background_word) {
        append_background_warning(message, value, name, property, result);
        return;
    }
    message.append("the value '");
    write_tokens(value, message);
    message.append("' of '")
        .append(name)
        .append("' is not supported: use ")
        .append(expected_value(property));
}

StyleSheet::StyleSheet(const HostAllocator& allocator, rkui_memory_tag tag) noexcept
    : text_(allocator, tag), decoded_(allocator, tag), tokens_(allocator, tag),
      simple_selectors_(allocator, tag), compounds_(allocator, tag), selectors_(allocator, tag),
      declarations_(allocator, tag), rules_(allocator, tag), media_nodes_(allocator, tag),
      media_blocks_(allocator, tag), layer_uses_(allocator, tag), property_rules_(allocator, tag),
      keyframes_rules_(allocator, tag), keyframes_(allocator, tag), font_faces_(allocator, tag),
      font_sources_(allocator, tag), link_media_text_(allocator, tag),
      link_media_decoded_(allocator, tag), link_media_tokens_(allocator, tag) {}

bool StyleSheet::block_matches(std::uint32_t block, const Viewport& viewport) const noexcept {
    while (block != 0) {
        const MediaBlock& media = media_blocks_[block - 1];
        if (!media_matches(media_nodes_.span(), media.root, viewport)) {
            return false;
        }
        block = media.parent;
    }
    return true;
}

bool StyleSheet::link_media_matches(const Viewport& viewport) const noexcept {
    return link_media_ == no_media_node ||
           media_matches(media_nodes_.span(), link_media_, viewport);
}

std::expected<void, Error> StyleSheet::set_link_media(std::string_view text,
                                                      SourcePosition position, bool exact_positions,
                                                      const DiagnosticSink& diagnostics) noexcept {
    // The tokens refer to this copy, and its capacity never changes.
    if (const std::expected<void, Error> copied =
            link_media_text_.append(std::span<const char>(text.data(), text.size()));
        !copied) {
        return copied;
    }
    if (const std::expected<void, Error> reserved = link_media_decoded_.reserve(text.size() * 2);
        !reserved) {
        return reserved;
    }
    if (const std::expected<void, Error> tokenized =
            tokenize_css(std::string_view(link_media_text_.data(), link_media_text_.size()),
                         position, exact_positions, link_media_decoded_, link_media_tokens_);
        !tokenized) {
        return tokenized;
    }
    const std::expected<std::uint32_t, Error> root =
        parse_media_query_list(link_media_tokens_.span(), position, media_nodes_, diagnostics);
    if (!root) {
        return std::unexpected(root.error());
    }
    link_media_ = *root;
    return {};
}

std::expected<StyleSheet*, Error> StyleSheet::create(std::string_view source,
                                                     const HostAllocator& allocator,
                                                     const DiagnosticSink& diagnostics,
                                                     rkui_memory_tag tag) noexcept {
    // All text that the library keeps and puts in messages is UTF-8, so the
    // file must be UTF-8 first.
    if (const std::size_t invalid = first_invalid_utf8(source); invalid != std::string_view::npos) {
        SourceCursor cursor(source);
        cursor.advance(invalid);
        diagnostics.report(Severity::error, cursor.position(), "the file is not valid UTF-8");
        return std::unexpected(Error::parse);
    }
    const std::expected<StyleSheet*, Error> sheet =
        allocator.create<StyleSheet>(tag, allocator, tag);
    if (!sheet) {
        return sheet;
    }
    StyleSheet& self = **sheet;
    const auto fail = [&](Error error) noexcept {
        allocator.destroy(*sheet, tag);
        return std::unexpected(error);
    };
    // The tokens refer to this copy, and its capacity never changes.
    if (const std::expected<void, Error> copied =
            self.text_.append(std::span<const char>(source.data(), source.size()));
        !copied) {
        return fail(copied.error());
    }
    std::string_view text(self.text_.data(), self.text_.size());
    // A byte order mark only says that the file is UTF-8, and it is not a
    // character of the text.
    constexpr std::string_view byte_order_mark = "\xEF\xBB\xBF";
    if (text.starts_with(byte_order_mark)) {
        text.remove_prefix(byte_order_mark.size());
    }
    if (const std::expected<void, Error> reserved = self.decoded_.reserve(text.size() * 2);
        !reserved) {
        return fail(reserved.error());
    }
    if (const std::expected<void, Error> tokenized = tokenize_css(
            text, SourcePosition{.line = 1, .column = 1}, true, self.decoded_, self.tokens_);
        !tokenized) {
        return fail(tokenized.error());
    }
    if (const std::expected<void, Error> parsed =
            StyleSheetParser(self, diagnostics, allocator, tag).parse();
        !parsed) {
        return fail(parsed.error());
    }
    return sheet;
}

std::expected<StyleSheet*, Error> StyleSheet::create_selector_query(std::string_view text,
                                                                    const HostAllocator& allocator,
                                                                    rkui_memory_tag tag) noexcept {
    if (first_invalid_utf8(text) != std::string_view::npos) {
        return std::unexpected(Error::invalid_argument);
    }
    const std::expected<StyleSheet*, Error> sheet =
        allocator.create<StyleSheet>(tag, allocator, tag);
    if (!sheet) {
        return sheet;
    }
    StyleSheet& self = **sheet;
    const auto fail = [&](Error error) noexcept {
        allocator.destroy(*sheet, tag);
        return std::unexpected(error);
    };
    // The tokens refer to this copy, and its capacity never changes.
    if (const std::expected<void, Error> copied =
            self.text_.append(std::span<const char>(text.data(), text.size()));
        !copied) {
        return fail(copied.error());
    }
    if (const std::expected<void, Error> reserved = self.decoded_.reserve(text.size() * 2);
        !reserved) {
        return fail(reserved.error());
    }
    if (const std::expected<void, Error> tokenized =
            tokenize_css(std::string_view(self.text_.data(), self.text_.size()),
                         SourcePosition{.line = 1, .column = 1}, true, self.decoded_, self.tokens_);
        !tokenized) {
        return fail(tokenized.error());
    }
    const std::expected<bool, Error> parsed =
        StyleSheetParser(self, DiagnosticSink::none(), allocator, tag).parse_selector_query();
    if (!parsed) {
        return fail(parsed.error());
    }
    if (!*parsed) {
        return fail(Error::invalid_argument);
    }
    return sheet;
}

std::expected<InlineStyles, Error>
InlineStyles::create(const Dom& dom, const HostAllocator& allocator,
                     const DiagnosticSink& diagnostics) noexcept {
    Array<char> decoded(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    Array<Token> tokens(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    Array<Declaration> declarations(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    MathScratch math(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    Array<std::uint32_t> first_declarations(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    const std::span<const Node> nodes = dom.nodes();
    // The decoded buffer must never move, so it gets room for twice all
    // style attributes first.
    std::size_t style_bytes = 0;
    for (const Node& node : nodes) {
        if (const Attribute* style =
                node.kind == NodeKind::element ? dom.find_attribute(node, "style") : nullptr;
            style != nullptr) {
            style_bytes += style->value.size();
        }
    }
    if (const std::expected<void, Error> reserved = decoded.reserve(style_bytes * 2); !reserved) {
        return std::unexpected(reserved.error());
    }
    if (const std::expected<void, Error> reserved = first_declarations.reserve(nodes.size() + 1);
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const Node& node : nodes) {
        first_declarations.push_back_within_capacity(
            static_cast<std::uint32_t>(declarations.size()));
        const Attribute* style =
            node.kind == NodeKind::element ? dom.find_attribute(node, "style") : nullptr;
        if (style == nullptr) {
            continue;
        }
        const std::size_t first_token = tokens.size();
        if (const std::expected<void, Error> tokenized = tokenize_css(
                style->value, style->value_position, style->value_is_source_text, decoded, tokens);
            !tokenized) {
            return std::unexpected(tokenized.error());
        }
        // The views of the tokens point into the DOM text, so the token list
        // can grow and move.
        if (const std::expected<std::size_t, Error> parsed =
                DeclarationParser(DeclarationSource::style_attribute, tokens.span(), diagnostics,
                                  declarations, math)
                    .parse(TokenRange{.begin = first_token, .end = tokens.size()});
            !parsed) {
            return std::unexpected(parsed.error());
        }
    }
    first_declarations.push_back_within_capacity(static_cast<std::uint32_t>(declarations.size()));
    return InlineStyles(std::move(decoded), std::move(tokens), std::move(declarations),
                        std::move(first_declarations));
}

} // namespace rakit::ui
