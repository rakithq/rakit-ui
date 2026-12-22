#pragma once

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/color_mixes.hpp"
#include "core/css_parser.hpp"
#include "core/css_tokenizer.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/keyframes.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/sound_names.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// The states of an element that pseudo-classes match: one byte of bits for
// each node.
constexpr std::uint8_t element_state_hover = 1U;
constexpr std::uint8_t element_state_active = 2U;
constexpr std::uint8_t element_state_focus = 4U;
// A checkbox that is checked.
constexpr std::uint8_t element_state_checked = 8U;
// The element with the focus, when the player must see the focus.
constexpr std::uint8_t element_state_focus_visible = 16U;
// The element with the focus, and each element around it.
constexpr std::uint8_t element_state_focus_within = 32U;
// A text input with no text.
constexpr std::uint8_t element_state_blank = 64U;
// Not a state: only in the tested bits of a node, when a selector tested a
// state of the node for an element after it, as in "input:checked + label".
constexpr std::uint8_t tested_for_later_siblings = 128U;

// A custom property of an element, such as "--accent: #f80", with each
// var() in its value already replaced.
struct CustomProperty {
    std::string_view name;
    // The tokens of the value, in the token list of the computed styles.
    std::uint32_t first_token;
    // missing_value for a property with no value.
    std::uint32_t token_count;
};

// The token count of a custom property that has no value: it was in a cycle,
// or a var() in it had no value.
constexpr std::uint32_t missing_value = 0xFFFFFFFFU;

// A custom property with an @property rule.
struct RegisteredProperty {
    // The name, and the value of an element with no other value.
    CustomProperty start;
    bool inherits;
    // As in PropertyRule.
    bool any_syntax;
};

// The property `name` in `registered`, which is in the order of the names, or
// null.
inline const RegisteredProperty* find_registered(std::span<const RegisteredProperty> registered,
                                                 std::string_view name) noexcept {
    const auto found =
        std::ranges::lower_bound(registered, name, {}, [](const RegisteredProperty& each) noexcept {
            return each.start.name;
        });
    return found != registered.end() && found->start.name == name ? &*found : nullptr;
}

// A style sheet for the cascade, and where its warnings go.
struct StyleSheetInput {
    const StyleSheet* sheet;
    DiagnosticSink diagnostics;
    // True for the built-in sheet of the library, whose normal declarations
    // come before all author declarations.
    bool user_agent;
};

// The computed values of each node of a DOM. The style and the node have the
// same index.
class ComputedStyles {
  public:
    // All arrays of the computed styles, for recompute_styles().
    struct Parts {
        Array<Style> styles;
        Array<CustomProperty> custom_properties;
        Array<Token> tokens;
        // In the order of their names.
        Array<RegisteredProperty> registered;
        Array<std::uint8_t> tested;
        SoundNames sound_names;
        ColorMixes color_mixes;
        // The animations of the elements.
        KeyframeSet keyframes;
        // The sizes of the custom properties and of the tokens after the
        // last full cascade: recompute_styles() adds entries, and does not
        // remove the old ones.
        std::size_t full_custom_count;
        std::size_t full_token_count;

        // Points each transition and animation value with var() or a math
        // function at its place in `tokens`: the list can move when it grows.
        void point_lists() noexcept;
    };

    explicit ComputedStyles(Parts parts) noexcept
        : styles_(std::move(parts.styles)), custom_properties_(std::move(parts.custom_properties)),
          tokens_(std::move(parts.tokens)), registered_(std::move(parts.registered)),
          tested_(std::move(parts.tested)), sound_names_(std::move(parts.sound_names)),
          color_mixes_(std::move(parts.color_mixes)), keyframes_(std::move(parts.keyframes)),
          full_custom_count_(parts.full_custom_count), full_token_count_(parts.full_token_count) {}

    // Gives all arrays away. The object then has no styles.
    [[nodiscard]] Parts release_parts() noexcept {
        return Parts{
            .styles = std::move(styles_),
            .custom_properties = std::move(custom_properties_),
            .tokens = std::move(tokens_),
            .registered = std::move(registered_),
            .tested = std::move(tested_),
            .sound_names = std::move(sound_names_),
            .color_mixes = std::move(color_mixes_),
            .keyframes = std::move(keyframes_),
            .full_custom_count = full_custom_count_,
            .full_token_count = full_token_count_,
        };
    }

    [[nodiscard]] std::span<const Style> styles() const noexcept { return styles_.span(); }
    // Gives the style array away. The object then has no styles.
    [[nodiscard]] Array<Style> release_styles() noexcept { return std::move(styles_); }

    // For each node, the state bits that a selector tested on it (see
    // ElementStates::tested): a change of a state bit of a node changes
    // styles only when the bit is here. Empty when the cascade did not keep
    // them.
    [[nodiscard]] std::span<const std::uint8_t> tested_states() const noexcept {
        return tested_.span();
    }

    // The color-mix() values with currentcolor of the styles.
    [[nodiscard]] const ColorMixes& color_mixes() const noexcept { return color_mixes_; }

    // The animations that the styles give to the elements.
    [[nodiscard]] const KeyframeSet& keyframes() const noexcept { return keyframes_; }

    // The custom property `name` of the node at `index`, or null.
    [[nodiscard]] const CustomProperty* find_custom(NodeIndex index,
                                                    std::string_view name) const noexcept {
        const Style& style = styles_[index];
        for (const CustomProperty& property :
             custom_properties_.span().subspan(style.first_custom, style.custom_count)) {
            if (property.name == name) {
                return property.token_count == missing_value ? nullptr : &property;
            }
        }
        const RegisteredProperty* const known = find_registered(registered_.span(), name);
        return known == nullptr || known->start.token_count == missing_value ? nullptr
                                                                             : &known->start;
    }

    // The sound name of the event `event` (an rkui_sound_event value) of the
    // node at `index`, or an empty name when it has no sound.
    [[nodiscard]] std::string_view sound_name(NodeIndex index, std::size_t event) const noexcept {
        const std::uint16_t number = std::span(styles_[index].sounds)[event];
        return number == 0 ? std::string_view() : sound_names_.name(number);
    }

    [[nodiscard]] std::span<const Token> tokens(const CustomProperty& property) const noexcept {
        return tokens_.span().subspan(property.first_token, property.token_count);
    }

    // Writes the computed value of the property `name` of the node at
    // `index`, as a browser gives it. When `box` is a box after layout, the
    // sizes, margins and paddings give their used value in px, as in a
    // browser. A browser gives a min size of auto as 0px, except for a flex
    // or grid item. A custom property that the node does not have gives an empty
    // value. Gives Error::invalid_argument for a property that the library
    // does not support.
    // `shown`, when it is not empty, has the styles to read in place of the
    // computed styles: the styles with the values of running transitions.
    template <class Writer>
    std::expected<void, Error> write_property(NodeIndex index, std::string_view name,
                                              Writer& writer, const LayoutBox* box = nullptr,
                                              bool is_item = false,
                                              std::span<const Style> shown = {}) const noexcept {
        const Style& style = shown.empty() ? styles_[index] : shown[index];
        if (name.starts_with("--")) {
            if (const CustomProperty* property = find_custom(index, name); property != nullptr) {
                write_tokens(tokens(*property), writer);
            }
            return {};
        }
        const std::expected<Property, ValueResult> found = find_property(name);
        if (!found) {
            return std::unexpected(Error::invalid_argument);
        }
        // A shorthand has no computed value of its own. A logical name such
        // as border-inline-start can also be the name of a shorthand.
        const Property property = physical_property(*found);
        if (is_shorthand(property)) {
            return std::unexpected(Error::invalid_argument);
        }
        // The number of a sound name is a place in the table of these
        // computed styles. The shown styles can come from another cascade,
        // and a transition never changes a sound.
        if (is_sound_property(property)) {
            const std::string_view sound = sound_name(index, sound_event_of(property));
            if (sound.empty()) {
                writer.append("none");
                return {};
            }
            // A name has no backslash, and it can have a quote from a
            // string in single quotes: the quote gets a backslash.
            writer.append("\"");
            for (std::size_t start = 0; start < sound.size();) {
                const std::size_t quote = std::min(sound.find('"', start), sound.size());
                writer.append(sound.substr(start, quote - start));
                if (quote < sound.size()) {
                    writer.append("\\\"");
                }
                start = quote + 1;
            }
            writer.append("\"");
            return {};
        }
        if (box != nullptr && box->displayed && write_used_value(property, *box, style, writer)) {
            return {};
        }
        if ((property == Property::min_width || property == Property::min_height) &&
            length_value(property, style)->is_auto() && !is_item) {
            detail::write_length(writer, 0.0F);
            return {};
        }
        write_value(property, style, writer);
        return {};
    }

  private:
    // Writes the used value of a size, a margin or a padding, and gives true
    // for these properties.
    template <class Writer>
    static bool write_used_value(Property property, const LayoutBox& box, const Style& style,
                                 Writer& writer) noexcept {
        const bool border_box = style.box_sizing == BoxSizing::border_box;
        float value = 0.0F;
        switch (property) {
        case Property::width:
            value = border_box ? box.width
                               : box.width - box.border.left - box.border.right - box.padding.left -
                                     box.padding.right;
            break;
        case Property::height:
            value = border_box ? box.height
                               : box.height - box.border.top - box.border.bottom - box.padding.top -
                                     box.padding.bottom;
            break;
        case Property::margin_top:
            value = box.margin.top;
            break;
        case Property::margin_right:
            value = box.margin.right;
            break;
        case Property::margin_bottom:
            value = box.margin.bottom;
            break;
        case Property::margin_left:
            value = box.margin.left;
            break;
        case Property::padding_top:
            value = box.padding.top;
            break;
        case Property::padding_right:
            value = box.padding.right;
            break;
        case Property::padding_bottom:
            value = box.padding.bottom;
            break;
        case Property::padding_left:
            value = box.padding.left;
            break;
        default:
            return false;
        }
        detail::write_length(writer, value);
        return true;
    }

    Array<Style> styles_;
    Array<CustomProperty> custom_properties_;
    Array<Token> tokens_;
    Array<RegisteredProperty> registered_;
    Array<std::uint8_t> tested_;
    SoundNames sound_names_;
    ColorMixes color_mixes_;
    KeyframeSet keyframes_;
    std::size_t full_custom_count_ = 0;
    std::size_t full_token_count_ = 0;
};

// The states of the elements for the cascade.
struct ElementStates {
    // The state bits of each node (element_state_hover), or empty when no
    // element has a state.
    std::span<const std::uint8_t> bits;
    // State bits that each element gets, so that the rules with :hover or
    // :active can apply and give their warnings.
    std::uint8_t all = 0;
    // When not empty, one byte for each node: the matcher adds the bit of
    // each state that a selector tests on the node. A change of the other
    // states of the node cannot change a style.
    std::span<std::uint8_t> tested;
};

// The places of an element among the elements with the same parent, one for
// each SiblingCount. The first place is 1.
using SiblingPlaces = std::array<std::uint32_t, 4>;

// The places of each node of `dom`, for a sheet that counts siblings (see
// StyleSheet::tests_places()). Gives Error::out_of_memory when the host has
// no memory.
std::expected<Array<SiblingPlaces>, Error> count_siblings(const Dom& dom,
                                                          const HostAllocator& allocator) noexcept;

// Matches the selectors of a style sheet with the elements of a DOM and
// their states, as the cascade does. `places` are from count_siblings(), or
// empty when no sheet counts siblings.
class SelectorMatcher {
  public:
    // The result of a selector list for one element.
    struct KnownResult {
        // The selector list: the index of its first selector.
        std::uint32_t list;
        NodeIndex node;
        // The round of the result (see start_round()), or 0 for no result.
        std::uint32_t round;
        bool beside;
        bool result;
    };

    SelectorMatcher(const Dom& dom, const ElementStates& states,
                    std::span<const SiblingPlaces> places = {}) noexcept;

    // True when `selector` matches the element at `index`.
    [[nodiscard]] bool matches(const StyleSheet& sheet, const Selector& selector,
                               NodeIndex index) const noexcept {
        return matches(sheet, selector, Subject{.node = index, .beside = false});
    }

    // Gives the matcher a table for the results of selector lists that have
    // lists in them. All of its entries are zero, and its size is a power of
    // two. With no table, the time of a match can be exponential in the depth
    // of the lists.
    void remember(std::span<KnownResult> known) noexcept { known_ = known; }
    // Forgets the results. With a table, this must come before the first
    // match for another element or with another sheet. `round` is a new number
    // for each call, and not 0.
    void start_round(std::uint32_t round) noexcept { round_ = round; }

    // True when a selector of the selector list of `rule` matches the
    // element at `index`.
    [[nodiscard]] bool matches_rule(const StyleSheet& sheet, const Rule& rule,
                                    NodeIndex index) const noexcept;

  private:
    // An element that a compound selector tests.
    struct Subject {
        NodeIndex node;
        // The element that gets the style is not `node` and not in it, but
        // after it: `node` is a sibling of that element or of a parent of it.
        bool beside;
    };

    [[nodiscard]] const Node& node(NodeIndex index) const noexcept { return dom_->nodes()[index]; }
    [[nodiscard]] bool matches(const StyleSheet& sheet, const Selector& selector,
                               Subject subject) const noexcept;
    // The nearest element before `index` that matches `compound`, with the
    // same parent: for '+', only the element just before it. The node is
    // no_node when there is none.
    [[nodiscard]] Subject find_sibling(const StyleSheet& sheet, const Compound& compound,
                                       NodeIndex index, Combinator combinator) const noexcept;
    // The nearest ancestor of `index` that matches `compound`: for '>', only
    // the parent.
    [[nodiscard]] Subject find_ancestor(const StyleSheet& sheet, const Compound& compound,
                                        NodeIndex index, Combinator combinator) const noexcept;
    [[nodiscard]] bool matches_compound(const StyleSheet& sheet, const Compound& compound,
                                        Subject subject) const noexcept;
    [[nodiscard]] bool matches_simple(const StyleSheet& sheet, const SimpleSelector& simple,
                                      Subject subject) const noexcept;
    [[nodiscard]] bool matches_list(const StyleSheet& sheet, const SimpleSelector& simple,
                                    Subject subject) const noexcept;
    // True when a selector of the list of `simple` matches.
    [[nodiscard]] bool matches_any(const StyleSheet& sheet, const SimpleSelector& simple,
                                   Subject subject) const noexcept;
    [[nodiscard]] bool has_state(Subject subject, std::uint8_t state) const noexcept;
    [[nodiscard]] bool matches_pseudo_class(PseudoClass pseudo_class,
                                            Subject subject) const noexcept;
    [[nodiscard]] bool matches_place(const SimpleSelector& simple, NodeIndex index) const noexcept;
    [[nodiscard]] std::uint32_t place(NodeIndex index, SiblingCount count) const noexcept {
        return std::span(places_[index])[static_cast<std::size_t>(count)];
    }
    // True for a required input with no text or no check.
    [[nodiscard]] bool has_missing_value(Subject subject) const noexcept;
    // True for an element with no element and no text in it.
    [[nodiscard]] bool is_empty(const Node& element) const noexcept;
    [[nodiscard]] bool matches_attribute(const SimpleSelector& simple,
                                         const Node& element) const noexcept;

    const Dom* dom_;
    ElementStates states_;
    std::span<const SiblingPlaces> places_;
    std::span<KnownResult> known_;
    std::uint32_t round_ = 1;
    // The first html element with no parent, or no_node.
    NodeIndex html_ = no_node;
};

// Computes the style of each element from the style sheets (in cascade
// order) and the style attributes. The viewport gives vw and vh. Reports a
// warning for each declaration that does not give a value after var()
// substitution. `reported` keeps one flag for each declaration, so that
// more than one call with the same array reports each warning once: the
// first call makes the flags. Null: the call has its own flags.
// `overrides`, in node order, are the values of running transitions: each
// one replaces the value of its property after the declarations, so that
// em and inherited values use it. `known_mixes` are the color-mix() values
// of the styles before, or null. The new styles have them too, with the same
// numbers, so that the caller can compare the two styles, and `overrides`
// can have these numbers. `formulas` gets the formulas of the lengths of the
// styles and the column and row sizes of the grids, and must live as long as
// the styles. It can be null only when no value has a formula or such sizes.
// Gives Error::out_of_memory when the host has no
// memory.
std::expected<ComputedStyles, Error> compute_styles(
    const Dom& dom, const InlineStyles& inline_styles, std::span<const StyleSheetInput> sheets,
    const DiagnosticSink& inline_diagnostics, const Viewport& viewport,
    const HostAllocator& allocator, const ElementStates& states = ElementStates(),
    Array<std::uint8_t>* reported = nullptr, std::span<const StyleOverride> overrides = {},
    const ColorMixes* known_mixes = nullptr, LengthFormulas* formulas = nullptr) noexcept;

// Computes the styles of the nodes in the subtree of each node with a byte
// that is not 0 in `roots` again, in `computed`, with the same sheets and
// style attributes as before, the states `states` now, and the `formulas` of
// the old styles. The other nodes
// keep their styles. Appends each node that it computed again to `changed`,
// in node order. `computed` must be from compute_styles() with tested
// states, for the same nodes. Gives Error::out_of_memory when the host has
// no memory: then `computed` can have a part of the new styles, and the
// caller must compute all styles again. Gives Error::invalid_argument when
// the custom properties of the old styles take too much room: then
// `computed` is unchanged, and the caller computes all styles again. Gives the
// animations of the old styles: a caller that puts the old styles back needs
// them.
std::expected<KeyframeSet, Error>
recompute_styles(ComputedStyles& computed, const Dom& dom, const InlineStyles& inline_styles,
                 std::span<const StyleSheetInput> sheets, const Viewport& viewport,
                 const HostAllocator& allocator, const ElementStates& states,
                 std::span<const std::uint8_t> roots, Array<NodeIndex>& changed,
                 LengthFormulas* formulas = nullptr) noexcept;

} // namespace rakit::ui
