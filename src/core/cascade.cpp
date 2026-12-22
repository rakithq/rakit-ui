#include "core/cascade.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/color.hpp"
#include "core/color_mixes.hpp"
#include "core/css_parser.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/form_controls.hpp"
#include "core/host_allocator.hpp"
#include "core/keyframes.hpp"
#include "core/length_formulas.hpp"
#include "core/math_functions.hpp"
#include "core/sound_names.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// The initial values of all properties: one copy, so that a default style
// is not made again for each element and each property.
const Style& initial_style() noexcept {
    static constexpr Style initial{};
    return initial;
}

// A var() can give a value with many tokens, and the value of a variable can
// hold more var() calls. These limits stop a small file that makes a very
// large value or a very deep call chain on the stack: the depth of var()
// calls in fallbacks, and the length of a chain of variables of one element
// that the cascade resolves one inside the other. A variable that is already
// resolved does not add to the chain, so a chain longer than the limit works
// when its variables come in the order of use.
constexpr std::size_t max_substituted_tokens = 10000;
constexpr int max_substitution_depth = 32;
constexpr int max_variable_chain = 128;
// The custom properties of all elements of a document can hold at most this
// many tokens together, so that many elements with large values cannot use
// up the memory of the host.
constexpr std::size_t max_document_tokens = std::size_t{1} << 18U;

// Why a value has no result after var() substitution.
enum class SubstitutionFailure : std::uint8_t {
    // A var() names a variable with no value, and has no fallback.
    no_value,
    // The value depends on itself through var() calls. Then the custom
    // properties in the cycle have no value, also when a var() has a
    // fallback (CSS Variables 1, section 2.3).
    cycle,
    // A var() is not var(--name) or var(--name, fallback).
    invalid_var,
    // The value is too long, the var() calls are too deep, or the values of
    // all custom properties of the document are too long.
    too_large,
    // The value is at the end of a chain of more than max_variable_chain
    // variables.
    chain_too_long,
};

// Why a rule does not apply to an element.
enum class NoMatch : std::uint8_t {
    no_selector,
};

// The cascade order of a declaration: the one with the larger key wins.
struct CascadeKey {
    // From the high bits: important, style attribute, origin, and the place
    // of the layer.
    std::uint32_t level;
    std::uint32_t specificity;
    // The place in the sheets.
    std::uint32_t order;

    friend auto operator<=>(const CascadeKey&, const CascadeKey&) noexcept = default;
};

// One declaration that applies to the element: it comes from a rule whose
// selector matches, or from the style attribute.
struct Candidate {
    const Declaration* declaration;
    // The token list of the declaration.
    std::span<const Token> tokens;
    // The sheet of the declaration, or the sheet count for the style
    // attribute.
    std::uint32_t source;
    // The index of the declaration in all declarations, for the warning
    // flags.
    std::uint32_t declaration_number;
    CascadeKey key;
};

// The state of a custom property of the current element during var()
// substitution.
enum class ResolveState : std::uint8_t {
    pending,
    resolving,
    done,
};

struct CustomWinner {
    std::uint32_t candidate;
    // The index of the custom property in the custom property list.
    std::uint32_t entry;
    ResolveState state;
    // The @property rule of its name, or null.
    const RegisteredProperty* registered;
};

// The value of a variable, or why it has none.
using VariableValue = std::expected<std::span<const Token>, SubstitutionFailure>;

// The parts of a var() call.
struct VarCall {
    std::string_view name;
    bool has_fallback;
    std::span<const Token> fallback;
    // The index after the call.
    std::size_t end;
};

// Reads the var() call whose function token is value[index]: var(--name) or
// var(--name, fallback).
std::expected<VarCall, SubstitutionFailure> read_var(std::span<const Token> value,
                                                     std::size_t index) noexcept {
    const std::size_t end = block_end(value, index);
    const std::size_t inner_end =
        value[end - 1].type == TokenType::close_paren && end - 1 > index ? end - 1 : end;
    std::size_t position = index + 1;
    const auto skip_white_space = [&] noexcept {
        while (position < inner_end && value[position].type == TokenType::whitespace) {
            ++position;
        }
    };
    skip_white_space();
    if (position == inner_end || value[position].type != TokenType::ident ||
        !value[position].value.starts_with("--")) {
        return std::unexpected(SubstitutionFailure::invalid_var);
    }
    VarCall call{.name = value[position].value, .has_fallback = false, .fallback = {}, .end = end};
    ++position;
    skip_white_space();
    if (position == inner_end) {
        return call;
    }
    if (value[position].type != TokenType::comma) {
        return std::unexpected(SubstitutionFailure::invalid_var);
    }
    call.has_fallback = true;
    call.fallback = value.subspan(position + 1, inner_end - position - 1);
    return call;
}

// The key of a selector in the rule index of the cascade: the most
// selective part of its rightmost compound. An element can match the
// selector only when it has this id, class or element name.
enum class KeyKind : std::uint8_t {
    universal,
    type,
    id,
    class_name,
};

struct RuleKey {
    KeyKind kind;
    // The id, class or element name; empty for universal.
    std::string_view text;
    // The first rule of its chain.
    std::uint32_t rule;
    std::uint32_t selector;
    // The bits (key_bits()) of the keys of the other compounds of the
    // selector: an element can match only when its ancestors have all of
    // them.
    std::uint64_t ancestors;
    // The place in the index after the last key with this kind and text.
    std::uint32_t end = 0;
};

// A rule that matched the element, and the highest specificity of its
// selectors that matched. The rules after it in its chain match too.
struct RuleMatch {
    std::uint32_t rule;
    std::uint32_t specificity;
};

// "No rule" in a RuleChain.
constexpr std::uint32_t no_rule = std::numeric_limits<std::uint32_t>::max();

// The rules with the same selector list make a chain, and only the first one
// is in the rule index. A style rule with nested rules has more than one rule
// with its list.
struct RuleChain {
    std::uint32_t next = no_rule;
    // The round (see Cascader::match_rules()) when the rule matched last, and
    // its index in the list of matches of that round.
    std::uint32_t round = 0;
    std::uint32_t match = 0;
};

// Orders keys by kind, then by text. Element names do not depend on ASCII
// case, so the text of a type key compares in lower case.
bool key_less(KeyKind kind, std::string_view text, KeyKind other_kind,
              std::string_view other_text) noexcept {
    if (kind != other_kind) {
        return kind < other_kind;
    }
    if (kind != KeyKind::type) {
        return text < other_text;
    }
    return std::ranges::lexicographical_compare(
        text, other_text, [](char left, char right) noexcept {
            return to_ascii_lower(left) < to_ascii_lower(right);
        });
}

// A hash of the kind and the text of a key (element names in lower case).
std::uint64_t key_hash(KeyKind kind, std::string_view text) noexcept {
    constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
    constexpr std::uint64_t prime = 0x100000001B3U;
    std::uint64_t hash = (offset_basis ^ static_cast<std::uint64_t>(kind)) * prime;
    for (const char character : text) {
        const char letter = kind == KeyKind::type ? to_ascii_lower(character) : character;
        hash = (hash ^ static_cast<unsigned char>(letter)) * prime;
    }
    constexpr unsigned spread_shift = 32;
    return hash ^ (hash >> spread_shift);
}

// Two of 64 bits for a key, from its hash. The bits of all ancestors of an
// element make a small filter: a selector whose other compounds need a key
// that no ancestor has cannot match, with no walk up the tree. With two bits,
// a key passes by chance less often than with one, also in a deep tree.
std::uint64_t key_bits(KeyKind kind, std::string_view text) noexcept {
    constexpr unsigned bit_mask = 63;
    constexpr unsigned second_shift = 6;
    const std::uint64_t hash = key_hash(kind, text);
    return (std::uint64_t{1} << (hash & bit_mask)) |
           (std::uint64_t{1} << ((hash >> second_shift) & bit_mask));
}

// The most selective part of a compound: an id, else a class, else an
// element name, else universal.
// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
std::pair<KeyKind, std::string_view> compound_key(const StyleSheet& sheet,
                                                  const Compound& compound) noexcept {
    std::pair<KeyKind, std::string_view> key{KeyKind::universal, {}};
    for (const SimpleSelector& simple :
         sheet.simple_selectors().subspan(compound.first_simple, compound.simple_count)) {
        if (simple.kind == SimpleSelectorKind::id) {
            return {KeyKind::id, simple.name};
        }
        if (simple.kind == SimpleSelectorKind::class_name && key.first != KeyKind::class_name) {
            key = {KeyKind::class_name, simple.name};
        } else if (simple.kind == SimpleSelectorKind::type && key.first == KeyKind::universal) {
            key = {KeyKind::type, simple.name};
        } else if (simple.kind == SimpleSelectorKind::selector_list &&
                   simple.list_test == ListTest::nesting && simple.selector_count == 1) {
            // '&' with one selector: an element matches that selector.
            const Selector& around = sheet.selectors()[simple.first_selector];
            const std::pair<KeyKind, std::string_view> other =
                compound_key(sheet, sheet.compounds()[around.first_compound]);
            if (other.first == KeyKind::id) {
                return other;
            }
            if (other.first > key.first) {
                key = other;
            }
        }
    }
    return key;
}

RuleKey key_of(const StyleSheet& sheet, const Selector& selector, std::uint32_t rule,
               std::uint32_t number) noexcept {
    const std::span<const Compound> compounds =
        sheet.compounds().subspan(selector.first_compound, selector.compound_count);
    const auto [kind, text] = compound_key(sheet, compounds[0]);
    std::uint64_t ancestors = 0;
    // A compound before a child or a descendant combinator matches an
    // ancestor of the element. The ones before '+' and '~' do not.
    for (std::size_t left = 1; left < compounds.size(); ++left) {
        const Combinator combinator = compounds[left - 1].combinator;
        const auto [other_kind, other_text] = compound_key(sheet, compounds[left]);
        if (other_kind != KeyKind::universal &&
            (combinator == Combinator::child || combinator == Combinator::descendant)) {
            ancestors |= key_bits(other_kind, other_text);
        }
    }
    return RuleKey{
        .kind = kind,
        .text = text,
        .rule = rule,
        .selector = number,
        .ancestors = ancestors,
    };
}

// Finds the place of each layer of a document in the cascade order.
class LayerOrder {
  public:
    explicit LayerOrder(const HostAllocator& allocator) noexcept
        : layers_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          buckets_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    // Makes room for `count` calls of add(), and adds layer 0: the document
    // itself, which is around all layers.
    std::expected<void, Error> reserve(std::size_t count) noexcept {
        // At least half of the buckets stay empty.
        const std::size_t bucket_count = std::bit_ceil(2 * (count + 1));
        if (const std::expected<void, Error> reserved = layers_.reserve(count + 1); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = buckets_.reserve(bucket_count); !reserved) {
            return reserved;
        }
        for (std::size_t bucket = 0; bucket < bucket_count; ++bucket) {
            buckets_.push_back_within_capacity(0);
        }
        layers_.push_back_within_capacity(Layer{.name = {}, .parent = 0, .size = 1, .place = 0});
        return {};
    }

    // Gives the number of the layer `name` in the layer `parent`. Adds the
    // layer when it is new. A layer with an empty name is always new.
    std::uint32_t add(std::string_view name, std::uint32_t parent) noexcept {
        const auto number = static_cast<std::uint32_t>(layers_.size());
        if (!name.empty()) {
            constexpr std::uint64_t spread = 0x9E3779B97F4A7C15U;
            const std::uint64_t hash =
                key_hash(KeyKind::class_name, name) ^ ((std::uint64_t{parent} * spread) >> 32U);
            const std::size_t mask = buckets_.size() - 1;
            std::size_t bucket = static_cast<std::size_t>(hash) & mask;
            while (buckets_[bucket] != 0) {
                const Layer& known = layers_[buckets_[bucket]];
                if (known.parent == parent && known.name == name) {
                    return buckets_[bucket];
                }
                bucket = (bucket + 1) & mask;
            }
            buckets_[bucket] = number;
        }
        layers_.push_back_within_capacity(
            Layer{.name = name, .parent = parent, .size = 1, .place = 0});
        return number;
    }

    // Finds the places, after the last add(). A layer comes after all layers
    // in it, and these are in the order of their first add(). So the document,
    // with the rules in no layer, comes last.
    void finish() noexcept {
        // Each layer has a larger number than the layer around it.
        for (std::size_t number = layers_.size(); --number > 0;) {
            layers_[layers_[number].parent].size += layers_[number].size;
        }
        // Until the layers in it have their places, the place of a layer is
        // the first free place in it.
        for (std::size_t number = 1; number < layers_.size(); ++number) {
            Layer& layer = layers_[number];
            std::uint32_t& free_place = layers_[layer.parent].place;
            layer.place = free_place;
            free_place += layer.size;
        }
    }

    [[nodiscard]] std::uint32_t place(std::uint32_t number) const noexcept {
        return layers_[number].place;
    }

  private:
    struct Layer {
        std::string_view name;
        // The number of the layer around this one.
        std::uint32_t parent;
        // How many layers this one is, with the layers in it.
        std::uint32_t size;
        std::uint32_t place;
    };

    Array<Layer> layers_;
    // A hash table of the layers with a name: the number of a layer, or 0.
    Array<std::uint32_t> buckets_;
};

class Cascader {
  public:
    Cascader(const Dom& dom, const InlineStyles& inline_styles,
             std::span<const StyleSheetInput> sheets, const DiagnosticSink& inline_diagnostics,
             const Viewport& viewport, const HostAllocator& allocator, const ElementStates& states,
             Array<std::uint8_t>* reported, std::span<const StyleOverride> overrides,
             const ColorMixes* known_mixes, LengthFormulas* formulas) noexcept
        : dom_(&dom), overrides_(overrides), known_mixes_(known_mixes), formulas_(formulas),
          inline_styles_(&inline_styles), sheets_(sheets), states_(states), matcher_(dom, states),
          inline_diagnostics_(inline_diagnostics), viewport_(viewport), allocator_(allocator),
          styles_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          custom_properties_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tokens_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          registered_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          candidates_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          keys_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          needed_ancestors_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_keys_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          matches_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          chains_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_chains_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          known_results_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          ancestor_bits_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          places_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          custom_winners_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          scratch_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_declaration_numbers_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          reported_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_media_results_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          media_results_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          first_layer_places_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          layer_places_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tested_(allocator, RKUI_MEMORY_TAG_DOCUMENT), sound_names_(allocator),
          color_mixes_(allocator), math_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          keyframes_rules_(allocator, RKUI_MEMORY_TAG_DOCUMENT), keyframes_(allocator),
          flags_(reported != nullptr ? reported : &reported_) {}

    std::expected<ComputedStyles, Error> run() noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> prepared = prepare(); !prepared) {
            return std::unexpected(prepared.error());
        }
        if (const std::expected<void, Error> registered = register_properties(); !registered) {
            return std::unexpected(registered.error());
        }
        if (const std::expected<void, Error> reserved = styles_.reserve(nodes.size()); !reserved) {
            return std::unexpected(reserved.error());
        }
        if (const std::expected<void, Error> tested = test_states(nodes.size()); !tested) {
            return std::unexpected(tested.error());
        }
        if (known_mixes_ != nullptr) {
            // The mixes keep their numbers: a mix with the start number of
            // another one could get a different number here.
            if (const std::expected<void, Error> added = color_mixes_.add_all(*known_mixes_);
                !added) {
                return std::unexpected(added.error());
            }
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            styles_.push_back_within_capacity(initial_style());
            if (const std::expected<void, Error> computed = compute_node(index); !computed) {
                return std::unexpected(computed.error());
            }
        }
        const std::size_t custom_count = custom_properties_.size();
        const std::size_t token_count = tokens_.size();
        ComputedStyles::Parts parts{
            .styles = std::move(styles_),
            .custom_properties = std::move(custom_properties_),
            .tokens = std::move(tokens_),
            .registered = std::move(registered_),
            .tested = std::move(tested_),
            .sound_names = std::move(sound_names_),
            .color_mixes = std::move(color_mixes_),
            .keyframes = std::move(keyframes_),
            .full_custom_count = custom_count,
            .full_token_count = token_count,
        };
        parts.point_lists();
        return ComputedStyles(std::move(parts));
    }

    // Computes the styles of the subtrees of `roots` again in `computed`
    // (see recompute_styles()).
    std::expected<KeyframeSet, Error> recompute(ComputedStyles& computed,
                                                std::span<const std::uint8_t> roots,
                                                Array<NodeIndex>& changed) noexcept {
        ComputedStyles::Parts parts = computed.release_parts();
        // The old entries of the custom properties stay: when they are more
        // than the live ones, a full cascade frees them.
        constexpr std::size_t slack = 4096;
        if (parts.custom_properties.size() > (2 * parts.full_custom_count) + slack ||
            parts.tokens.size() > (2 * parts.full_token_count) + slack) {
            computed = ComputedStyles(std::move(parts));
            return std::unexpected(Error::invalid_argument);
        }
        const std::size_t full_custom_count = parts.full_custom_count;
        const std::size_t full_token_count = parts.full_token_count;
        styles_ = std::move(parts.styles);
        custom_properties_ = std::move(parts.custom_properties);
        tokens_ = std::move(parts.tokens);
        registered_ = std::move(parts.registered);
        tested_ = std::move(parts.tested);
        sound_names_ = std::move(parts.sound_names);
        color_mixes_ = std::move(parts.color_mixes);
        KeyframeSet old_keyframes = std::move(parts.keyframes);
        const auto put_back = [&](bool done) noexcept {
            ComputedStyles::Parts result{
                .styles = std::move(styles_),
                .custom_properties = std::move(custom_properties_),
                .tokens = std::move(tokens_),
                .registered = std::move(registered_),
                .tested = std::move(tested_),
                .sound_names = std::move(sound_names_),
                .color_mixes = std::move(color_mixes_),
                .keyframes = std::move(done ? keyframes_ : old_keyframes),
                .full_custom_count = full_custom_count,
                .full_token_count = full_token_count,
            };
            result.point_lists();
            computed = ComputedStyles(std::move(result));
        };
        const std::span<const Node> nodes = dom_->nodes();
        Array<std::uint8_t> again(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> prepared = prepare(); !prepared) {
            put_back(false);
            return std::unexpected(prepared.error());
        }
        if (const std::expected<void, Error> reserved = again.reserve(nodes.size()); !reserved) {
            put_back(false);
            return std::unexpected(reserved.error());
        }
        // A node is computed again when it or a parent is a root. Parents
        // come before their children.
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const NodeIndex parent = nodes[index].parent;
            again.push_back_within_capacity(
                roots[index] != 0 || (parent != no_node && again[parent] != 0) ? 1 : 0);
        }
        // rem uses the font size of the root element: an old one when it
        // stays.
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            if (nodes[index].parent == no_node && nodes[index].kind == NodeKind::element) {
                if (again[index] == 0) {
                    has_root_ = true;
                    root_font_size_ = styles_[index].font_size;
                }
                break;
            }
        }
        matcher_ = SelectorMatcher(*dom_,
                                   ElementStates{
                                       .bits = states_.bits,
                                       .all = states_.all,
                                       .tested = tested_.span(),
                                   },
                                   places_.span());
        matcher_.remember(known_results_.span());
        std::span<const ElementAnimation> old_animations = old_keyframes.animations.span();
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const auto after =
                std::ranges::upper_bound(old_animations, index, {}, &ElementAnimation::node);
            const auto old_count = static_cast<std::size_t>(after - old_animations.begin());
            const std::span<const ElementAnimation> animations = old_animations.first(old_count);
            old_animations = old_animations.subspan(old_count);
            if (const std::expected<void, Error> done =
                    again[index] == 0 ? keep_keyframes(old_keyframes, animations)
                                      : compute_node_again(index, changed);
                !done) {
                mark_all_tested(again.span());
                put_back(false);
                return std::unexpected(done.error());
            }
        }
        put_back(true);
        return old_keyframes;
    }

    // Computes the old style of a node again, and adds the node to `changed`.
    std::expected<void, Error> compute_node_again(NodeIndex index,
                                                  Array<NodeIndex>& changed) noexcept {
        if (const std::expected<void, Error> added = changed.push_back(index); !added) {
            return added;
        }
        // The children set the bits of their selectors again. A later
        // sibling can keep its style, so the bits that it set stay.
        if ((tested_[index] & tested_for_later_siblings) == 0) {
            tested_[index] = 0;
        }
        styles_[index] = initial_style();
        return compute_node(index);
    }

  private:
    // Makes the array of tested states, all zero, and gives it to the
    // matcher.
    std::expected<void, Error> test_states(std::size_t count) noexcept {
        if (const std::expected<void, Error> reserved = tested_.reserve(count); !reserved) {
            return reserved;
        }
        for (std::size_t index = 0; index < count; ++index) {
            tested_.push_back_within_capacity(0);
        }
        matcher_ = SelectorMatcher(*dom_,
                                   ElementStates{
                                       .bits = states_.bits,
                                       .all = states_.all,
                                       .tested = tested_.span(),
                                   },
                                   places_.span());
        matcher_.remember(known_results_.span());
        return {};
    }

    std::expected<void, Error> compute_node(NodeIndex index) noexcept {
        applied_declaration_ = nullptr;
        if (node(index).kind != NodeKind::element) {
            style_text(index);
            return {};
        }
        if (const std::expected<void, Error> computed = compute(index); !computed) {
            return computed;
        }
        blockify(index);
        return {};
    }

    // A text node gets the inherited values of its parent, as the anonymous
    // box of a browser does. Text in a flex container is a flex item, a
    // block; other text is inline.
    void style_text(NodeIndex index) noexcept {
        const NodeIndex parent = node(index).parent;
        if (parent == no_node) {
            return;
        }
        Style& style = styles_[index];
        copy_inherited_values(styles_[parent], style);
        style.first_custom = styles_[parent].first_custom;
        style.inherited_custom_count = styles_[parent].inherited_custom_count;
        style.custom_count = styles_[parent].inherited_custom_count;
        // Text has no declarations: it inherits each value.
        style.from_parent = std::numeric_limits<std::uint8_t>::max();
        style.display =
            is_item_container(styles_[parent].display) ? Display::block : Display::inline_level;
    }

    // A flex or grid item, a top-level element and an absolute box are block-level:
    // inline and inline-block compute to block, inline-flex to flex, and
    // inline-grid to grid (CSS Display 3, section 2.7).
    void blockify(NodeIndex index) noexcept {
        Style& style = styles_[index];
        if (style.display != Display::inline_level && !is_atomic_inline(style.display)) {
            return;
        }
        const NodeIndex parent = node(index).parent;
        if (parent == no_node || is_item_container(styles_[parent].display) ||
            style.position == Positioning::absolute) {
            if (is_flex_container(style.display)) {
                style.display = Display::flex;
            } else {
                style.display = is_grid_container(style.display) ? Display::grid : Display::block;
            }
        }
    }

    // Numbers each declaration of the sheets and the style attributes, so
    // that each one gives its warning only once, not once for each element.
    std::expected<void, Error> prepare() noexcept {
        if (const std::expected<void, Error> prepared = prepare_rules(); !prepared) {
            return prepared;
        }
        return find_rules(&StyleSheet::keyframes_rules, keyframes_rules_);
    }

    std::expected<void, Error> prepare_rules() noexcept {
        std::uint32_t count = 0;
        if (const std::expected<void, Error> reserved =
                first_declaration_numbers_.reserve(sheets_.size() + 1);
            !reserved) {
            return reserved;
        }
        for (const StyleSheetInput& input : sheets_) {
            first_declaration_numbers_.push_back_within_capacity(count);
            count += static_cast<std::uint32_t>(input.sheet->declarations().size());
        }
        first_declaration_numbers_.push_back_within_capacity(count);
        if (const std::expected<void, Error> evaluated = evaluate_media(); !evaluated) {
            return evaluated;
        }
        if (const std::expected<void, Error> indexed = index_rules(); !indexed) {
            return indexed;
        }
        if (const std::expected<void, Error> made = make_known_results(); !made) {
            return made;
        }
        const std::size_t inline_count = inline_styles_->declaration_count();
        // An array of the caller keeps its flags from an earlier call.
        if (flags_->empty()) {
            if (const std::expected<void, Error> reserved = flags_->reserve(count + inline_count);
                !reserved) {
                return reserved;
            }
            for (std::size_t index = 0; index < count + inline_count; ++index) {
                flags_->push_back_within_capacity(0);
            }
        }
        if (const std::expected<void, Error> counted = count_places(); !counted) {
            return counted;
        }
        return order_layers();
    }

    // Counts the siblings of each node when a sheet needs it.
    std::expected<void, Error> count_places() noexcept {
        if (std::ranges::none_of(sheets_, [](const StyleSheetInput& input) noexcept {
                return input.sheet->tests_places();
            })) {
            return {};
        }
        std::expected<Array<SiblingPlaces>, Error> places = count_siblings(*dom_, allocator_);
        if (!places) {
            return std::unexpected(places.error());
        }
        places_ = std::move(*places);
        return {};
    }

    // Makes the rule index, so that each element tests only the selectors
    // that can match it, not all selectors of all sheets. Only the rules
    // whose media matches are in it.
    std::expected<void, Error> index_rules() noexcept {
        std::size_t selector_total = 0;
        std::size_t rule_total = 0;
        std::size_t most_selectors = 0;
        for (const StyleSheetInput& input : sheets_) {
            const std::size_t count = input.sheet->selectors().size();
            selector_total += count;
            most_selectors = std::max(most_selectors, count);
            rule_total += input.sheet->rules().size();
        }
        if (const std::expected<void, Error> reserved = keys_.reserve(selector_total); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = needed_ancestors_.reserve(selector_total);
            !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = chains_.reserve(rule_total); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = first_chains_.reserve(sheets_.size());
            !reserved) {
            return reserved;
        }
        // For the first selector of each list, the last rule with this list.
        Array<std::uint32_t> last_rules(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> reserved = last_rules.reserve(most_selectors);
            !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = first_keys_.reserve(sheets_.size() + 1);
            !reserved) {
            return reserved;
        }
        for (std::uint32_t source = 0; source < sheets_.size(); ++source) {
            const StyleSheet& sheet = *sheets_[source].sheet;
            const std::size_t first = keys_.size();
            first_keys_.push_back_within_capacity(static_cast<std::uint32_t>(first));
            const std::size_t first_chain = chains_.size();
            first_chains_.push_back_within_capacity(static_cast<std::uint32_t>(first_chain));
            last_rules.clear();
            for (std::size_t count = sheet.selectors().size(); count > 0; --count) {
                last_rules.push_back_within_capacity(no_rule);
            }
            const std::span<const Rule> rules = sheet.rules();
            for (std::uint32_t rule = 0; rule < rules.size(); ++rule) {
                chains_.push_back_within_capacity(RuleChain());
                if (!media_applies(source, rules[rule].media_block)) {
                    continue;
                }
                std::uint32_t& last = last_rules[rules[rule].first_selector];
                const std::uint32_t before = std::exchange(last, rule);
                if (before != no_rule) {
                    chains_[first_chain + before].next = rule;
                    continue;
                }
                for (std::uint32_t number = rules[rule].first_selector;
                     number < rules[rule].first_selector + rules[rule].selector_count; ++number) {
                    keys_.push_back_within_capacity(
                        key_of(sheet, sheet.selectors()[number], rule, number));
                }
            }
            std::sort(keys_.data() + first, keys_.data() + keys_.size(),
                      [](const RuleKey& left, const RuleKey& right) noexcept {
                          return key_less(left.kind, left.text, right.kind, right.text);
                      });
            note_key_ends(keys_.span().subspan(first));
        }
        for (const RuleKey& key : keys_.span()) {
            needed_ancestors_.push_back_within_capacity(key.ancestors);
        }
        first_keys_.push_back_within_capacity(static_cast<std::uint32_t>(keys_.size()));
        return note_ancestors();
    }

    // Sets the end of each group of equal keys in the sorted `keys` of a
    // sheet: many rules can have the same key, and a search for the end would
    // compare the text of many keys for each element.
    static void note_key_ends(std::span<RuleKey> keys) noexcept {
        for (std::size_t number = keys.size(); number > 0; --number) {
            RuleKey& key = keys[number - 1];
            const bool is_last = number == keys.size() ||
                                 key_less(key.kind, key.text, keys[number].kind, keys[number].text);
            key.end = is_last ? static_cast<std::uint32_t>(number) : keys[number].end;
        }
    }

    // Gives the matcher a table for its results when a sheet has a selector
    // list with a list in it. The table has space for 16 lists for each node:
    // the parser reads at most this many rules one inside the other.
    std::expected<void, Error> make_known_results() noexcept {
        if (std::ranges::none_of(sheets_, [](const StyleSheetInput& input) noexcept {
                return std::ranges::any_of(input.sheet->simple_selectors(),
                                           &SimpleSelector::has_inner_lists);
            })) {
            return {};
        }
        constexpr std::size_t lists = 16;
        constexpr std::size_t max_results = 16384;
        const std::size_t count =
            std::bit_ceil(std::min(lists * dom_->nodes().size(), max_results));
        if (const std::expected<void, Error> reserved = known_results_.reserve(count); !reserved) {
            return reserved;
        }
        for (std::size_t index = 0; index < count; ++index) {
            known_results_.push_back_within_capacity(SelectorMatcher::KnownResult{});
        }
        return {};
    }

    // The key bits of the ancestors of each node. Parents come first.
    std::expected<void, Error> note_ancestors() noexcept {
        const std::span<const Node> nodes = dom_->nodes();
        if (const std::expected<void, Error> reserved = ancestor_bits_.reserve(nodes.size());
            !reserved) {
            return reserved;
        }
        for (const Node& entry : nodes) {
            const NodeIndex parent = entry.parent;
            ancestor_bits_.push_back_within_capacity(
                parent == no_node ? 0 : ancestor_bits_[parent] | own_bits(parent));
        }
        return {};
    }

    // The key bits of an element itself: its name, id and classes.
    [[nodiscard]] std::uint64_t own_bits(NodeIndex index) const noexcept {
        const Node& element = node(index);
        if (element.kind != NodeKind::element) {
            return 0;
        }
        std::uint64_t bits = key_bits(KeyKind::type, element.name_or_text);
        if (const Attribute* id_attribute = dom_->find_attribute(element, "id");
            id_attribute != nullptr) {
            bits |= key_bits(KeyKind::id, id_attribute->value);
        }
        if (const Attribute* classes = dom_->find_attribute(element, "class"); classes != nullptr) {
            (void)any_word(classes->value, [&bits](std::string_view word) noexcept {
                bits |= key_bits(KeyKind::class_name, word);
                return false;
            });
        }
        return bits;
    }

    // Adds the rules of the sheet `source` whose selectors with the key
    // (kind, text) match the element at `index` to matches_.
    std::expected<void, Error> match_key(std::uint32_t source, KeyKind kind, std::string_view text,
                                         NodeIndex index) noexcept {
        const StyleSheet& sheet = *sheets_[source].sheet;
        const std::span<const RuleKey> keys = keys_.span().subspan(
            first_keys_[source], first_keys_[source + 1] - first_keys_[source]);
        // The first key that is not less than (kind, text).
        std::size_t low = 0;
        std::size_t high = keys.size();
        while (low < high) {
            const std::size_t middle = low + ((high - low) / 2);
            if (key_less(keys[middle].kind, keys[middle].text, kind, text)) {
                low = middle + 1;
            } else {
                high = middle;
            }
        }
        if (low == keys.size() || key_less(kind, text, keys[low].kind, keys[low].text)) {
            return {};
        }
        const std::span<const std::uint64_t> needed =
            needed_ancestors_.span().subspan(first_keys_[source], keys.size());
        const std::uint64_t missing = ~ancestor_bits_[index];
        const std::size_t end = keys[low].end;
        for (std::size_t number = low; number < end; ++number) {
            // Most keys of a group with many rules stop here.
            if ((needed[number] & missing) != 0) {
                continue;
            }
            const RuleKey& key = keys[number];
            const Selector& selector = sheet.selectors()[key.selector];
            RuleChain& chain = chains_[first_chains_[source] + key.rule];
            // After a match, only a higher specificity changes the result.
            const bool matched = chain.round == round_;
            if ((matched && selector.specificity <= matches_[chain.match].specificity) ||
                !matcher_.matches(sheet, selector, index)) {
                continue;
            }
            if (matched) {
                matches_[chain.match].specificity = selector.specificity;
                continue;
            }
            chain.round = round_;
            chain.match = static_cast<std::uint32_t>(matches_.size());
            if (const std::expected<void, Error> added = matches_.push_back(
                    RuleMatch{.rule = key.rule, .specificity = selector.specificity});
                !added) {
                return added;
            }
        }
        return {};
    }

    // Collects the rules of the sheet `source` that match the element at
    // `index` in matches_, with the highest specificity of the selectors that
    // matched.
    std::expected<void, Error> match_rules(std::uint32_t source, NodeIndex index) noexcept {
        matches_.clear();
        ++round_;
        matcher_.start_round(round_);
        const Node& element = node(index);
        if (const std::expected<void, Error> matched =
                match_key(source, KeyKind::universal, {}, index);
            !matched) {
            return matched;
        }
        if (const std::expected<void, Error> matched =
                match_key(source, KeyKind::type, element.name_or_text, index);
            !matched) {
            return matched;
        }
        if (const Attribute* id_attribute = dom_->find_attribute(element, "id");
            id_attribute != nullptr) {
            if (const std::expected<void, Error> matched =
                    match_key(source, KeyKind::id, id_attribute->value, index);
                !matched) {
                return matched;
            }
        }
        if (const Attribute* classes = dom_->find_attribute(element, "class"); classes != nullptr) {
            Error failure = Error::out_of_memory;
            const bool failed = any_word(classes->value, [&](std::string_view word) noexcept {
                const std::expected<void, Error> matched =
                    match_key(source, KeyKind::class_name, word, index);
                if (!matched) {
                    failure = matched.error();
                }
                return !matched;
            });
            if (failed) {
                return std::unexpected(failure);
            }
        }
        return {};
    }

    // Evaluates the media query of each sheet and of each @media block once
    // for the viewport. For each sheet, the first result is the sheet
    // itself, then one result for each media block.
    std::expected<void, Error> evaluate_media() noexcept {
        std::size_t total = 0;
        for (const StyleSheetInput& input : sheets_) {
            total += input.sheet->media_block_count() + 1;
        }
        if (const std::expected<void, Error> reserved = media_results_.reserve(total); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved =
                first_media_results_.reserve(sheets_.size());
            !reserved) {
            return reserved;
        }
        for (const StyleSheetInput& input : sheets_) {
            const StyleSheet& sheet = *input.sheet;
            first_media_results_.push_back_within_capacity(
                static_cast<std::uint32_t>(media_results_.size()));
            media_results_.push_back_within_capacity(sheet.link_media_matches(viewport_) ? 1 : 0);
            for (std::uint32_t block = 1; block <= sheet.media_block_count(); ++block) {
                media_results_.push_back_within_capacity(sheet.block_matches(block, viewport_) ? 1
                                                                                               : 0);
            }
        }
        return {};
    }

    // Finds the places of the layers in the cascade order. A layer counts
    // only where the media of its sheet and of its @layer rule matches.
    std::expected<void, Error> order_layers() noexcept {
        std::size_t total = 0;
        for (const StyleSheetInput& input : sheets_) {
            total += input.sheet->layer_uses().size();
        }
        if (total == 0) {
            return {};
        }
        LayerOrder order(allocator_);
        if (const std::expected<void, Error> reserved = order.reserve(total); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = layer_places_.reserve(total); !reserved) {
            return reserved;
        }
        if (const std::expected<void, Error> reserved = first_layer_places_.reserve(sheets_.size());
            !reserved) {
            return reserved;
        }
        for (std::uint32_t source = 0; source < sheets_.size(); ++source) {
            const auto first = static_cast<std::uint32_t>(layer_places_.size());
            first_layer_places_.push_back_within_capacity(first);
            for (const LayerUse& use : sheets_[source].sheet->layer_uses()) {
                // The numbers of the layers, until all of them are known.
                const std::uint32_t parent =
                    use.parent == 0 ? 0 : layer_places_[first + use.parent - 1];
                const bool counts =
                    media_applies(source, 0) && media_applies(source, use.media_block);
                layer_places_.push_back_within_capacity(counts ? order.add(use.name, parent) : 0);
            }
        }
        order.finish();
        for (std::uint32_t& place : layer_places_.span()) {
            place = order.place(place);
        }
        last_layer_place_ = order.place(0);
        return {};
    }

    // The place of the layer use `layer` of a sheet (its index plus one) in
    // the cascade order. The rules in no layer (0) come after all layers.
    [[nodiscard]] std::uint32_t layer_place(std::uint32_t source,
                                            std::uint32_t layer) const noexcept {
        return layer == 0 ? last_layer_place_
                          : layer_places_[first_layer_places_[source] + layer - 1];
    }

    // A rule that defines a name, such as @property, and its sheet.
    template <class NamedRule> struct FoundRule {
        const NamedRule* rule;
        std::uint32_t source;
        std::uint32_t place;
        // The number of the rule in all sheets.
        std::uint32_t order;
    };

    // Finds the rule of each name in the rules that `rules_of` gives for a
    // sheet: the last one in the last layer. The rules are in the order of
    // their names.
    template <class NamedRule>
    std::expected<void, Error> find_rules(std::span<const NamedRule> (StyleSheet::*rules_of)()
                                              const noexcept,
                                          Array<FoundRule<NamedRule>>& found) noexcept {
        for (std::uint32_t source = 0; source < sheets_.size(); ++source) {
            for (const NamedRule& rule : (sheets_[source].sheet->*rules_of)()) {
                if (!media_applies(source, 0) || !media_applies(source, rule.media_block)) {
                    continue;
                }
                if (const std::expected<void, Error> added = found.push_back(FoundRule<NamedRule>{
                        .rule = &rule,
                        .source = source,
                        .place = layer_place(source, rule.layer),
                        .order = static_cast<std::uint32_t>(found.size()),
                    });
                    !added) {
                    return added;
                }
            }
        }
        // For each name, the rule that wins comes first.
        using Found = FoundRule<NamedRule>;
        std::ranges::sort(found.span(), [](const Found& left, const Found& right) noexcept {
            if (left.rule->name != right.rule->name) {
                return left.rule->name < right.rule->name;
            }
            return left.place != right.place ? left.place > right.place : left.order > right.order;
        });
        const auto rest = std::ranges::unique(
            found.span(), {}, [](const Found& each) noexcept { return each.rule->name; });
        found.truncate(found.size() - rest.size());
        return {};
    }

    // Finds the @property rules. Copies the start values, so that they live
    // as long as the styles.
    std::expected<void, Error> register_properties() noexcept {
        Array<FoundRule<PropertyRule>> found(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> rules = find_rules(&StyleSheet::property_rules, found);
            !rules) {
            return rules;
        }
        if (const std::expected<void, Error> reserved = registered_.reserve(found.size());
            !reserved) {
            return reserved;
        }
        for (const FoundRule<PropertyRule>& each : found.span()) {
            const PropertyRule& rule = *each.rule;
            registered_.push_back_within_capacity(RegisteredProperty{
                .start =
                    CustomProperty{
                        .name = rule.name,
                        .first_token = static_cast<std::uint32_t>(tokens_.size()),
                        .token_count = rule.has_start_value ? rule.token_count : missing_value,
                    },
                .inherits = rule.inherits,
                .any_syntax = rule.any_syntax,
            });
            if (const std::expected<void, Error> added =
                    tokens_.append(sheets_[each.source].sheet->tokens().subspan(rule.first_token,
                                                                                rule.token_count));
                !added) {
                return added;
            }
        }
        return {};
    }

    // True when the viewport matches the @media block `block` of a sheet (its
    // index plus one), or for the block 0, the media of the sheet itself.
    [[nodiscard]] bool media_applies(std::uint32_t source, std::uint32_t block) const noexcept {
        return media_results_[first_media_results_[source] + block] != 0;
    }

    [[nodiscard]] const Node& node(NodeIndex index) const noexcept { return dom_->nodes()[index]; }

    // The bits of CascadeKey::level above the place of the layer.
    static constexpr unsigned important_bit = 31;
    static constexpr unsigned inline_bit = 30;
    // Author declarations come after user agent declarations, but an
    // important user agent declaration comes after an important author one
    // (CSS Cascade 4, section 6.1).
    static constexpr unsigned origin_bit = 29;

    // Adds the declarations of `rule` of the sheet `source` to candidates_.
    std::expected<void, Error> add_candidates(std::uint32_t source, const Rule& rule,
                                              std::uint32_t specificity) noexcept {
        const StyleSheet& sheet = *sheets_[source].sheet;
        const bool user_agent = sheets_[source].user_agent;
        const std::uint32_t place = layer_place(source, rule.layer);
        for (std::uint32_t number = rule.first_declaration;
             number < rule.first_declaration + rule.declaration_count; ++number) {
            const Declaration& declaration = sheet.declarations()[number];
            const std::uint32_t order = first_declaration_numbers_[source] + number;
            // Important declarations have the reverse layer order.
            const std::uint32_t layer = declaration.important ? last_layer_place_ - place : place;
            if (const std::expected<void, Error> added = candidates_.push_back(Candidate{
                    .declaration = &declaration,
                    .tokens = sheet.tokens(),
                    .source = source,
                    .declaration_number = order,
                    .key =
                        CascadeKey{
                            .level =
                                (std::uint32_t{declaration.important} << important_bit) |
                                (std::uint32_t{declaration.important == user_agent} << origin_bit) |
                                layer,
                            .specificity = specificity,
                            .order = order,
                        },
                });
                !added) {
                return added;
            }
        }
        return {};
    }

    std::expected<void, Error> collect(NodeIndex index) noexcept {
        candidates_.clear();
        for (std::uint32_t source = 0; source < sheets_.size(); ++source) {
            const StyleSheet& sheet = *sheets_[source].sheet;
            if (!media_applies(source, 0)) {
                continue;
            }
            if (const std::expected<void, Error> matched = match_rules(source, index); !matched) {
                return matched;
            }
            for (const RuleMatch& match : matches_.span()) {
                for (std::uint32_t number = match.rule; number != no_rule;
                     number = chains_[first_chains_[source] + number].next) {
                    if (const std::expected<void, Error> added =
                            add_candidates(source, sheet.rules()[number], match.specificity);
                        !added) {
                        return added;
                    }
                }
            }
        }
        const std::span<const Declaration> inline_declarations =
            inline_styles_->declarations(index);
        const std::uint32_t inline_first =
            first_declaration_numbers_[sheets_.size()] + inline_styles_->first_declaration(index);
        for (std::uint32_t number = 0; number < inline_declarations.size(); ++number) {
            const Declaration& declaration = inline_declarations[number];
            if (const std::expected<void, Error> added = candidates_.push_back(Candidate{
                    .declaration = &declaration,
                    .tokens = inline_styles_->tokens(),
                    .source = static_cast<std::uint32_t>(sheets_.size()),
                    .declaration_number = inline_first + number,
                    .key =
                        CascadeKey{
                            .level = (std::uint32_t{declaration.important} << important_bit) |
                                     (std::uint32_t{1} << inline_bit),
                            .specificity = 0,
                            .order = number,
                        },
                });
                !added) {
                return added;
            }
        }
        return {};
    }

    void warn(const Candidate& candidate, std::string_view message) noexcept {
        std::uint8_t& reported = (*flags_)[candidate.declaration_number];
        if (reported != 0) {
            return;
        }
        reported = 1;
        const DiagnosticSink& sink = candidate.source < sheets_.size()
                                         ? sheets_[candidate.source].diagnostics
                                         : inline_diagnostics_;
        sink.report(Severity::warning, candidate.declaration->position, message);
    }

    static std::span<const Token> value_of(const Candidate& candidate) noexcept {
        return candidate.tokens.subspan(candidate.declaration->first_token,
                                        candidate.declaration->token_count);
    }

    // The value of the custom property `name` of the current element, with
    // its var() calls replaced. Resolves the property first when it is a
    // declaration of this element that is not resolved yet.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    VariableValue variable(std::string_view name) noexcept {
        for (CustomWinner& winner : custom_winners_.span()) {
            const CustomProperty& entry = custom_properties_[winner.entry];
            if (entry.name != name) {
                continue;
            }
            if (winner.state == ResolveState::resolving) {
                // The resolve calls up to the one of this property are the
                // cycle.
                cycle_start_ = &winner;
                return std::unexpected(SubstitutionFailure::cycle);
            }
            if (winner.state == ResolveState::pending) {
                if (const std::expected<void, Error> resolved = resolve(winner); !resolved) {
                    out_of_memory_ = true;
                    return std::unexpected(SubstitutionFailure::too_large);
                }
                if (cycle_start_ != nullptr) {
                    // This property is in a cycle that started in a caller.
                    return std::unexpected(SubstitutionFailure::cycle);
                }
            }
            break;
        }
        for (const CustomProperty& entry :
             custom_properties_.span().subspan(first_entry_, entry_count_)) {
            if (entry.name == name) {
                if (entry.token_count == missing_value) {
                    return std::unexpected(SubstitutionFailure::no_value);
                }
                return tokens_.span().subspan(entry.first_token, entry.token_count);
            }
        }
        const CustomProperty start = start_value(find_registered(registered_.span(), name), name);
        if (start.token_count != missing_value) {
            return tokens_.span().subspan(start.first_token, start.token_count);
        }
        return std::unexpected(SubstitutionFailure::no_value);
    }

    // Appends `value` to `out`, with each var() replaced by the value of its
    // variable or its fallback.
    // NOLINTNEXTLINE(misc-no-recursion): max_substitution_depth limits the depth.
    std::expected<void, SubstitutionFailure> substitute(std::span<const Token> value,
                                                        Array<Token>& out) noexcept {
        if (++depth_ > max_substitution_depth) {
            --depth_;
            return std::unexpected(SubstitutionFailure::too_large);
        }
        const std::expected<void, SubstitutionFailure> result = substitute_tokens(value, out);
        --depth_;
        return result;
    }

    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, SubstitutionFailure> substitute_tokens(std::span<const Token> value,
                                                               Array<Token>& out) noexcept {
        std::size_t index = 0;
        while (index < value.size()) {
            const Token& token = value[index];
            if (token.type != TokenType::function ||
                !equals_ignoring_ascii_case(token.value, "var")) {
                if (!out.push_back(token)) {
                    out_of_memory_ = true;
                    return std::unexpected(SubstitutionFailure::too_large);
                }
                ++index;
                continue;
            }
            const std::expected<VarCall, SubstitutionFailure> call = read_var(value, index);
            if (!call) {
                return std::unexpected(call.error());
            }
            if (const std::expected<void, SubstitutionFailure> used = use_var(*call, out); !used) {
                return used;
            }
            if (out.size() > max_substituted_tokens) {
                return std::unexpected(SubstitutionFailure::too_large);
            }
            index = call->end;
        }
        return {};
    }

    // Appends the value of the variable of a var() call to `out`, or its
    // fallback when the variable has no value.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, SubstitutionFailure> use_var(const VarCall& call,
                                                     Array<Token>& out) noexcept {
        const VariableValue found = variable(call.name);
        if (out_of_memory_) {
            return std::unexpected(SubstitutionFailure::too_large);
        }
        if (found) {
            if (!out.append(*found)) {
                out_of_memory_ = true;
                return std::unexpected(SubstitutionFailure::too_large);
            }
            return {};
        }
        if (found.error() == SubstitutionFailure::cycle) {
            return std::unexpected(SubstitutionFailure::cycle);
        }
        if (call.has_fallback) {
            return substitute(call.fallback, out);
        }
        missing_ = call.name;
        return std::unexpected(found.error());
    }

    // Replaces the var() calls of a custom property of the current element,
    // and stores the result in the token list. A failure gives the property
    // no value.
    // NOLINTNEXTLINE(misc-no-recursion): substitute() limits the depth.
    std::expected<void, Error> resolve(CustomWinner& winner) noexcept {
        winner.state = ResolveState::resolving;
        const Candidate& candidate = candidates_[winner.candidate];
        Array<Token> value(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        // The value of this variable starts a new count of fallback depth.
        const int outer_depth = std::exchange(depth_, 0);
        ++chain_length_;
        std::expected<void, SubstitutionFailure> substituted =
            chain_length_ > max_variable_chain
                ? std::expected<void, SubstitutionFailure>(std::unexpect,
                                                           SubstitutionFailure::chain_too_long)
                : substitute(value_of(candidate), value);
        --chain_length_;
        depth_ = outer_depth;
        if (out_of_memory_) {
            return std::unexpected(Error::out_of_memory);
        }
        // Without white space at the start and the end, as the value of a
        // declaration.
        const std::span<const Token> trimmed = trim_white_space(value.span());
        if (substituted && tokens_.size() + trimmed.size() > max_document_tokens) {
            substituted = std::unexpected(SubstitutionFailure::too_large);
        }
        CustomProperty& entry = custom_properties_[winner.entry];
        winner.state = ResolveState::done;
        if (!substituted) {
            // A property with a syntax keeps its unset value.
            if (winner.registered == nullptr || winner.registered->any_syntax) {
                entry.token_count = missing_value;
            }
            report_failure(candidate, substituted.error());
            if (cycle_start_ == &winner) {
                // The cycle ends here. A property that uses this one is not
                // in the cycle, so its var() can use a fallback.
                cycle_start_ = nullptr;
            }
            return {};
        }
        entry.first_token = static_cast<std::uint32_t>(tokens_.size());
        entry.token_count = static_cast<std::uint32_t>(trimmed.size());
        return tokens_.append(trimmed);
    }

    void report_failure(const Candidate& candidate, SubstitutionFailure failure) noexcept {
        MessageBuilder message;
        switch (failure) {
        case SubstitutionFailure::no_value:
            message.append("the variable '")
                .append(missing_)
                .append("' in the value of '")
                .append(candidate.declaration->name)
                .append("' has no value");
            break;
        case SubstitutionFailure::chain_too_long:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' has a var() chain of more than ");
            write_decimal(message, max_variable_chain, 0, 0);
            message.append(" variables");
            break;
        case SubstitutionFailure::cycle:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' depends on itself through var()");
            break;
        case SubstitutionFailure::invalid_var:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' has a var() that is not valid: use var(--name) or "
                        "var(--name, fallback)");
            break;
        case SubstitutionFailure::too_large:
            message.append("the value of '")
                .append(candidate.declaration->name)
                .append("' is too large after var() substitution");
            break;
        }
        warn(candidate, message.view());
    }

    // Finds the winning declaration for each custom property name of the
    // candidates, in the order of first use.
    std::expected<void, Error> find_custom_winners() noexcept {
        custom_winners_.clear();
        for (std::uint32_t number = 0; number < candidates_.size(); ++number) {
            const Candidate& candidate = candidates_[number];
            if (!candidate.declaration->is_custom) {
                continue;
            }
            CustomWinner* existing = nullptr;
            for (CustomWinner& winner : custom_winners_.span()) {
                if (candidates_[winner.candidate].declaration->name ==
                    candidate.declaration->name) {
                    existing = &winner;
                    break;
                }
            }
            if (existing == nullptr) {
                if (const std::expected<void, Error> added = custom_winners_.push_back(CustomWinner{
                        .candidate = number,
                        .entry = 0,
                        .state = ResolveState::done,
                        .registered =
                            find_registered(registered_.span(), candidate.declaration->name),
                    });
                    !added) {
                    return added;
                }
            } else if (candidate.key > candidates_[existing->candidate].key) {
                existing->candidate = number;
            }
        }
        return {};
    }

    // The value of a custom property on an element with no other value.
    static CustomProperty start_value(const RegisteredProperty* registered,
                                      std::string_view name) noexcept {
        return registered == nullptr
                   ? CustomProperty{.name = name, .first_token = 0, .token_count = missing_value}
                   : registered->start;
    }

    // Starts the custom property list of the element: a copy of the inherited
    // properties of its parent, with a place for each new name. The names that
    // do not inherit come last. Each name gets its unset value.
    std::expected<void, Error> start_custom_list() noexcept {
        const auto first = static_cast<std::uint32_t>(custom_properties_.size());
        if (const std::expected<void, Error> reserved = custom_properties_.reserve(
                custom_properties_.size() + entry_count_ + custom_winners_.size());
            !reserved) {
            return reserved;
        }
        for (std::uint32_t entry = first_entry_; entry < first_entry_ + entry_count_; ++entry) {
            custom_properties_.push_back_within_capacity(custom_properties_[entry]);
        }
        first_entry_ = first;
        for (const bool inherits : {true, false}) {
            for (CustomWinner& winner : custom_winners_.span()) {
                if ((winner.registered == nullptr || winner.registered->inherits) != inherits) {
                    continue;
                }
                const std::string_view name = candidates_[winner.candidate].declaration->name;
                winner.entry = first;
                while (winner.entry < first + entry_count_ &&
                       custom_properties_[winner.entry].name != name) {
                    ++winner.entry;
                }
                if (winner.entry == first + entry_count_) {
                    custom_properties_.push_back_within_capacity(
                        start_value(winner.registered, name));
                    ++entry_count_;
                }
            }
            if (inherits) {
                inherited_count_ = entry_count_;
            }
        }
        return {};
    }

    // Uses the CSS-wide keywords of the custom properties, and marks each
    // other winner as pending: it needs var() substitution.
    void use_custom_keywords(const Style* parent) noexcept {
        for (CustomWinner& winner : custom_winners_.span()) {
            const Candidate& candidate = candidates_[winner.candidate];
            CustomProperty& entry = custom_properties_[winner.entry];
            switch (css_wide_keyword(value_of(candidate))) {
            case CssWideKeyword::unset:
                break;
            case CssWideKeyword::inherit:
                // An inherited property has the value of the parent.
                if (parent != nullptr && winner.entry >= first_entry_ + inherited_count_) {
                    for (const CustomProperty& other : custom_properties_.span().subspan(
                             parent->first_custom, parent->custom_count)) {
                        if (other.name == entry.name) {
                            entry = other;
                            break;
                        }
                    }
                }
                break;
            case CssWideKeyword::initial:
                entry = start_value(winner.registered, entry.name);
                break;
            case CssWideKeyword::none:
                winner.state = ResolveState::pending;
                break;
            }
        }
    }

    // Computes the custom properties of an element: the properties that it
    // inherits, then its own declarations.
    std::expected<void, Error> compute_custom(Style& style, const Style* parent) noexcept {
        first_entry_ = parent == nullptr ? 0 : parent->first_custom;
        entry_count_ = parent == nullptr ? 0 : parent->inherited_custom_count;
        inherited_count_ = entry_count_;
        if (const std::expected<void, Error> found = find_custom_winners(); !found) {
            return found;
        }
        if (custom_winners_.empty()) {
            // The element shares the list of its parent.
            style.first_custom = first_entry_;
            style.inherited_custom_count = entry_count_;
            style.custom_count = entry_count_;
            return {};
        }
        if (const std::expected<void, Error> started = start_custom_list(); !started) {
            return started;
        }
        use_custom_keywords(parent);
        for (CustomWinner& winner : custom_winners_.span()) {
            if (winner.state == ResolveState::pending) {
                if (const std::expected<void, Error> resolved = resolve(winner); !resolved) {
                    return resolved;
                }
            }
        }
        // Remove the properties with no value. A property with a start value
        // stays, because the start value is only for an element with no
        // declaration.
        const std::uint32_t first = first_entry_;
        std::uint32_t kept = first;
        for (std::uint32_t entry = first; entry < first + entry_count_; ++entry) {
            if (entry == first + inherited_count_) {
                style.inherited_custom_count = kept - first;
            }
            const CustomProperty property = custom_properties_[entry];
            if (property.token_count != missing_value ||
                find_registered(registered_.span(), property.name) != nullptr) {
                custom_properties_[kept++] = property;
            }
        }
        custom_properties_.truncate(kept);
        style.first_custom = first;
        style.custom_count = kept - first;
        if (inherited_count_ == entry_count_) {
            style.inherited_custom_count = style.custom_count;
        }
        return {};
    }

    // After a failed recompute(): the old styles come back, but the tested
    // bits of the nodes in `again` are not all set. Each state counts as
    // tested, so that the next change of a state computes them again.
    void mark_all_tested(std::span<const std::uint8_t> again) noexcept {
        for (std::size_t node = 0; node < again.size(); ++node) {
            if (again[node] != 0) {
                tested_[node] = std::numeric_limits<std::uint8_t>::max();
            }
        }
    }

    // True when the declaration of `declared` sets only the longhand
    // `property`, and its value reads and writes no other value of a style:
    // a longhand of one token or one simple list. Shorthands and the
    // longhands with lists of their own write more values.
    static bool own_field_only(Property declared, Property property) noexcept {
        if (declared != property || is_shorthand(property)) {
            return false;
        }
        switch (property) {
        case Property::font_family:
        case Property::text_shadow:
        case Property::box_shadow:
        case Property::background_image:
        case Property::transform:
        case Property::rk_nine_slice:
        case Property::transition_property:
        case Property::transition_duration:
        case Property::transition_timing_function:
        case Property::transition_delay:
        case Property::animation_name:
        case Property::animation_duration:
        case Property::animation_timing_function:
        case Property::animation_delay:
        case Property::animation_iteration_count:
        case Property::animation_direction:
        case Property::animation_fill_mode:
        case Property::animation_play_state:
            return false;
        default:
            return true;
        }
    }

    static bool same_value_context(const ValueContext& first, const ValueContext& second) noexcept {
        return first.font_size == second.font_size &&
               first.root_font_size == second.root_font_size &&
               first.viewport.width == second.viewport.width &&
               first.viewport.height == second.viewport.height &&
               first.viewport.pixel_ratio == second.viewport.pixel_ratio &&
               first.parent_color == second.parent_color && first.color == second.color &&
               first.parent_font_weight == second.parent_font_weight;
    }

    // Gives the longhand `property` its unset value: the value of the
    // parent for a property that inherits, else the initial value.
    static void copy_unset(Property property, const Style* parent, Style& style) noexcept {
        copy_value(property, parent == nullptr || !inherits(property) ? initial_style() : *parent,
                   style);
    }

    // Sets `property` of applied_style_ to `value`, with the results of its
    // math functions when `uses_math` is true.
    std::expected<void, ValueResult> apply(Property property, std::span<const Token> value,
                                           bool uses_math, const ValueContext& context) noexcept {
        if (!uses_math) {
            return apply_value(property, value, context, applied_style_);
        }
        ValueContext math_context = context;
        // The basis of a background position is the box less the image.
        math_context.basis_can_be_negative = property == Property::background_position;
        const std::expected<MathValue, ValueResult> computed =
            resolve_math(value, math_context, math_);
        if (!computed) {
            return std::unexpected(computed.error());
        }
        math_context.math_lengths = computed->lengths;
        return apply_value(property, computed->tokens, math_context, applied_style_);
    }

    // Sets the parts of applied_style_ and applied_result_ that the longhand
    // `property` needs from `value` of its declaration.
    void apply_declaration(Property property, const Declaration& declaration,
                           std::span<const Token> value, bool uses_math,
                           const ValueContext& context, const Style& style) noexcept {
        // A shorthand sets all of its longhands in a copy; this longhand
        // takes its part. The next longhand of the same shorthand takes its
        // part from the same copy, when nothing that the value reads
        // changed: a value with var() or a transition value changes it.
        if (own_field_only(physical_property(declaration.property), property)) {
            // A simple longhand reads and writes only its own value: the
            // copy needs only that value.
            copy_value(property, style, applied_style_);
            applied_result_ = apply(property, value, uses_math, context);
            applied_declaration_ = nullptr;
        } else if (declaration.has_var || !overrides_.empty() ||
                   applied_declaration_ != &declaration ||
                   !same_value_context(applied_context_, context)) {
            // A value reads no other value of the style, so the copy needs only
            // the longhands of the shorthand.
            for (const Property longhand : longhands_of(declaration.property)) {
                copy_value(longhand, style, applied_style_);
            }
            applied_result_ = apply(declaration.property, value, uses_math, context);
            applied_declaration_ = declaration.has_var ? nullptr : &declaration;
            applied_context_ = context;
        }
    }

    // Sets the longhand `property` of `style` from its winning declaration,
    // which can be a shorthand.
    std::expected<void, Error> compute_property(Property property, const Candidate& winner,
                                                const Style* parent, const ValueContext& context,
                                                Style& style) noexcept {
        std::span<const Token> value = value_of(winner);
        switch (css_wide_keyword(value)) {
        case CssWideKeyword::inherit:
            copy_value(property, parent == nullptr ? initial_style() : *parent, style);
            return {};
        case CssWideKeyword::unset:
            copy_unset(property, parent, style);
            return {};
        case CssWideKeyword::initial:
            copy_value(property, initial_style(), style);
            return {};
        case CssWideKeyword::none:
            break;
        }
        const Declaration& declaration = *winner.declaration;
        if (declaration.has_var) {
            scratch_.clear();
            const std::expected<void, SubstitutionFailure> substituted =
                substitute(value, scratch_);
            if (out_of_memory_) {
                return std::unexpected(Error::out_of_memory);
            }
            if (!substituted) {
                // A value that is not valid after substitution makes the
                // property unset (CSS Variables 1, section 3.1).
                report_failure(winner, substituted.error());
                copy_unset(property, parent, style);
                return {};
            }
            value = trim_white_space(scratch_.span());
        }
        if (is_sound_property(property)) {
            return compute_sound(property, value, winner, parent, style);
        }
        const bool uses_math = declaration.has_var ? has_math(value) : declaration.has_math;
        // The tokens of a new value need a place that lives as long as the
        // styles.
        const bool keeps_list_tokens =
            (declaration.has_var || uses_math) &&
            (is_transition_longhand(property) || is_animation_longhand(property));
        apply_declaration(property, declaration, value, uses_math, context, style);
        Style& applied_style = applied_style_;
        const std::expected<void, ValueResult>& applied = applied_result_;
        if (!applied) {
            if (applied.error() == ValueResult::out_of_memory) {
                return std::unexpected(Error::out_of_memory);
            }
            // The parser checked each value with no var() and gave its
            // warning, but it does not know the table of the formulas.
            if (declaration.has_var || applied.error() == ValueResult::too_many_formulas ||
                applied.error() == ValueResult::too_many_track_lists) {
                MessageBuilder message;
                append_value_warning(message, value, declaration.name, declaration.property,
                                     applied.error());
                warn(winner, message.view());
            }
            if (!keeps_value(applied.error())) {
                copy_unset(property, parent, style);
                return {};
            }
        }
        // A url is relative to the file of its declaration.
        applied_style.background_image.source = winner.source;
        applied_style.nine_slice.source = winner.source;
        copy_value(property, applied_style, style);
        if (property == Property::color) {
            // A child does not inherit this number, so copy_value() does not
            // copy it.
            style.color_mix = applied_style.color_mix;
        }
        if (keeps_list_tokens) {
            // Each new value ends the use of applied_style_ for this one, so
            // math_ still has the tokens of applied_style_.
            return keep_list_tokens(property, uses_math ? math_.tokens.span() : value, style);
        }
        return {};
    }

    // Sets the sound of a -rk-sound-* property: the number of its name in
    // the sound names of these computed styles.
    std::expected<void, Error> compute_sound(Property property, std::span<const Token> value,
                                             const Candidate& winner, const Style* parent,
                                             Style& style) noexcept {
        const Declaration& declaration = *winner.declaration;
        const std::expected<std::string_view, ValueResult> name = parse_sound_name(value);
        std::expected<std::uint16_t, SoundNameFailure> number = std::uint16_t{0};
        if (name && !name->empty()) {
            number = sound_names_.add(*name);
        }
        if (!number && number.error() == SoundNameFailure::out_of_memory) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!name || !number) {
            // The parser checked each value with no var() and gave its
            // warning. A full table gives a warning for each value, with no
            // copy of the name, which can be long.
            MessageBuilder message;
            if (name) {
                message.append("the sound names are larger than ");
                write_decimal(message, SoundNames::max_bytes, 0, 0);
                message.append(" bytes: '").append(declaration.name).append("' has no sound");
                warn(winner, message.view());
            } else if (declaration.has_var) {
                append_value_warning(message, value, declaration.name, declaration.property,
                                     name.error());
                warn(winner, message.view());
            }
            copy_unset(property, parent, style);
            return {};
        }
        std::span(style.sounds)[sound_event_of(property)] = *number;
        return {};
    }

    // A transition or animation value keeps its tokens. After var()
    // substitution they are in the scratch list, so the value gets a copy in
    // the token list of the computed styles. point_lists() points the value
    // at the copy at the end, when the list does not move any more; until
    // then, code reads it through current().
    std::expected<void, Error> keep_list_tokens(Property property, std::span<const Token> value,
                                                Style& style) noexcept {
        const auto first = static_cast<std::uint32_t>(tokens_.size());
        if (const std::expected<void, Error> added = tokens_.append(value); !added) {
            return added;
        }
        ListTokens& kept = is_animation_longhand(property) ? animation_tokens(style, property)
                                                           : transition_tokens(style, property);
        kept.data = nullptr;
        kept.substituted = 1;
        constexpr std::uint32_t first_mask = (1U << 30U) - 1U;
        kept.first = first & first_mask;
        return {};
    }

    // A set of longhands, with one bit for each one.
    static constexpr std::size_t set_word_bits = 64;
    using LonghandSet =
        std::array<std::uint64_t, (longhand_count + set_word_bits - 1) / set_word_bits>;

    // Finds the winning declaration of each longhand, and gives the longhands
    // that have one. A shorthand takes part for each of its longhands.
    [[nodiscard]] LonghandSet find_winners(std::span<const Candidate*> winners) const noexcept {
        LonghandSet found{};
        for (const Candidate& candidate : candidates_.span()) {
            if (candidate.declaration->is_custom) {
                continue;
            }
            for (const Property longhand : longhands_of(candidate.declaration->property)) {
                const auto number = static_cast<std::size_t>(longhand);
                const Candidate*& winner = winners[number];
                if (winner == nullptr || candidate.key > winner->key) {
                    winner = &candidate;
                }
                std::span(found)[number / set_word_bits] |= std::uint64_t{1}
                                                            << (number % set_word_bits);
            }
        }
        return found;
    }

    // An element whose longhands the cascade computes.
    struct Element {
        NodeIndex index = no_node;
        const Style* parent = nullptr;
        // The winning declaration of each longhand, or null.
        std::span<const Candidate*> winners;
    };

    // Sets the longhand `property` of `style` from its winning declaration and
    // its running transition.
    std::expected<void, Error> compute_longhand(const Element& element, Property property,
                                                const ValueContext& context,
                                                Style& style) noexcept {
        const Candidate* winner = element.winners[static_cast<std::size_t>(property)];
        if (winner != nullptr) {
            if (const std::expected<void, Error> computed =
                    compute_property(property, *winner, element.parent, context, style);
                !computed) {
                return computed;
            }
        }
        if (!overrides_.empty()) {
            copy_value(property, style, base_style_);
            apply_overrides(element.index, property, style);
        }
        return {};
    }

    // Computes the longhands after font-size and color, in order. Most elements
    // have a declaration for only a few of them: `declared` has these.
    std::expected<void, Error> compute_after_color(const Element& element,
                                                   const LonghandSet& declared,
                                                   const ValueContext& context,
                                                   Style& style) noexcept {
        constexpr std::size_t first = static_cast<std::size_t>(Property::color) + 1;
        if (!overrides_.empty()) {
            // A transition can give a value to a longhand with no declaration.
            for (std::size_t number = first; number < longhand_count; ++number) {
                if (const std::expected<void, Error> computed =
                        compute_longhand(element, static_cast<Property>(number), context, style);
                    !computed) {
                    return computed;
                }
            }
            return {};
        }
        // The bits of font-size and color are in the first word.
        std::uint64_t skipped = (std::uint64_t{1} << first) - 1;
        std::size_t word_start = 0;
        for (const std::uint64_t word : declared) {
            for (std::uint64_t left = word & ~skipped; left != 0; left &= left - 1) {
                const std::size_t number =
                    word_start + static_cast<std::size_t>(std::countr_zero(left));
                if (const std::expected<void, Error> computed =
                        compute_longhand(element, static_cast<Property>(number), context, style);
                    !computed) {
                    return computed;
                }
            }
            skipped = 0;
            word_start += set_word_bits;
        }
        return {};
    }

    std::expected<void, Error> compute(NodeIndex index) noexcept {
        if (const std::expected<void, Error> collected = collect(index); !collected) {
            return collected;
        }
        Style& style = styles_[index];
        style.formulas = formulas_;
        const NodeIndex parent_index = node(index).parent;
        const Style* parent = parent_index == no_node ? nullptr : &styles_[parent_index];
        if (const std::expected<void, Error> computed = compute_custom(style, parent); !computed) {
            return computed;
        }
        // The custom properties of this element are known now; var() reads
        // them directly.
        custom_winners_.clear();
        first_entry_ = style.first_custom;
        entry_count_ = style.custom_count;

        std::array<const Candidate*, longhand_count> winner_storage{};
        const std::span<const Candidate*> winners(winner_storage);
        const LonghandSet declared = find_winners(winners);
        // An inherited property with no declaration gets the value of the
        // parent. em in font-size is a part of the font size of the parent.
        if (parent != nullptr) {
            copy_inherited_values(*parent, style);
        }
        ValueContext context{
            .font_size = parent == nullptr ? initial_font_size : parent->font_size,
            .root_font_size = root_font_size_,
            .viewport = viewport_,
            .parent_color = parent == nullptr ? black : parent->color,
            .color = style.color,
            .parent_font_weight = parent == nullptr ? normal_font_weight : parent->font_weight,
            .color_mixes = &color_mixes_,
            .formulas = formulas_,
            .math_lengths = {},
        };
        // font-size is the first longhand, so the other properties can use
        // it for em.
        static_assert(static_cast<std::size_t>(Property::font_size) == 0 &&
                      static_cast<std::size_t>(Property::color) == 1);
        const Element element{.index = index, .parent = parent, .winners = winners};
        if (const std::expected<void, Error> computed =
                compute_longhand(element, Property::font_size, context, style);
            !computed) {
            return computed;
        }
        context.font_size = style.font_size;
        if (parent_index == no_node && !has_root_) {
            // rem in the root element is its own font size, after the font
            // size itself.
            has_root_ = true;
            root_font_size_ = style.font_size;
            context.root_font_size = root_font_size_;
        }
        if (const std::expected<void, Error> computed =
                compute_longhand(element, Property::color, context, style);
            !computed) {
            return computed;
        }
        // currentcolor in the properties after color is its value.
        context.color = style.color;
        if (const std::expected<void, Error> computed =
                compute_after_color(element, declared, context, style);
            !computed) {
            return computed;
        }
        mark_from_parent(winners, parent != nullptr, style);
        // An inherited color-mix() still has the color for the parent.
        resolve_mixes(mix_resolver_, style);
        return compute_animations(element, context, style);
    }

    // The tokens of a list value now: keep_list_tokens() leaves a value with
    // var() with no pointer until the end of the cascade.
    [[nodiscard]] ListTokens current(ListTokens value) const noexcept {
        if (value.substituted) {
            value.data = tokens_.span().subspan(value.first).data();
        }
        return value;
    }

    // The items of the animation longhands of `style` for the place `item` in
    // animation-name. A shorter list repeats.
    [[nodiscard]] AnimationItem read_animation(const Style& style,
                                               std::size_t item) const noexcept {
        const auto read = [&](Property longhand) noexcept {
            const ListTokens value = current(animation_tokens(style, longhand));
            return read_animation_item(value, longhand, item % list_item_count(value), nullptr);
        };
        return AnimationItem{
            .name = read(Property::animation_name).name,
            .duration = read(Property::animation_duration).duration,
            .delay = read(Property::animation_delay).delay,
            .easing = read(Property::animation_timing_function).easing,
            .iterations = read(Property::animation_iteration_count).iterations,
            .direction = read(Property::animation_direction).direction,
            .fill = read(Property::animation_fill_mode).fill,
            .paused = read(Property::animation_play_state).paused,
        };
    }

    // Computes the keyframes of the animations of an element, after its style.
    std::expected<void, Error> compute_animations(const Element& element,
                                                  const ValueContext& context,
                                                  const Style& style) noexcept {
        const ListTokens names = current(animation_tokens(style, Property::animation_name));
        if (names.tokens().empty() || keyframes_rules_.empty()) {
            return {};
        }
        // The values of the element with no transition and no animation.
        base_style_.current_colors = style.current_colors;
        const Style& base = overrides_.empty() ? style : base_style_;
        const std::size_t count = list_item_count(names);
        for (std::size_t item = 0; item < count; ++item) {
            const std::string_view name =
                read_animation_item(names, Property::animation_name, item, nullptr).name;
            const auto rule = std::ranges::lower_bound(
                keyframes_rules_.span(), name, {},
                [](const FoundRule<KeyframesRule>& each) noexcept { return each.rule->name; });
            if (name.empty() || rule == keyframes_rules_.span().end() || rule->rule->name != name) {
                continue;
            }
            const ListTokens timing = animation_tokens(style, Property::animation_timing_function);
            const std::size_t first = keyframes_.values.size();
            if (const std::expected<void, Error> computed =
                    compute_keyframes(element, *rule, context, base);
                !computed) {
                return computed;
            }
            if (const std::expected<void, Error> added =
                    keyframes_.animations.push_back(ElementAnimation{
                        .node = element.index,
                        .item = static_cast<std::uint32_t>(item),
                        .settings = read_animation(style, item),
                        .timing = timing,
                        .timing_item =
                            static_cast<std::uint32_t>(item % list_item_count(current(timing))),
                        .first_value = static_cast<std::uint32_t>(first),
                        .value_count = static_cast<std::uint32_t>(keyframes_.values.size() - first),
                    });
                !added) {
                return added;
            }
        }
        return {};
    }

    // Adds the values of the keyframes of `found` for an element with the
    // style `base`, in the order of the properties and the offsets.
    std::expected<void, Error> compute_keyframes(const Element& element,
                                                 const FoundRule<KeyframesRule>& found,
                                                 const ValueContext& context,
                                                 const Style& base) noexcept {
        const std::size_t first = keyframes_.values.size();
        const std::span<const Keyframe> keyframes =
            sheets_[found.source].sheet->keyframes().subspan(found.rule->first_keyframe,
                                                             found.rule->keyframe_count);
        for (std::size_t number = 0; number < keyframes.size(); ++number) {
            if (const std::expected<void, Error> computed =
                    compute_keyframe(element, found.source, keyframes[number],
                                     static_cast<std::uint32_t>(number + 1), context, base);
                !computed) {
                return computed;
            }
        }
        // A property with no value at 0% or 100% has the value of the element
        // there. A real keyframe wins over it.
        LonghandSet known{};
        const std::size_t end = keyframes_.values.size();
        for (std::size_t index = first; index < end; ++index) {
            const Property property = keyframes_.values[index].property;
            const auto number = static_cast<std::size_t>(property);
            std::uint64_t& word = std::span(known)[number / set_word_bits];
            const std::uint64_t bit = std::uint64_t{1} << (number % set_word_bits);
            if ((word & bit) != 0) {
                continue;
            }
            word |= bit;
            for (const float offset : {0.0F, 1.0F}) {
                KeyframeValue value;
                value.property = property;
                value.offset = offset;
                value.value = read_animated(property, base);
                if (const std::expected<void, Error> added = keyframes_.values.push_back(value);
                    !added) {
                    return added;
                }
            }
        }
        const std::span<KeyframeValue> values = keyframes_.values.span().subspan(first);
        // The later one of two keyframes at the same place wins: it comes
        // first here.
        const auto place = [](const KeyframeValue& value) noexcept {
            return std::pair(value.property, value.offset);
        };
        std::ranges::sort(values,
                          [place](const KeyframeValue& left, const KeyframeValue& right) noexcept {
                              return place(left) == place(right) ? right.keyframe < left.keyframe
                                                                 : place(left) < place(right);
                          });
        const auto rest = std::ranges::unique(values, {}, place);
        keyframes_.values.truncate(keyframes_.values.size() - rest.size());
        return {};
    }

    // A keyframe for an element, and its last declaration of each longhand.
    struct KeyframeDeclarations {
        std::array<const Declaration*, longhand_count> last{};
        std::uint32_t source = 0;
    };

    // Computes the value of `property` of a keyframe in keyframe_style_. Gives
    // false when the keyframe has no value for it.
    std::expected<bool, Error> compute_keyframe_value(const Element& element,
                                                      const KeyframeDeclarations& declared,
                                                      Property property,
                                                      ValueContext context) noexcept {
        const auto number = static_cast<std::size_t>(property);
        const Declaration* const declaration = declared.last.at(number);
        const Candidate* const winner = element.winners[number];
        // An important declaration of the element wins over animations.
        if (declaration == nullptr || (winner != nullptr && winner->declaration->important)) {
            return false;
        }
        const StyleSheet& sheet = *sheets_[declared.source].sheet;
        const Candidate candidate{
            .declaration = declaration,
            .tokens = sheet.tokens(),
            .source = declared.source,
            .declaration_number =
                first_declaration_numbers_[declared.source] +
                static_cast<std::uint32_t>(declaration - sheet.declarations().data()),
            .key = {},
        };
        if (property == Property::font_size) {
            context.font_size =
                element.parent == nullptr ? initial_font_size : element.parent->font_size;
        }
        if (const std::expected<void, Error> computed =
                compute_property(property, candidate, element.parent, context, keyframe_style_);
            !computed) {
            return std::unexpected(computed.error());
        }
        keyframe_style_.current_colors =
            has_word(trim_white_space(value_of(candidate)), "currentcolor")
                ? current_background | current_accent
                : 0;
        return true;
    }

    // Adds the value of each property of one keyframe.
    std::expected<void, Error> compute_keyframe(const Element& element, std::uint32_t source,
                                                const Keyframe& keyframe, std::uint32_t number,
                                                const ValueContext& context,
                                                const Style& base) noexcept {
        const StyleSheet& sheet = *sheets_[source].sheet;
        KeyframeDeclarations declared{.source = source};
        for (const Declaration& declaration :
             sheet.declarations().subspan(keyframe.first_declaration, keyframe.declaration_count)) {
            for (const Property longhand : longhands_of(declaration.property)) {
                declared.last.at(static_cast<std::size_t>(longhand)) = &declaration;
            }
        }
        keyframe_style_ = base;
        keyframe_style_.formulas = formulas_;
        const std::expected<bool, Error> has_timing =
            compute_keyframe_value(element, declared, Property::animation_timing_function, context);
        if (!has_timing) {
            return std::unexpected(has_timing.error());
        }
        KeyframeValue result;
        result.offset = keyframe.offset;
        result.keyframe = number;
        if (*has_timing) {
            result.timing = animation_tokens(keyframe_style_, Property::animation_timing_function);
            result.easing = read_animation_item(current(result.timing),
                                                Property::animation_timing_function, 0, nullptr)
                                .easing;
        }
        for (std::size_t index = 0; index < longhand_count; ++index) {
            const auto property = static_cast<Property>(index);
            if (!is_animatable(property)) {
                continue;
            }
            const std::expected<bool, Error> computed =
                compute_keyframe_value(element, declared, property, context);
            if (!computed) {
                return std::unexpected(computed.error());
            }
            if (!*computed) {
                continue;
            }
            result.property = property;
            result.value = read_animated(property, keyframe_style_);
            keyframe_style_.color = base.color;
            if (const std::expected<void, Error> added = keyframes_.values.push_back(result);
                !added) {
                return added;
            }
        }
        return {};
    }

    // Copies the animations of a node that the cascade does not compute
    // again.
    std::expected<void, Error> keep_keyframes(const KeyframeSet& old,
                                              std::span<const ElementAnimation> kept) noexcept {
        for (ElementAnimation animation : kept) {
            const std::span<const KeyframeValue> values = old.values_of(animation);
            animation.first_value = static_cast<std::uint32_t>(keyframes_.values.size());
            if (const std::expected<void, Error> added = keyframes_.values.append(values); !added) {
                return added;
            }
            if (const std::expected<void, Error> added = keyframes_.animations.push_back(animation);
                !added) {
                return added;
            }
        }
        return {};
    }

    // Gives `property` of the element the value of its running transition,
    // after its declarations.
    void apply_overrides(NodeIndex index, Property property, Style& style) noexcept {
        while (next_override_ < overrides_.size() && overrides_[next_override_].node < index) {
            ++next_override_;
        }
        for (std::size_t number = next_override_;
             number < overrides_.size() && overrides_[number].node == index; ++number) {
            if (overrides_[number].property == property) {
                write_animated(property, overrides_[number].value, mix_resolver_, style,
                               viewport_.pixel_ratio);
            }
        }
    }

    // Sets the from_parent bits of the inherited properties with no
    // declaration of the element, or with inherit or unset, and the
    // current_colors bits.
    static void mark_from_parent(std::span<const Candidate*> winners, bool has_parent,
                                 Style& style) noexcept {
        const auto is_current = [&winners](Property property) noexcept {
            const Candidate* winner = winners[static_cast<std::size_t>(property)];
            const std::span<const Token> value =
                winner == nullptr ? std::span<const Token>() : trim_white_space(value_of(*winner));
            return has_word(value, "currentcolor");
        };
        style.current_colors = static_cast<std::uint8_t>(
            (is_current(Property::background_color) ? current_background : 0U) |
            (is_current(Property::accent_color) ? current_accent : 0U));
        if (!has_parent) {
            return;
        }
        for (const Property property :
             {Property::color, Property::text_shadow, Property::accent_color}) {
            const Candidate* winner = winners[static_cast<std::size_t>(property)];
            const CssWideKeyword keyword =
                winner == nullptr ? CssWideKeyword::inherit : css_wide_keyword(value_of(*winner));
            // color: currentcolor is the color of the parent.
            const bool current = property == Property::color && is_current(property);
            if (keyword == CssWideKeyword::inherit || keyword == CssWideKeyword::unset || current) {
                style.from_parent =
                    static_cast<std::uint8_t>(style.from_parent | inherited_bit(property));
            }
        }
    }

    const Dom* dom_;
    // The values of running transitions in node order, and the first one
    // that the cascade did not use yet.
    std::span<const StyleOverride> overrides_;
    std::size_t next_override_ = 0;
    const ColorMixes* known_mixes_;
    LengthFormulas* formulas_;
    const InlineStyles* inline_styles_;
    std::span<const StyleSheetInput> sheets_;
    ElementStates states_;
    SelectorMatcher matcher_;
    DiagnosticSink inline_diagnostics_;
    Viewport viewport_;
    HostAllocator allocator_;
    Array<Style> styles_;
    Array<CustomProperty> custom_properties_;
    Array<Token> tokens_;
    Array<RegisteredProperty> registered_;
    Array<Candidate> candidates_;
    // The rule index: the keys of the selectors of each sheet, sorted by
    // key_less(). The keys of sheet N are from first_keys_[N] to
    // first_keys_[N + 1].
    Array<RuleKey> keys_;
    // RuleKey::ancestors of each key in keys_, close together: a group can have
    // many keys, and each element of the group reads this value of all of them.
    Array<std::uint64_t> needed_ancestors_;
    Array<std::uint32_t> first_keys_;
    // The rules that match the current element in the current sheet.
    Array<RuleMatch> matches_;
    // The number of the last call of match_rules().
    std::uint32_t round_ = 0;
    // The chains of the rules of each sheet. The ones of sheet N start at
    // first_chains_[N].
    Array<RuleChain> chains_;
    Array<std::uint32_t> first_chains_;
    // The table of the matcher, or empty when no selector needs it.
    Array<SelectorMatcher::KnownResult> known_results_;
    // For each node, the key bits of all of its ancestors.
    Array<std::uint64_t> ancestor_bits_;
    // The places of each node when a sheet counts siblings, or empty.
    Array<SiblingPlaces> places_;
    Array<CustomWinner> custom_winners_;
    Array<Token> scratch_;
    Array<std::uint32_t> first_declaration_numbers_;
    Array<std::uint8_t> reported_;
    // For each sheet, the index of its results in media_results_.
    Array<std::uint32_t> first_media_results_;
    // 1 when the viewport matches a sheet or an @media block, else 0.
    Array<std::uint8_t> media_results_;
    // For each sheet, the index of its first layer use in layer_places_, and
    // for each layer use, the place of its layer in the cascade order. Empty
    // when no sheet has a layer.
    Array<std::uint32_t> first_layer_places_;
    Array<std::uint32_t> layer_places_;
    // The place of the rules in no layer, after all layers.
    std::uint32_t last_layer_place_ = 0;
    // For each node, the states that a selector tested on it.
    Array<std::uint8_t> tested_;
    SoundNames sound_names_;
    ColorMixes color_mixes_;
    ColorMixResolver mix_resolver_{color_mixes_};
    MathScratch math_;
    // The @keyframes rule of each name, in the order of the names.
    Array<FoundRule<KeyframesRule>> keyframes_rules_;
    KeyframeSet keyframes_;
    // The style with the values of one keyframe.
    Style keyframe_style_{};
    // With overrides: the style of the current element without them.
    Style base_style_{};
    // The warning flags of the caller, or reported_.
    Array<std::uint8_t>* flags_;
    // The custom properties of the current element.
    std::uint32_t first_entry_ = 0;
    std::uint32_t entry_count_ = 0;
    // How many of them the children inherit.
    std::uint32_t inherited_count_ = 0;
    // The depth of var() calls in fallbacks in the current variable.
    int depth_ = 0;
    // The number of variables that the cascade resolves now, one inside the
    // other.
    int chain_length_ = 0;
    // The variable with no value of the last substitution failure.
    std::string_view missing_;
    // The custom property where the cycle of the last cycle failure starts,
    // or null.
    const CustomWinner* cycle_start_ = nullptr;
    bool out_of_memory_ = false;
    // The font size of the root element, for rem, after the cascade computes
    // it.
    float root_font_size_ = initial_font_size;
    bool has_root_ = false;
    // The last value that compute_property() applied, for the next longhand
    // of the same declaration (a shorthand gives all of its longhands at
    // once): the declaration, the value context, and the result.
    const Declaration* applied_declaration_ = nullptr;
    ValueContext applied_context_{};
    Style applied_style_{};
    std::expected<void, ValueResult> applied_result_;
};

// True for a node that a browser puts into the head when it comes before the
// content of a page (HTML, "The before head insertion mode").
bool is_head_content(const Node& node) noexcept {
    if (node.kind == NodeKind::text) {
        return std::ranges::all_of(node.name_or_text, is_white_space);
    }
    constexpr std::array<std::string_view, 8> names = {
        "base", "link", "meta", "noscript", "script", "style", "template", "title",
    };
    return std::ranges::contains(names, node.name_or_text);
}

// True for the first top-level element of the content of a document with no
// html element. A browser puts the elements before it into the head, so they
// are not its siblings.
bool starts_content(const Dom& dom, NodeIndex index) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    if (nodes[index].parent != no_node || is_head_content(nodes[index])) {
        return false;
    }
    NodeIndex before = nodes[index].previous_sibling;
    while (before != no_node && is_head_content(nodes[before])) {
        before = nodes[before].previous_sibling;
    }
    return before == no_node;
}

// The nearest element before `index` with the same parent, or no_node.
NodeIndex previous_element(const Dom& dom, NodeIndex index) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    NodeIndex before = nodes[index].previous_sibling;
    while (before != no_node && nodes[before].kind != NodeKind::element) {
        before = nodes[before].previous_sibling;
    }
    return before == no_node || starts_content(dom, index) ? no_node : before;
}

// The nearest element after `index` with the same parent, or no_node.
NodeIndex next_element(const Dom& dom, NodeIndex index) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    NodeIndex after = nodes[index].next_sibling;
    while (after != no_node && nodes[after].kind != NodeKind::element) {
        after = nodes[after].next_sibling;
    }
    return after == no_node || starts_content(dom, after) ? no_node : after;
}

} // namespace

std::expected<Array<SiblingPlaces>, Error> count_siblings(const Dom& dom,
                                                          const HostAllocator& allocator) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    Array<SiblingPlaces> places(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = places.reserve(nodes.size()); !reserved) {
        return std::unexpected(reserved.error());
    }
    const auto place_of = [&places](NodeIndex index,
                                    SiblingCount count) noexcept -> std::uint32_t& {
        return std::span(places[index])[static_cast<std::size_t>(count)];
    };
    // A node comes before its later siblings. The search for the same type
    // stops at the nearest element of that type, which has the count of the
    // ones before it.
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        places.push_back_within_capacity(SiblingPlaces{1, 1, 1, 1});
        if (nodes[index].kind != NodeKind::element) {
            continue;
        }
        NodeIndex before = previous_element(dom, index);
        if (before != no_node) {
            place_of(index, SiblingCount::child) = place_of(before, SiblingCount::child) + 1;
        }
        while (before != no_node && nodes[before].name_or_text != nodes[index].name_or_text) {
            before = previous_element(dom, before);
        }
        if (before != no_node) {
            place_of(index, SiblingCount::of_type) = place_of(before, SiblingCount::of_type) + 1;
        }
    }
    for (auto index = static_cast<NodeIndex>(nodes.size()); index-- > 0;) {
        if (nodes[index].kind != NodeKind::element) {
            continue;
        }
        NodeIndex after = next_element(dom, index);
        if (after != no_node) {
            place_of(index, SiblingCount::last_child) =
                place_of(after, SiblingCount::last_child) + 1;
        }
        while (after != no_node && nodes[after].name_or_text != nodes[index].name_or_text) {
            after = next_element(dom, after);
        }
        if (after != no_node) {
            place_of(index, SiblingCount::last_of_type) =
                place_of(after, SiblingCount::last_of_type) + 1;
        }
    }
    return places;
}

SelectorMatcher::SelectorMatcher(const Dom& dom, const ElementStates& states,
                                 std::span<const SiblingPlaces> places) noexcept
    : dom_(&dom), states_(states), places_(places) {
    const std::span<const Node> nodes = dom.nodes();
    // The first node has no parent, and its siblings are the other ones.
    for (NodeIndex index = nodes.empty() ? no_node : 0; index != no_node;
         index = nodes[index].next_sibling) {
        if (nodes[index].kind == NodeKind::element && nodes[index].name_or_text == "html") {
            html_ = index;
            break;
        }
    }
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
bool SelectorMatcher::matches_compound(const StyleSheet& sheet, const Compound& compound,
                                       Subject subject) const noexcept {
    return std::ranges::all_of(
        sheet.simple_selectors().subspan(compound.first_simple, compound.simple_count),
        // NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
        [&](const SimpleSelector& simple) noexcept {
            return matches_simple(sheet, simple, subject);
        });
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
bool SelectorMatcher::matches_simple(const StyleSheet& sheet, const SimpleSelector& simple,
                                     Subject subject) const noexcept {
    const Node& element = node(subject.node);
    switch (simple.kind) {
    case SimpleSelectorKind::universal:
        return true;
    case SimpleSelectorKind::type:
        // Element names are in lower case, and type selectors do not depend
        // on ASCII case.
        return equals_ignoring_ascii_case(simple.name, element.name_or_text);
    case SimpleSelectorKind::id: {
        const Attribute* id_attribute = dom_->find_attribute(element, "id");
        return id_attribute != nullptr && id_attribute->value == simple.name;
    }
    case SimpleSelectorKind::class_name: {
        const Attribute* classes = dom_->find_attribute(element, "class");
        // Class names depend on case, as in a browser.
        return classes != nullptr && any_word(classes->value, [&](std::string_view word) noexcept {
                   return word == simple.name;
               });
    }
    case SimpleSelectorKind::pseudo_class:
        return matches_pseudo_class(simple.pseudo_class, subject);
    case SimpleSelectorKind::attribute:
        return matches_attribute(simple, element);
    case SimpleSelectorKind::position:
        return matches_place(simple, subject.node);
    case SimpleSelectorKind::selector_list:
        return matches_list(sheet, simple, subject);
    }
    std::unreachable();
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
bool SelectorMatcher::matches_list(const StyleSheet& sheet, const SimpleSelector& simple,
                                   Subject subject) const noexcept {
    const bool none = simple.list_test == ListTest::none;
    if (known_.empty() || !simple.has_inner_lists) {
        return matches_any(sheet, simple, subject) != none;
    }
    // A new result can replace an older one with the same place in the table.
    // A known result has already set the tested states.
    constexpr std::uint64_t spread = 0x9E3779B97F4A7C15U;
    constexpr unsigned spread_shift = 32;
    const std::uint64_t hash =
        ((std::uint64_t{simple.first_selector} << spread_shift) ^ subject.node) * spread;
    KnownResult& known =
        known_[static_cast<std::size_t>(hash >> spread_shift) & (known_.size() - 1)];
    if (known.round != round_ || known.list != simple.first_selector ||
        known.node != subject.node || known.beside != subject.beside) {
        const bool result = matches_any(sheet, simple, subject);
        known = KnownResult{
            .list = simple.first_selector,
            .node = subject.node,
            .round = round_,
            .beside = subject.beside,
            .result = result,
        };
    }
    return known.result != none;
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
bool SelectorMatcher::matches_any(const StyleSheet& sheet, const SimpleSelector& simple,
                                  Subject subject) const noexcept {
    return std::ranges::any_of(
        sheet.selectors().subspan(simple.first_selector, simple.selector_count),
        // NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
        [&](const Selector& selector) noexcept { return matches(sheet, selector, subject); });
}

bool SelectorMatcher::matches_place(const SimpleSelector& simple, NodeIndex index) const noexcept {
    // The place is step * n + offset for an n of 0 or more.
    const std::int64_t distance = std::int64_t{place(index, simple.count)} - simple.offset;
    if (simple.step == 0) {
        return distance == 0;
    }
    return distance % simple.step == 0 && distance / simple.step >= 0;
}

bool SelectorMatcher::matches_attribute(const SimpleSelector& simple,
                                        const Node& element) const noexcept {
    // Attribute names are in lower case, and the selector name does not
    // depend on ASCII case.
    const std::span<const Attribute> attributes = dom_->attributes(element);
    const auto found =
        std::ranges::find_if(attributes, [&simple](const Attribute& attribute) noexcept {
            return equals_ignoring_ascii_case(simple.name, attribute.name);
        });
    if (found == attributes.end()) {
        return false;
    }
    const std::string_view value = found->value;
    const std::string_view wanted = simple.value;
    const auto same_character = [&simple](char left, char right) noexcept {
        return simple.any_case ? to_ascii_lower(left) == to_ascii_lower(right) : left == right;
    };
    const auto same = [&](std::string_view text) noexcept {
        return std::ranges::equal(text, wanted, same_character);
    };
    // The operators that look at a part of the value never find an empty
    // text.
    switch (simple.attribute_match) {
    case AttributeMatch::exists:
        return true;
    case AttributeMatch::equals:
        return same(value);
    case AttributeMatch::has_word:
        return any_word(value, same);
    case AttributeMatch::equals_or_starts_with_dash:
        return same(value) || (value.size() > wanted.size() && value[wanted.size()] == '-' &&
                               same(value.substr(0, wanted.size())));
    case AttributeMatch::starts_with:
        return !wanted.empty() && same(value.substr(0, wanted.size()));
    case AttributeMatch::ends_with:
        return !wanted.empty() && value.size() >= wanted.size() &&
               same(value.substr(value.size() - wanted.size()));
    case AttributeMatch::contains:
        return !wanted.empty() && !std::ranges::search(value, wanted, same_character).empty();
    }
    std::unreachable();
}

bool SelectorMatcher::has_state(Subject subject, std::uint8_t state) const noexcept {
    const NodeIndex index = subject.node;
    if (!states_.tested.empty()) {
        const unsigned beside = subject.beside ? tested_for_later_siblings : 0U;
        states_.tested[index] = static_cast<std::uint8_t>(beside | states_.tested[index] | state);
    }
    return (states_.all & state) != 0 ||
           (!states_.bits.empty() && (states_.bits[index] & state) != 0);
}

bool SelectorMatcher::has_missing_value(Subject subject) const noexcept {
    const Node& element = node(subject.node);
    if (!is_required(*dom_, element)) {
        return false;
    }
    return control_type(*dom_, element) == ControlType::checkbox
               ? !has_state(subject, element_state_checked)
               : has_state(subject, element_state_blank);
}

bool SelectorMatcher::is_empty(const Node& element) const noexcept {
    // The text of a text input is a child here, but not in a browser.
    if (element.name_or_text == "input") {
        return true;
    }
    for (NodeIndex child = element.first_child; child != no_node;
         child = node(child).next_sibling) {
        if (node(child).kind == NodeKind::element || !node(child).name_or_text.empty()) {
            return false;
        }
    }
    return true;
}

bool SelectorMatcher::matches_pseudo_class(PseudoClass pseudo_class,
                                           Subject subject) const noexcept {
    const NodeIndex index = subject.node;
    const Node& element = node(index);
    switch (pseudo_class) {
    case PseudoClass::hover:
        return has_state(subject, element_state_hover);
    case PseudoClass::active:
        return has_state(subject, element_state_active);
    case PseudoClass::disabled:
        return dom_->is_disabled(element);
    case PseudoClass::enabled:
        return dom_->is_enabled(element);
    case PseudoClass::focus:
        return has_state(subject, element_state_focus);
    case PseudoClass::focus_visible:
        return has_state(subject, element_state_focus_visible);
    case PseudoClass::focus_within:
        return has_state(subject, element_state_focus_within);
    case PseudoClass::checked:
        return has_state(subject, element_state_checked);
    case PseudoClass::root:
    case PseudoClass::top_level_nesting:
        // A browser puts all elements in an html element. In a document that
        // has none, each element with no parent is a root, so that all
        // elements get the variables of :root.
        return html_ == no_node ? element.parent == no_node : index == html_;
    case PseudoClass::host:
        return false;
    case PseudoClass::first_child:
        return previous_element(*dom_, index) == no_node;
    case PseudoClass::last_child:
        return next_element(*dom_, index) == no_node;
    case PseudoClass::only_child:
        return previous_element(*dom_, index) == no_node && next_element(*dom_, index) == no_node;
    case PseudoClass::only_of_type:
        return place(index, SiblingCount::of_type) == 1 &&
               place(index, SiblingCount::last_of_type) == 1;
    case PseudoClass::empty:
        return is_empty(element);
    case PseudoClass::required:
        return is_required(*dom_, element);
    case PseudoClass::optional:
        return Dom::is_form_control(element) && !is_required(*dom_, element);
    case PseudoClass::read_only:
        return !is_read_write(*dom_, element);
    case PseudoClass::read_write:
        return is_read_write(*dom_, element);
    case PseudoClass::placeholder_shown:
        return has_placeholder(*dom_, element) && has_state(subject, element_state_blank);
    case PseudoClass::indeterminate:
        return element.name_or_text == "progress" &&
               dom_->find_attribute(element, "value") == nullptr;
    case PseudoClass::valid:
        return has_validity(*dom_, element) && !has_missing_value(subject);
    case PseudoClass::invalid:
        return has_validity(*dom_, element) && has_missing_value(subject);
    }
    std::unreachable();
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
SelectorMatcher::Subject SelectorMatcher::find_sibling(const StyleSheet& sheet,
                                                       const Compound& compound, NodeIndex index,
                                                       Combinator combinator) const noexcept {
    Subject sibling{.node = previous_element(*dom_, index), .beside = true};
    while (sibling.node != no_node && !matches_compound(sheet, compound, sibling)) {
        sibling.node = combinator == Combinator::next_sibling
                           ? no_node
                           : previous_element(*dom_, sibling.node);
    }
    return sibling;
}

// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
SelectorMatcher::Subject SelectorMatcher::find_ancestor(const StyleSheet& sheet,
                                                        const Compound& compound, NodeIndex index,
                                                        Combinator combinator) const noexcept {
    Subject ancestor{.node = node(index).parent, .beside = false};
    while (ancestor.node != no_node && !matches_compound(sheet, compound, ancestor)) {
        ancestor.node = combinator == Combinator::child ? no_node : node(ancestor.node).parent;
    }
    return ancestor;
}

// Matches the compounds from right to left. When a combinator finds no
// element, the search goes back to the last '~' with the same parent, or
// else to the last descendant combinator, and looks for the next element
// there. An older '~' or descendant combinator cannot help: it can only find
// elements that the last one looks at too. So this needs no recursion for the
// compounds, only for the lists in pseudo-classes.
// NOLINTNEXTLINE(misc-no-recursion): the parser limits the depth of lists.
bool SelectorMatcher::matches(const StyleSheet& sheet, const Selector& selector,
                              Subject subject) const noexcept {
    const std::span<const Compound> compounds =
        sheet.compounds().subspan(selector.first_compound, selector.compound_count);
    if (selector.matches_nothing || !matches_compound(sheet, compounds[0], subject)) {
        return false;
    }
    // Where the search continues: the compound to the right of the next
    // combinator, and the element to start from.
    struct Place {
        std::size_t compound;
        NodeIndex node;
    };
    Place retry_sibling{.compound = 0, .node = no_node};
    Place retry_ancestor{.compound = 0, .node = no_node};
    Place current{.compound = 0, .node = subject.node};
    while (current.compound + 1 < compounds.size()) {
        const Combinator combinator = compounds[current.compound].combinator;
        const Compound& next = compounds[current.compound + 1];
        const bool beside =
            combinator == Combinator::next_sibling || combinator == Combinator::subsequent_sibling;
        const NodeIndex found = beside ? find_sibling(sheet, next, current.node, combinator).node
                                       : find_ancestor(sheet, next, current.node, combinator).node;
        if (found == no_node) {
            // Other siblings have the same parent, so they help only for '+'.
            if (combinator == Combinator::next_sibling && retry_sibling.node != no_node) {
                current = retry_sibling;
                continue;
            }
            if (combinator == Combinator::descendant || retry_ancestor.node == no_node) {
                return false;
            }
            current = retry_ancestor;
            retry_sibling.node = no_node;
            continue;
        }
        if (combinator == Combinator::subsequent_sibling) {
            retry_sibling = Place{.compound = current.compound, .node = found};
        } else if (!beside) {
            retry_sibling.node = no_node;
        }
        if (combinator == Combinator::descendant) {
            retry_ancestor = Place{.compound = current.compound, .node = found};
        }
        current = Place{.compound = current.compound + 1, .node = found};
    }
    return true;
}

bool SelectorMatcher::matches_rule(const StyleSheet& sheet, const Rule& rule,
                                   NodeIndex index) const noexcept {
    return std::ranges::any_of(
        sheet.selectors().subspan(rule.first_selector, rule.selector_count),
        [&](const Selector& selector) noexcept { return matches(sheet, selector, index); });
}

void ComputedStyles::Parts::point_lists() noexcept {
    const auto point = [this](ListTokens& value) noexcept {
        if (value.substituted) {
            value.data = tokens.span().subspan(value.first).data();
        }
    };
    if (tokens.empty()) {
        return;
    }
    for (Style& style : styles.span()) {
        std::ranges::for_each(style.transitions, point);
        std::ranges::for_each(style.animations, point);
    }
    for (ElementAnimation& animation : keyframes.animations.span()) {
        point(animation.timing);
    }
    for (KeyframeValue& value : keyframes.values.span()) {
        point(value.timing);
    }
}

std::expected<ComputedStyles, Error>
compute_styles(const Dom& dom, const InlineStyles& inline_styles,
               std::span<const StyleSheetInput> sheets, const DiagnosticSink& inline_diagnostics,
               const Viewport& viewport, const HostAllocator& allocator,
               const ElementStates& states, Array<std::uint8_t>* reported,
               std::span<const StyleOverride> overrides, const ColorMixes* known_mixes,
               LengthFormulas* formulas) noexcept {
    return Cascader(dom, inline_styles, sheets, inline_diagnostics, viewport, allocator, states,
                    reported, overrides, known_mixes, formulas)
        .run();
}

std::expected<KeyframeSet, Error>
recompute_styles(ComputedStyles& computed, const Dom& dom, const InlineStyles& inline_styles,
                 std::span<const StyleSheetInput> sheets, const Viewport& viewport,
                 const HostAllocator& allocator, const ElementStates& states,
                 std::span<const std::uint8_t> roots, Array<NodeIndex>& changed,
                 LengthFormulas* formulas) noexcept {
    return Cascader(dom, inline_styles, sheets, DiagnosticSink::none(), viewport, allocator, states,
                    nullptr, {}, nullptr, formulas)
        .recompute(computed, roots, changed);
}

} // namespace rakit::ui
