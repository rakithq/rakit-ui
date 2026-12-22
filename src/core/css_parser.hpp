#pragma once

#include "core/array.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/media_query.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// One declaration that the parser accepted, such as "width: 10px".
struct Declaration {
    // True for a custom property ("--name"). Then `property` has no meaning.
    bool is_custom;
    Property property;
    // The property name as the author wrote it.
    std::string_view name;
    // The tokens of the value, in the token list of the sheet: no white space
    // at the start and the end, and no "!important".
    std::uint32_t first_token;
    std::uint32_t token_count;
    bool important;
    // True when the value has a var() function. The cascade then checks the
    // value after it puts in the variables.
    bool has_var;
    // True when the value has a math function such as calc(). The cascade
    // then computes it for each element (see resolve_math()).
    bool has_math;
    // The place of the value, or of the ':' when the value is empty.
    SourcePosition position;
};

enum class SimpleSelectorKind : std::uint8_t {
    universal,
    type,
    id,
    class_name,
    pseudo_class,
    attribute,
    // :nth-child() and the other ones that count siblings.
    position,
    // :is(), :where(), :not() and :host() with a selector list, and '&'.
    selector_list,
};

// The pseudo-classes that the library supports.
enum class PseudoClass : std::uint8_t {
    hover,
    active,
    disabled,
    enabled,
    focus,
    focus_visible,
    focus_within,
    checked,
    root,
    // The library has no shadow trees, so it matches nothing.
    host,
    // '&' in no style rule: as root, but it adds no specificity.
    top_level_nesting,
    first_child,
    last_child,
    only_child,
    only_of_type,
    empty,
    required,
    optional,
    read_only,
    read_write,
    placeholder_shown,
    indeterminate,
    valid,
    invalid,
};

// Which siblings count for the place of an element, and from which end.
enum class SiblingCount : std::uint8_t {
    child,
    last_child,
    of_type,
    last_of_type,
};

// What a pseudo-class with a selector list tests.
enum class ListTest : std::uint8_t {
    // :is(): the element matches a selector of the list.
    any,
    // :where(): as any, but it adds no specificity.
    any_with_no_specificity,
    // :not(): the element matches no selector of the list.
    none,
    // :host(): matches nothing, as :host.
    host,
    // '&' in a nested rule: as any, with the selectors of the rule around
    // it.
    nesting,
};

// How an attribute selector compares the value of its attribute.
enum class AttributeMatch : std::uint8_t {
    // [name]: the element has the attribute.
    exists,
    // [name=value]: the value is the same text.
    equals,
    // [name~=value]: a word of the value is the text.
    has_word,
    // [name|=value]: the value is the text, or starts with it and a '-'.
    equals_or_starts_with_dash,
    // [name^=value], [name$=value] and [name*=value].
    starts_with,
    ends_with,
    contains,
};

struct SimpleSelector {
    SimpleSelectorKind kind;
    // For the kind attribute: the attribute name, in any ASCII case.
    std::string_view name;
    // The pseudo-class, for the kind pseudo_class.
    PseudoClass pseudo_class = PseudoClass::hover;
    // For the kind attribute: the value to compare and how.
    std::string_view value;
    AttributeMatch attribute_match = AttributeMatch::exists;
    // The value of the attribute compares in any ASCII case.
    bool any_case = false;
    // For the kind position: the places step * n + offset, for each n of 0
    // or more. The first place is 1.
    SiblingCount count = SiblingCount::child;
    std::int32_t step = 0;
    std::int32_t offset = 0;
    // For the kind selector_list: the list, in the selectors of the sheet.
    // Until the parser reads the list, its place in the tokens.
    ListTest list_test = ListTest::any;
    std::uint32_t first_selector = 0;
    std::uint32_t selector_count = 0;
    // A selector of the list has a list too.
    bool has_inner_lists = false;
};

// How a compound selector relates to the compound on its left.
enum class Combinator : std::uint8_t {
    // The leftmost compound.
    none,
    descendant,
    child,
    // '+' and '~': an element before this one, with the same parent.
    next_sibling,
    subsequent_sibling,
};

// Simple selectors that all match one element, such as "div.menu#start".
struct Compound {
    std::uint32_t first_simple;
    std::uint32_t simple_count;
    Combinator combinator;
};

// A complex selector such as "ul.menu > li". The compounds are stored from
// right to left: the first compound matches the element itself.
struct Selector {
    std::uint32_t first_compound;
    std::uint32_t compound_count;
    // (ids, classes, types), 10 bits each, ids in the high bits.
    std::uint32_t specificity;
    // No element can match it, for example because it has a pseudo-element.
    bool matches_nothing;
    // The levels of the lists in it, such as :is(), and the number of its
    // simple selectors with the ones in the lists. A '&' counts as the list of
    // the rule around it. The parser limits both, because a few nested rules
    // can make a very large selector.
    std::uint8_t list_depth;
    std::uint16_t size;
};

// A style rule: a selector list and a declaration block.
struct Rule {
    std::uint32_t first_selector;
    std::uint32_t selector_count;
    std::uint32_t first_declaration;
    std::uint32_t declaration_count;
    // The @media block of the rule (its index plus one), or 0 for a rule
    // that applies at all viewport sizes.
    std::uint32_t media_block;
    // The layer of the rule (the index of its LayerUse plus one), or 0 for a
    // rule in no layer.
    std::uint32_t layer;
};

// One name of an @layer rule: "@layer a.b" uses the layer "a", and then the
// layer "b" in it. The uses are in the order of the sheet. The cascade finds
// the uses that are the same layer, and the order of the layers.
struct LayerUse {
    // Empty for a layer with no name, which is always a new layer.
    std::string_view name;
    // The use of the layer around this one (its index plus one), or 0.
    std::uint32_t parent;
    // The @media block of the @layer rule, as in a Rule.
    std::uint32_t media_block;
};

// The query list of an @media rule, inside the @media block `parent` (its
// index plus one, or 0).
struct MediaBlock {
    std::uint32_t root;
    std::uint32_t parent;
};

// An @property rule: how a custom property inherits, and its value on an
// element where no declaration gives one.
struct PropertyRule {
    std::string_view name;
    bool inherits;
    // The syntax is "*". Then a value whose var() fails gives no value, and
    // with another syntax, it gives the inherited or the start value.
    bool any_syntax;
    // The start value, in the token list of the sheet.
    bool has_start_value;
    std::uint32_t first_token;
    std::uint32_t token_count;
    // As in a Rule.
    std::uint32_t media_block;
    std::uint32_t layer;
};

// One keyframe of an @keyframes rule: its declarations apply at one place of
// the animation. A keyframe with a list of places gives one of these for each
// of them.
struct Keyframe {
    // From 0 to 1.
    float offset;
    // In the declaration list of the sheet.
    std::uint32_t first_declaration;
    std::uint32_t declaration_count;
};

struct KeyframesRule {
    std::string_view name;
    // In the keyframe list of the sheet, in the order of the text.
    std::uint32_t first_keyframe;
    std::uint32_t keyframe_count;
    // As in a Rule.
    std::uint32_t media_block;
    std::uint32_t layer;
};

// One source of an @font-face rule that the library can use: a url() with no
// format(), or with the format truetype or opentype.
struct FontSource {
    // The path in the url(), relative to the style sheet.
    std::string_view url;
    // The place of the url() in the style sheet.
    SourcePosition position;
};

// An @font-face rule: a font file for a family, a weight range and a style.
struct FontFaceRule {
    FontFamily family{};
    float min_weight = normal_font_weight;
    float max_weight = normal_font_weight;
    FontStyle style = FontStyle::normal;
    // The sources of the rule, in the source list of the sheet. A rule with
    // no source that the library can use has a count of 0.
    std::uint32_t first_source = 0;
    std::uint32_t source_count = 0;
    // The place of the @font-face keyword.
    SourcePosition position{};
};

// The keywords that each property accepts as its full value.
enum class CssWideKeyword : std::uint8_t {
    none,
    inherit,
    initial,
    unset,
};

CssWideKeyword css_wide_keyword(std::span<const Token> value) noexcept;

// Writes the warning for a value that `property` does not accept.
void append_value_warning(MessageBuilder& message, std::span<const Token> value,
                          std::string_view name, Property property, ValueResult result) noexcept;

// A parsed CSS file. It has its own copy of the text, so the file can go
// back to the host after the parse.
class StyleSheet {
  public:
    // Parses a style sheet. Reports a warning for each part that the library
    // does not use, and skips that part as a browser does. All memory of the
    // sheet has the memory tag `tag`: destroy the sheet with the same tag.
    // Gives Error::out_of_memory when the host has no memory.
    static std::expected<StyleSheet*, Error>
    create(std::string_view source, const HostAllocator& allocator,
           const DiagnosticSink& diagnostics,
           rkui_memory_tag tag = RKUI_MEMORY_TAG_DOCUMENT) noexcept;

    // Parses `text` as one selector list, for a query: a sheet with one
    // rule that has the selectors and no declarations. Gives
    // Error::invalid_argument when the text is not UTF-8, or the list is
    // empty, not valid or not supported, and Error::out_of_memory when the
    // host has no memory. Destroy the sheet with the tag `tag`.
    static std::expected<StyleSheet*, Error> create_selector_query(std::string_view text,
                                                                   const HostAllocator& allocator,
                                                                   rkui_memory_tag tag) noexcept;

    StyleSheet(const HostAllocator& allocator, rkui_memory_tag tag) noexcept;

    [[nodiscard]] std::span<const Rule> rules() const noexcept { return rules_.span(); }
    // The selectors of the rules, and of the lists in pseudo-classes such as
    // :not(). The selectors of a list are one after another.
    [[nodiscard]] std::span<const Selector> selectors() const noexcept { return selectors_.span(); }
    // True when a selector counts siblings: the matcher then needs a
    // SiblingPlaces.
    [[nodiscard]] bool tests_places() const noexcept { return tests_places_; }
    // True when a selector has :empty, which text can change.
    [[nodiscard]] bool tests_empty() const noexcept { return tests_empty_; }
    [[nodiscard]] std::span<const Compound> compounds() const noexcept { return compounds_.span(); }
    [[nodiscard]] std::span<const SimpleSelector> simple_selectors() const noexcept {
        return simple_selectors_.span();
    }
    [[nodiscard]] std::span<const Declaration> declarations() const noexcept {
        return declarations_.span();
    }
    [[nodiscard]] std::span<const Token> tokens() const noexcept { return tokens_.span(); }
    [[nodiscard]] std::span<const PropertyRule> property_rules() const noexcept {
        return property_rules_.span();
    }
    [[nodiscard]] std::span<const KeyframesRule> keyframes_rules() const noexcept {
        return keyframes_rules_.span();
    }
    [[nodiscard]] std::span<const Keyframe> keyframes() const noexcept { return keyframes_.span(); }
    [[nodiscard]] std::span<const FontFaceRule> font_faces() const noexcept {
        return font_faces_.span();
    }
    [[nodiscard]] std::span<const FontSource> sources(const FontFaceRule& face) const noexcept {
        return font_sources_.span().subspan(face.first_source, face.source_count);
    }

    // True when the viewport matches the media block `block` (its index plus
    // one) and the blocks around it. Block 0 matches all viewports.
    [[nodiscard]] bool block_matches(std::uint32_t block, const Viewport& viewport) const noexcept;
    [[nodiscard]] std::size_t media_block_count() const noexcept { return media_blocks_.size(); }

    [[nodiscard]] std::span<const LayerUse> layer_uses() const noexcept {
        return layer_uses_.span();
    }

    // True when the viewport matches the media query of the link of the
    // sheet. A sheet with no query matches all viewports.
    [[nodiscard]] bool link_media_matches(const Viewport& viewport) const noexcept;

    // Parses the media attribute of the link of the sheet, as the tokenizer
    // takes text and positions (tokenize_css()). Reports a warning for each
    // query that is not valid. Gives Error::out_of_memory when the host has
    // no memory.
    std::expected<void, Error> set_link_media(std::string_view text, SourcePosition position,
                                              bool exact_positions,
                                              const DiagnosticSink& diagnostics) noexcept;

  private:
    friend class StyleSheetParser;

    Array<char> text_;
    // The decoded values of names and strings with escapes.
    Array<char> decoded_;
    Array<Token> tokens_;
    Array<SimpleSelector> simple_selectors_;
    Array<Compound> compounds_;
    Array<Selector> selectors_;
    Array<Declaration> declarations_;
    Array<Rule> rules_;
    Array<MediaNode> media_nodes_;
    Array<MediaBlock> media_blocks_;
    Array<LayerUse> layer_uses_;
    Array<PropertyRule> property_rules_;
    Array<KeyframesRule> keyframes_rules_;
    Array<Keyframe> keyframes_;
    Array<FontFaceRule> font_faces_;
    Array<FontSource> font_sources_;
    Array<char> link_media_text_;
    Array<char> link_media_decoded_;
    Array<Token> link_media_tokens_;
    std::uint32_t link_media_ = no_media_node;
    bool tests_places_ = false;
    bool tests_empty_ = false;
};

// The declarations of the style attributes of a DOM.
class InlineStyles {
  public:
    // Parses the style attribute of each element. Reports a warning for each
    // declaration that the library does not use. Gives Error::out_of_memory
    // when the host has no memory.
    static std::expected<InlineStyles, Error> create(const Dom& dom, const HostAllocator& allocator,
                                                     const DiagnosticSink& diagnostics) noexcept;

    InlineStyles(Array<char> decoded, Array<Token> tokens, Array<Declaration> declarations,
                 Array<std::uint32_t> first_declarations) noexcept
        : decoded_(std::move(decoded)), tokens_(std::move(tokens)),
          declarations_(std::move(declarations)),
          first_declarations_(std::move(first_declarations)) {}

    // The declarations of the node at `index`.
    [[nodiscard]] std::span<const Declaration> declarations(NodeIndex index) const noexcept {
        const std::uint32_t first = first_declarations_[index];
        return declarations_.span().subspan(first, first_declarations_[index + 1] - first);
    }
    // The index of the first declaration of the node at `index` in all
    // declarations.
    [[nodiscard]] std::uint32_t first_declaration(NodeIndex index) const noexcept {
        return first_declarations_[index];
    }
    [[nodiscard]] std::size_t declaration_count() const noexcept { return declarations_.size(); }
    [[nodiscard]] std::span<const Token> tokens() const noexcept { return tokens_.span(); }

  private:
    // The decoded values of names and strings with escapes.
    Array<char> decoded_;
    Array<Token> tokens_;
    Array<Declaration> declarations_;
    // For each node, the index of its first declaration, and one more item
    // at the end with the declaration count.
    Array<std::uint32_t> first_declarations_;
};

} // namespace rakit::ui
