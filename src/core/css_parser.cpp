#include "core/css_parser.hpp"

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

bool is_delim(const Token& token, char character) noexcept {
    return token.type == TokenType::delim && token.value.size() == 1 && token.value[0] == character;
}

bool has_var(std::span<const Token> value) noexcept {
    return std::ranges::any_of(value, [](const Token& token) noexcept {
        return token.type == TokenType::function && equals_ignoring_ascii_case(token.value, "var");
    });
}

// Reads the declarations of a declaration list (a style attribute or the
// block of a rule) into `out`. `range` is a range of `tokens`.
class DeclarationParser {
  public:
    DeclarationParser(std::span<const Token> tokens, const DiagnosticSink& diagnostics,
                      Array<Declaration>& out, MathScratch& math) noexcept
        : tokens_(tokens), diagnostics_(diagnostics), out_(&out), math_(&math) {}

    std::expected<void, Error> parse(TokenRange range) noexcept {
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
                index = skip_at_rule(rest);
                continue;
            }
            const std::size_t end = find_top_level(tokens_, rest, TokenType::semicolon);
            if (const std::expected<void, Error> parsed =
                    parse_declaration(TokenRange{.begin = rest.begin, .end = end});
                !parsed) {
                return parsed;
            }
            index = end;
        }
        return {};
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
        std::size_t index = range.begin + 1;
        while (index < range.end) {
            const TokenType type = tokens_[index].type;
            if (type == TokenType::semicolon) {
                return index + 1;
            }
            if (type == TokenType::open_curly) {
                return block_end(tokens_.first(range.end), index);
            }
            index = opens_block(type) ? block_end(tokens_.first(range.end), index) : index + 1;
        }
        return range.end;
    }

  private:
    void warn(SourcePosition position, std::string_view message) const noexcept {
        diagnostics_.report(Severity::warning, position, message);
    }

    // Checks a value with no var() and no CSS-wide keyword.
    std::expected<void, ValueResult> check(Property property,
                                           std::span<const Token> value) noexcept {
        Style scratch;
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
        return apply_value(property, value, context, scratch);
    }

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
        if (!is_custom && (!single_ident || !found)) {
            warn(name_tokens[0].position, MessageBuilder()
                                              .append("the property '")
                                              .append(source_text(name_tokens))
                                              .append("' is not supported")
                                              .view());
            return {};
        }
        const Property property = found.value_or(Property::width);

        TokenRange value_range = trim(tokens_, TokenRange{.begin = colon + 1, .end = range.end});
        bool important = false;
        if (value_range.end - value_range.begin >= 2 &&
            is_ident(tokens_[value_range.end - 1], "important")) {
            const TokenRange before =
                trim(tokens_, TokenRange{.begin = value_range.begin, .end = value_range.end - 1});
            if (!before.empty() && is_delim(tokens_[before.end - 1], '!')) {
                important = true;
                value_range =
                    trim(tokens_, TokenRange{.begin = value_range.begin, .end = before.end - 1});
            }
        }
        const std::span<const Token> value =
            tokens_.subspan(value_range.begin, value_range.end - value_range.begin);
        const SourcePosition position =
            value.empty() ? tokens_[colon].position : value.front().position;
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

    std::span<const Token> tokens_;
    DiagnosticSink diagnostics_;
    Array<Declaration>* out_;
    MathScratch* math_;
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

} // namespace

// Reads a style sheet from its tokens.
class StyleSheetParser {
  public:
    StyleSheetParser(StyleSheet& sheet, const DiagnosticSink& diagnostics,
                     const HostAllocator& allocator, rkui_memory_tag tag) noexcept
        : sheet_(&sheet), tokens_(sheet.tokens_.span()), diagnostics_(diagnostics),
          math_(allocator, tag) {}

    std::expected<void, Error> parse() noexcept {
        return parse_rules(TokenRange{.begin = 0, .end = tokens_.size()}, 0, 0);
    }

    // Reads all tokens as one selector list, into one rule with no
    // declarations. Gives false when the list is empty, not valid or not
    // supported.
    std::expected<bool, Error> parse_selector_query() noexcept {
        const TokenRange all = trim(tokens_, TokenRange{.begin = 0, .end = tokens_.size()});
        if (all.empty()) {
            return false;
        }
        const std::expected<bool, Error> parsed = parse_selector_list(all);
        if (!parsed || !*parsed) {
            return parsed;
        }
        return sheet_->rules_
            .push_back(Rule{
                .first_selector = first_selector_,
                .selector_count =
                    static_cast<std::uint32_t>(sheet_->selectors_.size()) - first_selector_,
                .first_declaration = 0,
                .declaration_count = 0,
                .media_block = 0,
            })
            .transform([] noexcept { return true; });
    }

  private:
    // The deepest nesting of @media rules. A deeper rule is skipped, so that
    // the parser stays inside a small stack.
    static constexpr int max_media_depth = 16;

    // Reads the rules of `range`: the full sheet, or the block of an @media
    // rule. `media_block` is the media block of the rules (its index plus
    // one), or 0.
    // NOLINTNEXTLINE(misc-no-recursion): max_media_depth limits the depth.
    std::expected<void, Error> parse_rules(TokenRange range, std::uint32_t media_block,
                                           int depth) noexcept {
        DeclarationParser declarations(tokens_, diagnostics_, sheet_->declarations_, math_);
        std::size_t index = range.begin;
        while (index < range.end) {
            const TokenType type = tokens_[index].type;
            if (type == TokenType::whitespace || type == TokenType::cdo || type == TokenType::cdc) {
                ++index;
                continue;
            }
            if (type == TokenType::at_keyword && is_media_rule(tokens_[index])) {
                const std::expected<std::size_t, Error> next = parse_media_rule(
                    TokenRange{.begin = index, .end = range.end}, media_block, depth);
                if (!next) {
                    return std::unexpected(next.error());
                }
                index = *next;
                continue;
            }
            if (type == TokenType::at_keyword &&
                equals_ignoring_ascii_case(tokens_[index].value, "font-face")) {
                // An @font-face rule in an @media block applies at all
                // viewport sizes, so the library does not use it there.
                if (media_block != 0) {
                    diagnostics_.report(Severity::warning, tokens_[index].position,
                                        "an @font-face rule in an @media rule is not "
                                        "supported: put it at the top of the style sheet");
                    index = declarations.skip_block(TokenRange{.begin = index, .end = range.end});
                    continue;
                }
                const std::expected<std::size_t, Error> next =
                    parse_font_face(TokenRange{.begin = index, .end = range.end});
                if (!next) {
                    return std::unexpected(next.error());
                }
                index = *next;
                continue;
            }
            if (type == TokenType::at_keyword) {
                index = declarations.skip_at_rule(TokenRange{.begin = index, .end = range.end});
                continue;
            }
            const std::expected<std::size_t, Error> next = parse_style_rule(
                TokenRange{.begin = index, .end = range.end}, media_block, declarations);
            if (!next) {
                return std::unexpected(next.error());
            }
            index = *next;
        }
        return {};
    }

    // Reads the style rule at the start of `range`, and gives the index after
    // it. A rule with no block ends the range.
    std::expected<std::size_t, Error> parse_style_rule(TokenRange range, std::uint32_t media_block,
                                                       DeclarationParser& declarations) noexcept {
        const std::size_t index = range.begin;
        const TokenRange all{.begin = index, .end = range.end};
        const std::size_t open = find_top_level(tokens_, all, TokenType::open_curly);
        if (open == range.end) {
            const TokenRange prelude = trim(tokens_, all);
            diagnostics_.report(Severity::warning, tokens_[prelude.begin].position,
                                MessageBuilder()
                                    .append("expected '{' after '")
                                    .append(source_text(tokens_.subspan(
                                        prelude.begin, prelude.end - prelude.begin)))
                                    .append("'")
                                    .view());
            return range.end;
        }
        const std::size_t end = std::min(block_end(tokens_, open), range.end);
        // A block that the file does not close ends at the end of the file.
        const std::size_t block_last =
            tokens_[end - 1].type == TokenType::close_curly && end - 1 != open ? end - 1 : end;
        const std::expected<bool, Error> selectors =
            parse_selector_list(TokenRange{.begin = index, .end = open});
        if (!selectors) {
            return std::unexpected(selectors.error());
        }
        // A rule can have a valid list with no selector that can match: its
        // declarations have no use, so they also give no warnings.
        if (*selectors && sheet_->selectors_.size() != first_selector_) {
            const auto first_declaration = static_cast<std::uint32_t>(sheet_->declarations_.size());
            if (const std::expected<void, Error> parsed =
                    declarations.parse(TokenRange{.begin = open + 1, .end = block_last});
                !parsed) {
                return std::unexpected(parsed.error());
            }
            if (const std::expected<void, Error> added = sheet_->rules_.push_back(Rule{
                    .first_selector = first_selector_,
                    .selector_count =
                        static_cast<std::uint32_t>(sheet_->selectors_.size()) - first_selector_,
                    .first_declaration = first_declaration,
                    .declaration_count = static_cast<std::uint32_t>(sheet_->declarations_.size()) -
                                         first_declaration,
                    .media_block = media_block,
                });
                !added) {
                return std::unexpected(added.error());
            }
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
        const std::size_t open = find_top_level(
            tokens_, TokenRange{.begin = range.begin + 1, .end = range.end}, TokenType::open_curly);
        if (open == range.end) {
            warn(keyword.position, "the @font-face rule has no block: it has no effect");
            return range.end;
        }
        const std::size_t end = std::min(block_end(tokens_, open), range.end);
        const std::size_t block_last =
            tokens_[end - 1].type == TokenType::close_curly && end - 1 != open ? end - 1 : end;
        FontFaceRule face{
            .family = FontFamily(),
            .min_weight = normal_font_weight,
            .max_weight = normal_font_weight,
            .style = FontStyle::normal,
            .first_source = static_cast<std::uint32_t>(sheet_->font_sources_.size()),
            .source_count = 0,
            .position = keyword.position,
        };
        std::size_t index = open + 1;
        while (index < block_last) {
            const std::size_t stop = find_top_level(
                tokens_, TokenRange{.begin = index, .end = block_last}, TokenType::semicolon);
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
            return end;
        }
        if (const std::expected<void, Error> added = sheet_->font_faces_.push_back(face); !added) {
            return std::unexpected(added.error());
        }
        return end;
    }

    // Reads one descriptor of an @font-face rule, such as "src: url(a.ttf)".
    std::expected<void, Error> read_descriptor(TokenRange range, FontFaceRule& face) noexcept {
        if (range.empty()) {
            return {};
        }
        const Token& name = tokens_[range.begin];
        const std::size_t colon = find_top_level(tokens_, range, TokenType::colon);
        if (name.type != TokenType::ident || colon == range.end ||
            !trim(tokens_, TokenRange{.begin = range.begin + 1, .end = colon}).empty()) {
            warn(name.position, "expected a descriptor such as 'src: url(font.ttf)'");
            return {};
        }
        const TokenRange value_range =
            trim(tokens_, TokenRange{.begin = colon + 1, .end = range.end});
        const std::span<const Token> value =
            tokens_.subspan(value_range.begin, value_range.end - value_range.begin);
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
            MessageBuilder message;
            message.append("the value '");
            write_tokens(value, message);
            message.append("' of the @font-face descriptor '")
                .append(name.text)
                .append("' is not valid");
            warn(position, message.view());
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

    static bool is_media_rule(const Token& keyword) noexcept {
        return equals_ignoring_ascii_case(keyword.value, "media");
    }

    // Reads an @media rule at the start of `range`: its query list and the
    // rules of its block. Gives the index after the rule.
    // NOLINTNEXTLINE(misc-no-recursion): max_media_depth limits the depth.
    std::expected<std::size_t, Error> parse_media_rule(TokenRange range, std::uint32_t parent,
                                                       int depth) noexcept {
        const Token& keyword = tokens_[range.begin];
        std::size_t open = range.begin + 1;
        while (open < range.end && tokens_[open].type != TokenType::open_curly &&
               tokens_[open].type != TokenType::semicolon) {
            open = opens_block(tokens_[open].type) ? block_end(tokens_.first(range.end), open)
                                                   : open + 1;
        }
        if (open >= range.end || tokens_[open].type != TokenType::open_curly) {
            diagnostics_.report(Severity::warning, keyword.position,
                                "the @media rule has no block: it has no effect");
            return std::min(open + 1, range.end);
        }
        const std::size_t end = std::min(block_end(tokens_, open), range.end);
        if (depth >= max_media_depth) {
            diagnostics_.report(Severity::warning, keyword.position,
                                "the @media rule is nested too deep: it has no effect");
            return end;
        }
        const std::expected<std::uint32_t, Error> root =
            parse_media_query_list(tokens_.subspan(range.begin + 1, open - range.begin - 1),
                                   keyword.position, sheet_->media_nodes_, diagnostics_);
        if (!root) {
            return std::unexpected(root.error());
        }
        if (const std::expected<void, Error> added =
                sheet_->media_blocks_.push_back(MediaBlock{.root = *root, .parent = parent});
            !added) {
            return std::unexpected(added.error());
        }
        const auto block = static_cast<std::uint32_t>(sheet_->media_blocks_.size());
        const std::size_t block_last =
            tokens_[end - 1].type == TokenType::close_curly && end - 1 != open ? end - 1 : end;
        if (const std::expected<void, Error> parsed =
                parse_rules(TokenRange{.begin = open + 1, .end = block_last}, block, depth + 1);
            !parsed) {
            return std::unexpected(parsed.error());
        }
        return end;
    }

    // Reads the selector list of a rule. Gives false, with a warning, when a
    // selector is not valid or not supported: then a browser drops the full
    // rule. A selector that is valid but can match nothing does not go into
    // the sheet, so the list can be empty.
    std::expected<bool, Error> parse_selector_list(TokenRange range) noexcept {
        first_selector_ = static_cast<std::uint32_t>(sheet_->selectors_.size());
        pseudo_element_ = TokenRange{.begin = 0, .end = 0};
        const auto first_compound = static_cast<std::uint32_t>(sheet_->compounds_.size());
        const auto first_simple = static_cast<std::uint32_t>(sheet_->simple_selectors_.size());
        const auto drop = [&] noexcept {
            sheet_->selectors_.truncate(first_selector_);
            sheet_->compounds_.truncate(first_compound);
            sheet_->simple_selectors_.truncate(first_simple);
        };
        const TokenRange all = trim(tokens_, range);
        if (all.empty()) {
            diagnostics_.report(Severity::warning, tokens_[range.end].position,
                                "expected a selector before '{'");
            return false;
        }
        std::size_t index = all.begin;
        while (true) {
            const std::size_t comma = find_top_level(
                tokens_, TokenRange{.begin = index, .end = all.end}, TokenType::comma);
            const TokenRange selector = trim(tokens_, TokenRange{.begin = index, .end = comma});
            const std::expected<bool, Error> parsed = parse_selector(selector);
            if (!parsed) {
                drop();
                return parsed;
            }
            if (!*parsed) {
                const std::span<const Token> text =
                    selector.empty()
                        ? tokens_.subspan(all.begin, all.end - all.begin)
                        : tokens_.subspan(selector.begin, selector.end - selector.begin);
                diagnostics_.report(Severity::warning, text.front().position,
                                    MessageBuilder()
                                        .append("the selector '")
                                        .append(source_text(text))
                                        .append("' is not supported: the rule has no effect")
                                        .view());
                drop();
                return false;
            }
            if (comma == all.end) {
                break;
            }
            index = comma + 1;
        }
        if (!pseudo_element_.empty()) {
            const std::span<const Token> text =
                tokens_.subspan(pseudo_element_.begin, pseudo_element_.end - pseudo_element_.begin);
            warn(text.front().position, MessageBuilder()
                                            .append("the pseudo-element '")
                                            .append(source_text(text))
                                            .append("' is not supported yet")
                                            .view());
        }
        return true;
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
        while (found->has_states && index < range.end) {
            const std::expected<PseudoClass, NoPseudoClass> state = read_pseudo_class(range, index);
            if (!state || (*state != PseudoClass::hover && *state != PseudoClass::active &&
                           *state != PseudoClass::focus)) {
                break;
            }
            index += 2;
        }
        return true;
    }

    // The counts of a specificity.
    struct SpecificityCounts {
        std::uint32_t ids;
        std::uint32_t classes;
        std::uint32_t types;
    };

    // Why the tokens at an index are not a pseudo-class.
    enum class NoPseudoClass : std::uint8_t {
        no_match,
    };

    // The pseudo-class of the colon at `index` and the ident after it, when
    // the library supports it. Pseudo-class names do not depend on ASCII
    // case.
    [[nodiscard]] std::expected<PseudoClass, NoPseudoClass>
    read_pseudo_class(TokenRange range, std::size_t index) const noexcept {
        if (tokens_[index].type != TokenType::colon || index + 1 >= range.end) {
            return std::unexpected(NoPseudoClass::no_match);
        }
        const Token& name = tokens_[index + 1];
        if (is_ident(name, "hover")) {
            return PseudoClass::hover;
        }
        if (is_ident(name, "active")) {
            return PseudoClass::active;
        }
        if (is_ident(name, "disabled")) {
            return PseudoClass::disabled;
        }
        if (is_ident(name, "enabled")) {
            return PseudoClass::enabled;
        }
        if (is_ident(name, "focus")) {
            return PseudoClass::focus;
        }
        if (is_ident(name, "checked")) {
            return PseudoClass::checked;
        }
        if (is_ident(name, "root")) {
            return PseudoClass::root;
        }
        return std::unexpected(NoPseudoClass::no_match);
    }

    // Reads an attribute selector from the '[' at `index`: [name],
    // [name=value] or [name=value i], where value is an ident or a string.
    // Moves `index` to the ']'. Gives false when the tokens are not such a
    // selector.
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
        simple.attribute_match = AttributeMatch::exists;
        ++cursor;
        skip_white_space();
        if (cursor < range.end && is_delim(tokens_[cursor], '=')) {
            ++cursor;
            skip_white_space();
            if (cursor >= range.end || (tokens_[cursor].type != TokenType::ident &&
                                        tokens_[cursor].type != TokenType::string)) {
                return false;
            }
            simple.value = tokens_[cursor].value;
            simple.attribute_match = AttributeMatch::equals;
            ++cursor;
            skip_white_space();
            if (cursor < range.end && tokens_[cursor].type == TokenType::ident) {
                if (is_ident(tokens_[cursor], "i")) {
                    simple.attribute_match = AttributeMatch::equals_ignoring_case;
                } else if (!is_ident(tokens_[cursor], "s")) {
                    return false;
                }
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

    // Reads the simple selectors of one compound from `index`, and moves
    // `index` after them. Gives the number of simple selectors: 0 when the
    // tokens at `index` do not start a compound. Sets `matches_nothing` when
    // no element can match the compound.
    std::expected<std::uint32_t, Error> parse_compound(TokenRange range, std::size_t& index,
                                                       SpecificityCounts& counts,
                                                       bool& matches_nothing) noexcept {
        std::uint32_t count = 0;
        while (index < range.end) {
            const Token& token = tokens_[index];
            SimpleSelector simple{
                .kind = SimpleSelectorKind::type,
                .name = token.value,
                .pseudo_class = PseudoClass::hover,
                .value = {},
                .attribute_match = AttributeMatch::exists,
            };
            if (count == 0 && token.type == TokenType::ident) {
                ++counts.types;
            } else if (count == 0 && is_delim(token, '*')) {
                simple.kind = SimpleSelectorKind::universal;
            } else if (token.type == TokenType::hash && token.hash_is_id) {
                simple.kind = SimpleSelectorKind::id;
                ++counts.ids;
            } else if (is_delim(token, '.') && index + 1 < range.end &&
                       tokens_[index + 1].type == TokenType::ident) {
                ++index;
                simple.kind = SimpleSelectorKind::class_name;
                simple.name = tokens_[index].value;
                ++counts.classes;
            } else if (token.type == TokenType::open_square) {
                if (!read_attribute(range, index, simple)) {
                    break;
                }
                ++counts.classes;
            } else if (const std::expected<PseudoClass, NoPseudoClass> pseudo =
                           read_pseudo_class(range, index);
                       pseudo) {
                ++index;
                simple.kind = SimpleSelectorKind::pseudo_class;
                simple.name = tokens_[index].value;
                simple.pseudo_class = *pseudo;
                ++counts.classes;
            } else if (token.type == TokenType::colon && index + 1 < range.end &&
                       is_ident(tokens_[index + 1], "host")) {
                // The library has no shadow trees, so no element is a host.
                index += 2;
                ++count;
                matches_nothing = true;
                continue;
            } else {
                break;
            }
            ++index;
            ++count;
            if (const std::expected<void, Error> added =
                    sheet_->simple_selectors_.push_back(simple);
                !added) {
                return std::unexpected(added.error());
            }
        }
        return count;
    }

    // Reads the combinator after a compound at `index`: white space, '>' or
    // both. Gives false when there is none, or when no compound comes after
    // it.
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
        if (index < range.end && is_delim(tokens_[index], '>')) {
            combinator = Combinator::child;
            ++index;
            skip_white_space();
        }
        return index != before && index != range.end;
    }

    // Reads one complex selector. Gives false when it is not valid or not
    // supported. A selector that can match nothing does not go into the
    // sheet.
    std::expected<bool, Error> parse_selector(TokenRange range) noexcept {
        if (range.empty()) {
            return false;
        }
        const auto first_compound = static_cast<std::uint32_t>(sheet_->compounds_.size());
        const auto selector_first_simple =
            static_cast<std::uint32_t>(sheet_->simple_selectors_.size());
        bool matches_nothing = false;
        SpecificityCounts counts{.ids = 0, .classes = 0, .types = 0};
        std::size_t index = range.begin;
        Combinator combinator = Combinator::none;
        while (true) {
            const auto first_simple = static_cast<std::uint32_t>(sheet_->simple_selectors_.size());
            const std::expected<std::uint32_t, Error> simple_count =
                parse_compound(range, index, counts, matches_nothing);
            if (!simple_count) {
                return std::unexpected(simple_count.error());
            }
            // Nothing can come after a pseudo-element.
            if (read_pseudo_element(range, index)) {
                matches_nothing = true;
                if (index != range.end) {
                    return false;
                }
                break;
            }
            if (*simple_count == 0) {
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
            if (!parse_combinator(range, index, combinator)) {
                return false;
            }
        }
        if (matches_nothing) {
            sheet_->compounds_.truncate(first_compound);
            sheet_->simple_selectors_.truncate(selector_first_simple);
            return true;
        }
        // The compounds are stored from right to left. Each compound keeps
        // the combinator to its left, which is the next compound now.
        const std::span<Compound> compounds = sheet_->compounds_.span().subspan(first_compound);
        std::ranges::reverse(compounds);
        const auto clamp = [](std::uint32_t count) noexcept {
            return count < max_specificity_part ? count : max_specificity_part;
        };
        return sheet_->selectors_
            .push_back(Selector{
                .first_compound = first_compound,
                .compound_count = static_cast<std::uint32_t>(compounds.size()),
                .specificity = (clamp(counts.ids) << (2 * specificity_bits)) |
                               (clamp(counts.classes) << specificity_bits) | clamp(counts.types),
            })
            .transform([] noexcept { return true; });
    }

    StyleSheet* sheet_;
    std::span<const Token> tokens_;
    DiagnosticSink diagnostics_;
    MathScratch math_;
    std::uint32_t first_selector_ = 0;
    // The first pseudo-element of the last selector list, or empty.
    TokenRange pseudo_element_{.begin = 0, .end = 0};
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
    if (result == ValueResult::image_layers) {
        message.append("the value of '")
            .append(name)
            .append("' has more than 1 image: the library uses only the first one");
        return;
    }
    message.append("the value '");
    write_tokens(value, message);
    message.append("' of '").append(name);
    if (result == ValueResult::too_large) {
        message.append("' is too large: the largest length is ");
        detail::write_length(message, max_length);
    } else {
        message.append("' is not supported: use ").append(expected_value(property));
    }
}

StyleSheet::StyleSheet(const HostAllocator& allocator, rkui_memory_tag tag) noexcept
    : text_(allocator, tag), decoded_(allocator, tag), tokens_(allocator, tag),
      simple_selectors_(allocator, tag), compounds_(allocator, tag), selectors_(allocator, tag),
      declarations_(allocator, tag), rules_(allocator, tag), media_nodes_(allocator, tag),
      media_blocks_(allocator, tag), font_faces_(allocator, tag), font_sources_(allocator, tag),
      link_media_text_(allocator, tag), link_media_decoded_(allocator, tag),
      link_media_tokens_(allocator, tag) {}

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
        if (const std::expected<void, Error> parsed =
                DeclarationParser(tokens.span(), diagnostics, declarations, math)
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
