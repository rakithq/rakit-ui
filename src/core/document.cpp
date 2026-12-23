#include "core/document.hpp"

#include "core/animation.hpp"
#include "core/array.hpp"
#include "core/binding.hpp"
#include "core/box_transform.hpp"
#include "core/cascade.hpp"
#include "core/color_mixes.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/font_face.hpp"
#include "core/form_controls.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/length_formulas.hpp"
#include "core/math.hpp"
#include "core/paint_order.hpp"
#include "core/repeat_filter.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "core/transitions.hpp"
#include "core/utf8.hpp"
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

// Reports the first element that is nested deeper than the layout allows.
void report_deep_element(const Dom& dom, const DiagnosticSink& diagnostics,
                         std::span<LayoutScratch> depths) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        const Node& node = nodes[index];
        const std::uint32_t depth = node.parent == no_node ? 1 : depths[node.parent].depth + 1;
        depths[index].depth = depth;
        if (depth > max_layout_depth && node.kind == NodeKind::element) {
            MessageBuilder message;
            message.append("the element is nested more than ");
            write_decimal(message, max_layout_depth, 0, 0);
            message.append(" levels deep: it and its children have no box");
            diagnostics.report(Severity::warning, node.position, message.view());
            return;
        }
    }
}

// An array with a place for each glyph of `content`.
std::expected<Array<GlyphPlace>, Error> make_places(const InlineContent& content,
                                                    const HostAllocator& allocator) noexcept {
    Array<GlyphPlace> places(allocator, RKUI_MEMORY_TAG_TEXT);
    if (const std::expected<void, Error> reserved = places.reserve(content.glyphs().size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < content.glyphs().size(); ++index) {
        places.push_back_within_capacity(GlyphPlace{.x = 0.0F, .y = 0.0F});
    }
    return places;
}

// All states of the element with the focus, and the states that come from the
// value of a control. checked_styles() gives them to the elements together:
// a cascade for each combination of them takes too long.
constexpr auto all_focus_states = static_cast<std::uint8_t>(
    unsigned{element_state_focus} | element_state_focus_visible | element_state_focus_within);
constexpr auto value_states =
    static_cast<std::uint8_t>(unsigned{element_state_checked} | element_state_blank);

// The states that the pseudo-class tests, for used_states().
std::uint8_t states_of(PseudoClass pseudo_class) noexcept {
    switch (pseudo_class) {
    case PseudoClass::hover:
        return element_state_hover;
    case PseudoClass::active:
        return element_state_active;
    case PseudoClass::focus:
    case PseudoClass::focus_visible:
    case PseudoClass::focus_within:
        return all_focus_states;
    case PseudoClass::checked:
    case PseudoClass::placeholder_shown:
    case PseudoClass::valid:
    case PseudoClass::invalid:
        return value_states;
    default:
        return 0;
    }
}

// The state bits of the pseudo-classes that the sheets use. No element has
// these states at the load.
std::uint8_t used_states(std::span<const StyleSheetInput> sheets) noexcept {
    unsigned states = 0;
    for (const StyleSheetInput& input : sheets) {
        for (const SimpleSelector& simple : input.sheet->simple_selectors()) {
            if (simple.kind == SimpleSelectorKind::pseudo_class) {
                states |= states_of(simple.pseudo_class);
            }
        }
    }
    return static_cast<std::uint8_t>(states);
}

// The state bits of a node at the load: :checked for a checkbox with the
// checked attribute.
std::uint8_t initial_states(const Dom& dom, const Node& node) noexcept {
    if (control_type(dom, node) == ControlType::checkbox &&
        dom.find_attribute(node, "checked") != nullptr) {
        return element_state_checked;
    }
    return 0;
}

// Gives :checked to each checkbox with the checked attribute, and takes it
// from the others, but not from a checkbox that the player changed.
void set_checked_states(const Dom& dom, std::span<std::uint8_t> states,
                        std::span<const ControlState> controls) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (control_type(dom, nodes[index]) == ControlType::checkbox && !controls[index].dirty) {
            const unsigned bits = states[index] & ~unsigned{element_state_checked};
            states[index] = static_cast<std::uint8_t>(bits | initial_states(dom, nodes[index]));
        }
    }
}

// Gives element_state_blank to each text input that shows no text, and takes
// it from the others.
void set_blank_states(const Dom& dom, std::span<std::uint8_t> states) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        if (control_type(dom, nodes[index]) != ControlType::text) {
            continue;
        }
        const NodeIndex text = nodes[index].first_child;
        const bool blank = text == no_node || nodes[text].name_or_text.empty();
        const unsigned bits = states[index] & ~unsigned{element_state_blank};
        states[index] = static_cast<std::uint8_t>(blank ? bits | element_state_blank : bits);
    }
}

// Sets the bit `state` of `node` and its parents in `states`. no_node does
// nothing.
void set_state_bits(const Dom& dom, std::span<std::uint8_t> states, NodeIndex node,
                    std::uint8_t state) noexcept {
    for (NodeIndex index = node; index != no_node; index = dom.nodes()[index].parent) {
        states[index] = static_cast<std::uint8_t>(states[index] | state);
    }
}

// Gives the states of the focus to `node` and its parents. A text input
// always shows its focus, as in a browser; another element only when
// `visible`. no_node does nothing.
void set_focus_states(const Dom& dom, std::span<std::uint8_t> states, NodeIndex node,
                      bool visible) noexcept {
    if (node == no_node) {
        return;
    }
    set_state_bits(dom, states, node, element_state_focus_within);
    const bool shows = visible || takes_typed_text(dom, dom.nodes()[node]);
    const unsigned own = element_state_focus | (shows ? element_state_focus_visible : 0U);
    states[node] = static_cast<std::uint8_t>(states[node] | own);
}

// True when the text of an element becomes empty or not empty between two
// bound trees with the same structure and attributes, so that :empty can
// match other elements. The text of an input does not count: it is not a
// child in a browser, and `before` shows the typed text.
bool changes_empty_text(const BoundTree& before, const BoundTree& after) noexcept {
    const std::span<const Node> old_nodes = before.dom.nodes();
    const std::span<const Node> nodes = after.dom.nodes();
    for (std::size_t index = 0; index < nodes.size(); ++index) {
        const NodeIndex parent = nodes[index].parent;
        if (nodes[index].kind == NodeKind::text &&
            nodes[index].name_or_text.empty() != old_nodes[index].name_or_text.empty() &&
            (parent == no_node || nodes[parent].name_or_text != "input")) {
            return true;
        }
    }
    return false;
}

// An array of `count` items with the value `value`.
template <class T>
std::expected<Array<T>, Error> filled(std::size_t count, const T& value,
                                      const HostAllocator& allocator) noexcept {
    Array<T> items(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = items.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < count; ++index) {
        items.push_back_within_capacity(value);
    }
    return items;
}

// The node of the bound tree for each source node that is not in a data-for
// copy, or no_node.
std::expected<Array<NodeIndex>, Error> map_sources(const BoundTree& tree, std::size_t source_count,
                                                   const HostAllocator& allocator) noexcept {
    std::expected<Array<NodeIndex>, Error> map = filled(source_count, no_node, allocator);
    if (!map) {
        return map;
    }
    for (NodeIndex node = 0; node < tree.source.size(); ++node) {
        if (tree.copy[node] == 0) {
            (*map)[tree.source[node]] = node;
        }
    }
    return map;
}

// A key of a node of a data-for copy: its source node and the item of each
// data-for around it. A node of a new tree with the same key is the same
// copy, so that a press or a hover on a list item stays on it.
std::uint64_t copy_key(const BoundTree& tree, NodeIndex node) noexcept {
    constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
    constexpr std::uint64_t prime = 0x100000001B3U;
    std::uint64_t key = offset_basis;
    const auto mix = [&key](std::uint64_t value) noexcept { key = (key ^ value) * prime; };
    mix(tree.source[node]);
    for (std::uint32_t scope = tree.scope[node];
         tree.scopes[scope].kind != BindingScope::Kind::root; scope = tree.scopes[scope].parent) {
        const BindingScope& entry = tree.scopes[scope];
        if (entry.kind == BindingScope::Kind::item) {
            // The names are views of the source tree, which both trees share.
            mix(reinterpret_cast<std::uintptr_t>(entry.name.data()));
            mix(entry.item_index);
        }
    }
    return key;
}

// A copy node of a tree with its key, for a search by key.
struct KeyedNode {
    std::uint64_t key;
    NodeIndex node;
};

// Sets remap[old] for each copy node of `old_tree` that has a node with the
// same key in `new_tree`.
std::expected<void, Error> remap_copies(const BoundTree& old_tree, const BoundTree& new_tree,
                                        std::span<NodeIndex> remap,
                                        const HostAllocator& allocator) noexcept {
    Array<KeyedNode> keys(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    for (NodeIndex node = 0; node < new_tree.copy.size(); ++node) {
        if (new_tree.copy[node] != 0 &&
            !keys.push_back(KeyedNode{.key = copy_key(new_tree, node), .node = node})) {
            return std::unexpected(Error::out_of_memory);
        }
    }
    std::ranges::sort(keys.span(), {}, &KeyedNode::key);
    for (NodeIndex node = 0; node < old_tree.copy.size(); ++node) {
        if (old_tree.copy[node] == 0) {
            continue;
        }
        const std::uint64_t key = copy_key(old_tree, node);
        const auto found = std::ranges::lower_bound(keys.span(), key, {}, &KeyedNode::key);
        if (found != keys.span().end() && found->key == key &&
            new_tree.source[found->node] == old_tree.source[node]) {
            remap[node] = found->node;
        }
    }
    return {};
}

// True when two bound trees have the same nodes: the same source nodes,
// copies and links.
bool same_structure(const BoundTree& left, const BoundTree& right) noexcept {
    const std::span<const Node> left_nodes = left.dom.nodes();
    const std::span<const Node> right_nodes = right.dom.nodes();
    if (left_nodes.size() != right_nodes.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left_nodes.size(); ++index) {
        const Node& mine = left_nodes[index];
        const Node& theirs = right_nodes[index];
        if (left.source[index] != right.source[index] || left.copy[index] != right.copy[index] ||
            mine.parent != theirs.parent || mine.first_child != theirs.first_child ||
            mine.next_sibling != theirs.next_sibling) {
            return false;
        }
    }
    return true;
}

// True when each node of two bound trees with the same structure belongs to
// the same item of the same lists, and the lists have the same item counts.
// An item that data-if hides has no node, so the structure does not tell it.
bool same_items(const BoundTree& left, const BoundTree& right) noexcept {
    const auto same_scope = [](const BindingScope& mine, const BindingScope& theirs) noexcept {
        return mine.kind == theirs.kind && mine.parent == theirs.parent &&
               mine.name.data() == theirs.name.data() && mine.item_index == theirs.item_index;
    };
    return std::ranges::equal(left.scope.span(), right.scope.span()) &&
           std::ranges::equal(left.scopes.span(), right.scopes.span(), same_scope);
}

// True when two bound trees with the same structure have the same text and
// attributes.
bool same_content(const BoundTree& left, const BoundTree& right) noexcept {
    const std::span<const Node> left_nodes = left.dom.nodes();
    const std::span<const Node> right_nodes = right.dom.nodes();
    for (std::size_t index = 0; index < left_nodes.size(); ++index) {
        const Node& mine = left_nodes[index];
        const Node& theirs = right_nodes[index];
        if (mine.name_or_text != theirs.name_or_text) {
            return false;
        }
        const std::span<const Attribute> my_attributes = left.dom.attributes(mine);
        const std::span<const Attribute> their_attributes = right.dom.attributes(theirs);
        if (my_attributes.size() != their_attributes.size()) {
            return false;
        }
        for (std::size_t number = 0; number < my_attributes.size(); ++number) {
            if (my_attributes[number].name != their_attributes[number].name ||
                my_attributes[number].value != their_attributes[number].value) {
                return false;
            }
        }
    }
    return true;
}

// True when two bound trees with the same structure have the same
// attributes: they can differ only in the text of text nodes.
bool same_attributes(const BoundTree& left, const BoundTree& right) noexcept {
    const std::span<const Node> left_nodes = left.dom.nodes();
    const std::span<const Node> right_nodes = right.dom.nodes();
    for (std::size_t index = 0; index < left_nodes.size(); ++index) {
        const Node& mine = left_nodes[index];
        const Node& theirs = right_nodes[index];
        if (mine.kind == NodeKind::element && mine.name_or_text != theirs.name_or_text) {
            return false;
        }
        const std::span<const Attribute> my_attributes = left.dom.attributes(mine);
        const std::span<const Attribute> their_attributes = right.dom.attributes(theirs);
        if (my_attributes.size() != their_attributes.size()) {
            return false;
        }
        for (std::size_t number = 0; number < my_attributes.size(); ++number) {
            if (my_attributes[number].name != their_attributes[number].name ||
                my_attributes[number].value != their_attributes[number].value) {
                return false;
            }
        }
    }
    return true;
}

// Computes the styles of `dom` with `sheets` and the states `states`, and
// reports the warnings of the cascade to the sink of each sheet, and the
// warnings of the style attributes to `inline_diagnostics`. The
// warning flags are shared by more cascades: the later ones give states to
// each element, so that the rules with :hover, :active and :focus give
// their warnings too.
std::expected<ComputedStyles, Error>
checked_styles(const Dom& dom, const InlineStyles& inline_styles,
               std::span<const StyleSheetInput> sheets, const DiagnosticSink& inline_diagnostics,
               const Viewport& viewport, const HostAllocator& allocator,
               std::span<const std::uint8_t> states, LengthFormulas* formulas) noexcept {
    Array<std::uint8_t> reported(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    std::expected<ComputedStyles, Error> computed = compute_styles(
        dom, inline_styles, sheets, inline_diagnostics, viewport, allocator,
        ElementStates{.bits = states, .all = 0, .tested = {}}, &reported, {}, nullptr, formulas);
    if (!computed) {
        return std::unexpected(computed.error());
    }
    // A rule for one state can override a rule for another state, so each
    // combination of the states that the sheets use gets a cascade.
    const unsigned used = used_states(sheets);
    for (unsigned combination = used; combination != 0; combination = (combination - 1) & used) {
        const auto has_part_of = [combination](unsigned group) noexcept {
            return (combination & group) != 0 && (combination & group) != group;
        };
        if (has_part_of(all_focus_states) || has_part_of(value_states)) {
            continue;
        }
        if (const std::expected<ComputedStyles, Error> checked =
                compute_styles(dom, inline_styles, sheets, inline_diagnostics, viewport, allocator,
                               ElementStates{
                                   .bits = {},
                                   .all = static_cast<std::uint8_t>(combination),
                                   .tested = {},
                               },
                               &reported, {}, nullptr, formulas);
            !checked) {
            return std::unexpected(checked.error());
        }
    }
    return computed;
}

// Copies of `sheets` with sinks that drop all diagnostics.
std::expected<Array<StyleSheetInput>, Error> quiet(std::span<const StyleSheetInput> sheets,
                                                   const HostAllocator& allocator) noexcept {
    Array<StyleSheetInput> quiet_sheets(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = quiet_sheets.reserve(sheets.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const StyleSheetInput& input : sheets) {
        quiet_sheets.push_back_within_capacity(StyleSheetInput{
            .sheet = input.sheet,
            .diagnostics = DiagnosticSink::none(),
            .user_agent = input.user_agent,
        });
    }
    return quiet_sheets;
}

} // namespace

std::expected<Document*, Error>
Document::create(Dom source, StyleSheetList sheet_list, std::span<const StyleSheetInput> sheets,
                 std::span<const FontFace> faces, const Viewport& viewport,
                 const HostAllocator& allocator, const DiagnosticSink& diagnostics,
                 const BindingHost& host) noexcept {
    std::expected<BindingPlan, Error> plan = BindingPlan::create(source, allocator, diagnostics);
    if (!plan) {
        return std::unexpected(plan.error());
    }
    std::expected<BoundTree, Error> tree = plan->expand(source, host, nullptr);
    if (!tree) {
        return std::unexpected(tree.error());
    }
    const Dom& dom = tree->dom;
    // The copies of a template and of a data-for item have the places of
    // their source, so each style warning comes once, not once for each copy.
    RepeatFilter style_filter(diagnostics, allocator);
    std::expected<InlineStyles, Error> inline_styles =
        InlineStyles::create(dom, allocator, style_filter.sink());
    if (!inline_styles) {
        return std::unexpected(inline_styles.error());
    }
    const std::size_t count = dom.nodes().size();
    Array<std::uint8_t> states(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = states.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const Node& node : dom.nodes()) {
        states.push_back_within_capacity(initial_states(dom, node));
    }
    set_blank_states(dom, states.span());
    std::expected<OwnedLengthFormulas, Error> formulas = OwnedLengthFormulas::create(allocator);
    if (!formulas) {
        return std::unexpected(formulas.error());
    }
    std::expected<ComputedStyles, Error> computed =
        checked_styles(dom, *inline_styles, sheets, diagnostics, viewport, allocator, states.span(),
                       formulas->get());
    if (!computed) {
        return std::unexpected(computed.error());
    }
    std::expected<Array<StyleSheetInput>, Error> quiet_sheets = quiet(sheets, allocator);
    if (!quiet_sheets) {
        return std::unexpected(quiet_sheets.error());
    }
    Array<LayoutBox> boxes(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = boxes.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    Array<LayoutScratch> scratch(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = scratch.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    std::expected<Array<ControlState>, Error> controls = filled(count, ControlState(), allocator);
    if (!controls) {
        return std::unexpected(controls.error());
    }
    for (std::size_t index = 0; index < count; ++index) {
        boxes.push_back_within_capacity(LayoutBox{});
        scratch.push_back_within_capacity(LayoutScratch{});
    }
    report_deep_element(dom, diagnostics, scratch.span());
    std::expected<InlineContent, Error> content =
        InlineContent::build(dom, computed->styles(), faces, allocator, diagnostics);
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator);
    if (!places) {
        return std::unexpected(places.error());
    }
    std::expected<Array<NodeIndex>, Error> bound_of_source =
        map_sources(*tree, source.nodes().size(), allocator);
    if (!bound_of_source) {
        return std::unexpected(bound_of_source.error());
    }
    const std::expected<Document*, Error> document = allocator.create<Document>(
        RKUI_MEMORY_TAG_DOCUMENT, std::move(source), std::move(*plan), std::move(*tree),
        std::move(sheet_list), std::move(*quiet_sheets), std::move(*inline_styles),
        std::move(*computed), std::move(*content), std::move(*places), std::move(boxes),
        std::move(scratch), std::move(states), std::move(*controls), std::move(*bound_of_source),
        std::move(*formulas), allocator);
    if (document) {
        Document& self = **document;
        if (const std::expected<void, Error> started =
                self.change_motion({}, self.computed_, self.tree_.dom, {}, {}, {});
            !started) {
            allocator.destroy(*document, RKUI_MEMORY_TAG_DOCUMENT);
            return std::unexpected(started.error());
        }
        self.styled_viewport_ = viewport;
        self.animations_.start_at_next_advance();
        self.needs_shown_ = !self.animations_.empty();
    }
    return document;
}

std::expected<Document::Presentation, Error>
Document::present(const Dom& dom, const InlineStyles& inline_styles,
                  std::span<const std::uint8_t> states, const Viewport& viewport,
                  std::span<const StyleOverride> overrides) const noexcept {
    // The new styles keep the numbers of the color-mix() values, which the
    // transitions compare and use. After many changes most of the mixes can
    // be old: then the table starts again. The only effect is that two
    // different mixes can get the same number (1 time in 65535), and then a
    // change between them has no transition.
    constexpr std::size_t max_kept_mixes = 1024;
    const ColorMixes& mixes = computed_.color_mixes();
    const bool keep_mixes = !overrides.empty() || mixes.size() <= max_kept_mixes;
    std::expected<ComputedStyles, Error> computed =
        compute_styles(dom, inline_styles, sheets_.span(), DiagnosticSink::none(), viewport,
                       allocator_, ElementStates{.bits = states, .all = 0, .tested = {}}, nullptr,
                       overrides, keep_mixes ? &mixes : nullptr, formulas_.get());
    if (!computed) {
        return std::unexpected(computed.error());
    }
    // The text depends on the styles, so it gets its fonts and its shape
    // again.
    std::expected<InlineContent, Error> content =
        InlineContent::build(dom, computed->styles(), font_faces_.span(), allocator_,
                             DiagnosticSink::none(), &shape_cache_);
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    return Presentation{
        .computed = std::move(*computed),
        .content = std::move(*content),
        .places = std::move(*places),
    };
}

void Document::take(Presentation presentation, const Viewport& viewport) noexcept {
    computed_ = std::move(presentation.computed);
    inline_content_ = std::move(presentation.content);
    places_ = std::move(presentation.places);
    // New glyph places: a layout of only some lines would keep the others
    // empty.
    relayout_.clear();
    content_from_shown_ = false;
    needs_layout_ = true;
    needs_restyle_ = false;
    styled_viewport_ = viewport;
    note_styled_states();
    // The document has its new styles now. A failure only leaves the
    // values of the transitions out until the next advance(), which tries
    // again and gives the error.
    if (!refresh_shown(viewport)) {
        return;
    }
}

std::expected<void, Error>
Document::change_motion_from_shown(const ComputedStyles& after, const Dom& dom,
                                   std::span<const NodeIndex> remap,
                                   std::span<const LayoutBox> boxes) noexcept {
    Array<Style> copy(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    const std::expected<std::span<const Style>, Error> before = styles_before_change(copy);
    if (!before) {
        return std::unexpected(before.error());
    }
    return change_motion(*before, after, dom, remap, boxes, {});
}

std::expected<std::span<const Style>, Error>
Document::styles_before_change(Array<Style>& copy) const noexcept {
    if (animations_.values().empty()) {
        return styles();
    }
    if (transitions_.any_property(needs_cascade)) {
        // The values that depend on these transitions need a cascade too, with
        // the states and the viewport of the last one.
        const std::expected<Array<StyleOverride>, Error> overrides =
            transitions_.overrides({}, allocator_);
        if (!overrides) {
            return std::unexpected(overrides.error());
        }
        const std::span<const std::uint8_t> states =
            styled_states_.empty() ? states_.span() : styled_states_.span();
        std::expected<ComputedStyles, Error> computed = compute_styles(
            tree_.dom, inline_styles_, sheets_.span(), DiagnosticSink::none(), styled_viewport_,
            allocator_, ElementStates{.bits = states, .all = 0, .tested = {}}, nullptr,
            overrides->span(), &computed_.color_mixes(), formulas_.get());
        if (!computed) {
            return std::unexpected(computed.error());
        }
        copy = computed->release_styles();
        point_lists(copy.span(), computed_.styles());
        return copy.span();
    }
    if (const std::expected<void, Error> copied = copy.append(computed_.styles()); !copied) {
        return std::unexpected(copied.error());
    }
    ColorMixResolver mixes(computed_.color_mixes());
    transitions_.apply(copy.span(), tree_.dom.nodes(), mixes, styled_viewport_.pixel_ratio);
    return copy.span();
}

std::expected<void, Error> Document::change_motion(std::span<const Style> before,
                                                   const ComputedStyles& after, const Dom& dom,
                                                   std::span<const NodeIndex> remap,
                                                   std::span<const LayoutBox> boxes,
                                                   std::span<const NodeIndex> nodes) noexcept {
    std::expected<Array<Animations::Animation>, Error> animations =
        animations_.after_change(after.keyframes(), after.styles(), dom, remap);
    if (!animations) {
        return std::unexpected(animations.error());
    }
    Array<NodeProperty> animated(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    for (const StyleOverride& value : animations_.values()) {
        const NodeIndex node = remap.empty() ? value.node : remap[value.node];
        if (const std::expected<void, Error> added =
                animated.push_back(NodeProperty{.node = node, .property = value.property});
            !added) {
            return added;
        }
    }
    if (const std::expected<void, Error> added =
            Animations::add_properties(animations->span(), after.keyframes(), animated);
        !added) {
        return added;
    }
    std::ranges::sort(animated.span());
    const std::expected<bool, Error> changed = transitions_.change_styles(Transitions::StyleChange{
        .before = before,
        .after = after.styles(),
        .remap = remap,
        .dom = &dom,
        .boxes = boxes,
        .nodes = nodes,
        .animated = animated.span(),
        .formulas = formulas_.get(),
    });
    if (!changed) {
        return std::unexpected(changed.error());
    }
    animations_.take(std::move(*animations));
    return {};
}

bool Document::any_motion(bool (*test)(Property) noexcept) const noexcept {
    return transitions_.any_property(test) ||
           std::ranges::any_of(animations_.values(), [test](const StyleOverride& value) noexcept {
               return test(value.property);
           });
}

std::expected<Document::Presentation, Error>
Document::present_motion(const Viewport& viewport) noexcept {
    // The keyframes can have values that depend on a value of an animation,
    // for example em on an animated font size, also of a parent. The next
    // round computes them again. More rounds are only for such values in
    // elements inside each other.
    constexpr int max_rounds = 4;
    for (int round = 1;; ++round) {
        std::expected<Array<StyleOverride>, Error> overrides =
            transitions_.overrides(animations_.values(), allocator_);
        if (!overrides) {
            return std::unexpected(overrides.error());
        }
        std::expected<Presentation, Error> presentation =
            present(tree_.dom, inline_styles_, states_.span(), viewport, overrides->span());
        if (!presentation || animations_.values().empty() || round == max_rounds) {
            return presentation;
        }
        Array<StyleOverride> old(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
        if (const std::expected<void, Error> copied = old.append(animations_.values()); !copied) {
            return std::unexpected(copied.error());
        }
        if (const std::expected<void, Error> sampled = animations_.sample(
                presentation->computed.keyframes(), boxes_.span(), *formulas_.get());
            !sampled) {
            return std::unexpected(sampled.error());
        }
        const bool same = std::ranges::equal(
            old.span(), animations_.values(),
            [](const StyleOverride& first, const StyleOverride& second) noexcept {
                return first.node == second.node && first.property == second.property &&
                       same_animated(first.property, first.value, second.value);
            });
        if (same) {
            return presentation;
        }
    }
}

std::expected<void, Error> Document::rebuild_content(std::span<const Style> styles) noexcept {
    std::expected<InlineContent, Error> content = InlineContent::build(
        tree_.dom, styles, font_faces_.span(), allocator_, DiagnosticSink::none(), &shape_cache_);
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    inline_content_ = std::move(*content);
    places_ = std::move(*places);
    relayout_.clear();
    needs_layout_ = true;
    return {};
}

std::expected<void, Error> Document::refresh_shown(const Viewport& viewport) noexcept {
    needs_shown_ = true;
    if (const std::expected<void, Error> sampled =
            animations_.sample(computed_.keyframes(), boxes_.span(), *formulas_.get());
        !sampled) {
        shown_.clear();
        return sampled;
    }
    const bool layout_animated = any_motion(changes_layout);
    if (layout_animated || layout_animated_) {
        needs_layout_ = true;
    }
    layout_animated_ = layout_animated;
    if (any_motion(needs_cascade)) {
        // Other values depend on these properties, for example em on
        // font-size: the cascade computes the styles with the values of the
        // transitions and animations.
        std::expected<Presentation, Error> presentation = present_motion(viewport);
        if (!presentation) {
            shown_.clear();
            return std::unexpected(presentation.error());
        }
        shown_ = presentation->computed.release_styles();
        // The list values of the shown styles can point into the tokens of
        // the other cascade, which goes away here.
        point_lists(shown_.span(), computed_.styles());
        inline_content_ = std::move(presentation->content);
        places_ = std::move(presentation->places);
        relayout_.clear();
        content_from_shown_ = true;
        needs_shown_ = false;
        return {};
    }
    if (content_from_shown_) {
        if (const std::expected<void, Error> rebuilt = rebuild_content(computed_.styles());
            !rebuilt) {
            shown_.clear();
            return rebuilt;
        }
        content_from_shown_ = false;
    }
    shown_.clear();
    if (!transitions_.empty() || !animations_.values().empty()) {
        if (const std::expected<void, Error> copied = shown_.append(computed_.styles()); !copied) {
            return copied;
        }
        ColorMixResolver mixes(computed_.color_mixes());
        transitions_.apply(shown_.span(), tree_.dom.nodes(), mixes, viewport.pixel_ratio,
                           animations_.values());
    }
    needs_shown_ = false;
    return {};
}

std::expected<bool, Error> Document::advance(double seconds, const Viewport& viewport) noexcept {
    sweep_formulas();
    const std::expected<bool, Error> moved = transitions_.advance(seconds);
    if (!moved) {
        return std::unexpected(moved.error());
    }
    const std::expected<bool, Error> animated = animations_.advance(seconds, computed_.keyframes());
    if (!animated) {
        needs_shown_ = needs_shown_ || *moved;
        return std::unexpected(animated.error());
    }
    if (!*moved && !*animated && !needs_shown_) {
        return false;
    }
    paint_full_ = true;
    if (const std::expected<void, Error> refreshed = refresh_shown(viewport); !refreshed) {
        return std::unexpected(refreshed.error());
    }
    return true;
}

std::expected<void, Error> Document::replace_style_sheets(StyleSheetList& list,
                                                          std::span<const StyleSheetInput> sheets,
                                                          Array<FontFace>& faces,
                                                          const Viewport& viewport) noexcept {
    // The style attributes gave their warnings at the load.
    std::expected<ComputedStyles, Error> computed =
        checked_styles(tree_.dom, inline_styles_, sheets, DiagnosticSink::none(), viewport,
                       allocator_, states_.span(), formulas_.get());
    if (!computed) {
        return std::unexpected(computed.error());
    }
    std::expected<Array<StyleSheetInput>, Error> quiet_sheets = quiet(sheets, allocator_);
    if (!quiet_sheets) {
        return std::unexpected(quiet_sheets.error());
    }
    std::expected<InlineContent, Error> content =
        InlineContent::build(tree_.dom, computed->styles(), faces.span(), allocator_,
                             DiagnosticSink::none(), &shape_cache_);
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    if (const std::expected<void, Error> changed =
            change_motion_from_shown(*computed, tree_.dom, {}, boxes_.span());
        !changed) {
        return changed;
    }
    // The shown styles of the transitions come from the new sheets and
    // fonts. The old sheets stay in `list` until the caller releases them.
    sheet_list_.swap(list);
    sheets_ = std::move(*quiet_sheets);
    std::swap(font_faces_, faces);
    take(
        Presentation{
            .computed = std::move(*computed),
            .content = std::move(*content),
            .places = std::move(*places),
        },
        viewport);
    return {};
}

void Document::sweep_formulas() noexcept {
    LengthFormulas& formulas = *formulas_.get();
    if (!formulas.wants_sweep()) {
        return;
    }
    formulas.start_sweep();
    for (const Style& style : computed_.styles()) {
        keep_formulas(style, formulas);
    }
    for (const Style& style : shown_.span()) {
        keep_formulas(style, formulas);
    }
    transitions_.keep_formulas(formulas);
    computed_.keyframes().keep_formulas(formulas);
    formulas.finish_sweep();
}

std::expected<void, Error> Document::restyle(const Viewport& viewport, bool all) noexcept {
    paint_full_ = true;
    sweep_formulas();
    if (!all) {
        const std::expected<bool, Error> changed = restyle_changed(viewport);
        if (!changed) {
            return std::unexpected(changed.error());
        }
        if (*changed) {
            return {};
        }
    }
    std::expected<Presentation, Error> presentation =
        present(tree_.dom, inline_styles_, states_.span(), viewport);
    if (!presentation) {
        return std::unexpected(presentation.error());
    }
    if (const std::expected<void, Error> changed =
            change_motion_from_shown(presentation->computed, tree_.dom, {}, boxes_.span());
        !changed) {
        return changed;
    }
    take(std::move(*presentation), viewport);
    return {};
}

void Document::note_styled_states() noexcept {
    styled_states_.clear();
    // Without memory, the next restyle computes all styles.
    if (!styled_states_.append(states_.span())) {
        styled_states_.clear();
    }
}

std::expected<bool, Error> Document::restyle_changed(const Viewport& viewport) noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    const std::span<const std::uint8_t> tested = computed_.tested_states();
    if (tested.size() != nodes.size() || styled_states_.size() != nodes.size()) {
        return false;
    }
    Array<std::uint8_t> roots(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    Array<std::uint8_t> again(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (!roots.reserve(nodes.size()) || !again.reserve(nodes.size())) {
        return false;
    }
    const std::size_t count = mark_restyle(roots, again);
    if (count == 0) {
        // No style changes. A restyle without them is for new text, for
        // example the text of an input.
        if (const std::expected<void, Error> rebuilt = rebuild_content(computed_.styles());
            !rebuilt) {
            return std::unexpected(rebuilt.error());
        }
        finish_restyle(viewport);
        return true;
    }
    Array<Style> copy(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    const std::expected<std::span<const Style>, Error> before = styles_before_change(copy);
    if (!before) {
        return false;
    }
    std::expected<StyleBackup, Error> backup = back_up_styles(*before, again.span(), count);
    if (!backup) {
        return false;
    }
    Array<NodeIndex> changed(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (!changed.reserve(count)) {
        return false;
    }
    std::expected<KeyframeSet, Error> old_keyframes =
        recompute_styles(computed_, tree_.dom, inline_styles_, sheets_.span(), viewport, allocator_,
                         ElementStates{.bits = states_.span(), .all = 0, .tested = {}},
                         roots.span(), changed, formulas_.get());
    if (!old_keyframes) {
        // The full cascade makes all styles again.
        put_back(*backup, nullptr);
        return false;
    }
    // The tokens can have a new place, and a failure below keeps the shown
    // styles.
    point_lists(shown_.span(), computed_.styles());
    if (const std::expected<void, Error> motion = change_motion(
            backup->shown.span(), computed_, tree_.dom, {}, boxes_.span(), backup->nodes.span());
        !motion) {
        put_back(*backup, &*old_keyframes);
        return std::unexpected(motion.error());
    }
    const std::span<const Style> after = computed_.styles();
    const auto same = [&](std::size_t number) noexcept {
        return same_layout(backup->computed[number], after[backup->nodes[number]]);
    };
    for (std::size_t number = 0; number < backup->nodes.size(); ++number) {
        if (!same(number)) {
            if (const std::expected<void, Error> rebuilt = rebuild_content(after); !rebuilt) {
                return std::unexpected(rebuilt.error());
            }
            break;
        }
    }
    finish_restyle(viewport);
    return true;
}

std::size_t Document::mark_restyle(Array<std::uint8_t>& roots,
                                   Array<std::uint8_t>& again) const noexcept {
    constexpr std::uint8_t root_with_later_siblings = 2;
    const std::span<const Node> nodes = tree_.dom.nodes();
    const std::span<const std::uint8_t> tested = computed_.tested_states();
    std::size_t count = 0;
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        const auto moved = static_cast<unsigned>(states_[index] ^ styled_states_[index]);
        const bool own = (moved & tested[index]) != 0;
        // A selector can test the state for the elements after the node:
        // then they are roots too, each one from the one before it.
        const NodeIndex before = nodes[index].previous_sibling;
        const bool spreads = (before != no_node && roots[before] == root_with_later_siblings) ||
                             (own && (tested[index] & tested_for_later_siblings) != 0);
        const bool root = own || spreads;
        const NodeIndex parent = nodes[index].parent;
        const bool computed = root || (parent != no_node && again[parent] != 0);
        const std::uint8_t own_root = own ? 1 : 0;
        roots.push_back_within_capacity(spreads ? root_with_later_siblings : own_root);
        again.push_back_within_capacity(computed ? 1 : 0);
        count += computed ? 1 : 0;
    }
    return count;
}

std::expected<Document::StyleBackup, Error>
Document::back_up_styles(std::span<const Style> shown, std::span<const std::uint8_t> again,
                         std::size_t count) const noexcept {
    StyleBackup backup{
        .shown = Array<Style>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .computed = Array<Style>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
        .nodes = Array<NodeIndex>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
    };
    if (!backup.shown.reserve(count) || !backup.computed.reserve(count) ||
        !backup.nodes.reserve(count)) {
        return std::unexpected(Error::out_of_memory);
    }
    for (NodeIndex index = 0; index < again.size(); ++index) {
        if (again[index] != 0) {
            backup.shown.push_back_within_capacity(shown[index]);
            backup.computed.push_back_within_capacity(computed_.styles()[index]);
            backup.nodes.push_back_within_capacity(index);
        }
    }
    return backup;
}

void Document::put_back(const StyleBackup& backup, KeyframeSet* keyframes) noexcept {
    ComputedStyles::Parts parts = computed_.release_parts();
    for (std::size_t number = 0; number < backup.nodes.size(); ++number) {
        parts.styles[backup.nodes[number]] = backup.computed[number];
    }
    if (keyframes != nullptr) {
        parts.keyframes = std::move(*keyframes);
    }
    // The tokens can have a new place since the backup.
    parts.point_lists();
    computed_ = ComputedStyles(std::move(parts));
    point_lists(shown_.span(), computed_.styles());
}

void Document::finish_restyle(const Viewport& viewport) noexcept {
    note_styled_states();
    needs_restyle_ = false;
    show_after_change(viewport);
}

void Document::point_lists(std::span<Style> styles, std::span<const Style> computed) noexcept {
    for (std::size_t index = 0; index < styles.size(); ++index) {
        styles[index].transitions = computed[index].transitions;
        styles[index].animations = computed[index].animations;
    }
}

void Document::show_after_change(const Viewport& viewport) noexcept {
    // A failure leaves out only the values of the transitions until the
    // next advance(), which tries again and gives the error.
    if (!refresh_shown(viewport)) {
        needs_shown_ = true;
    }
}

std::expected<Document::NodeChange, Error>
Document::change_nodes(const BoundTree& tree, std::span<const NodeIndex> bound_of_source,
                       bool same_nodes) const noexcept {
    if (same_nodes) {
        // The arrays of the document stay: an empty change.
        return NodeChange{
            .remap = Array<NodeIndex>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
            .states = Array<std::uint8_t>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
            .controls = Array<ControlState>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
            .boxes = Array<LayoutBox>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
            .scratch = Array<LayoutScratch>(allocator_, RKUI_MEMORY_TAG_DOCUMENT),
            .hover = hover_node_,
            .active = active_node_,
            .focus = focus_node_,
            .key_active = key_active_node_,
        };
    }
    const std::size_t count = tree.dom.nodes().size();
    std::expected<Array<NodeIndex>, Error> remap =
        filled(tree_.dom.nodes().size(), no_node, allocator_);
    std::expected<Array<std::uint8_t>, Error> states = filled(count, std::uint8_t{0}, allocator_);
    std::expected<Array<ControlState>, Error> controls = filled(count, ControlState(), allocator_);
    std::expected<Array<LayoutBox>, Error> boxes = filled(count, LayoutBox(), allocator_);
    std::expected<Array<LayoutScratch>, Error> scratch = filled(count, LayoutScratch(), allocator_);
    if (!remap || !states || !controls || !boxes || !scratch) {
        return std::unexpected(Error::out_of_memory);
    }
    for (NodeIndex node = 0; node < remap->size(); ++node) {
        if (tree_.copy[node] == 0) {
            (*remap)[node] = bound_of_source[tree_.source[node]];
        }
    }
    if (!remap_copies(tree_, tree, remap->span(), allocator_)) {
        return std::unexpected(Error::out_of_memory);
    }
    // A read before the next layout gets the last box of each node that
    // stays.
    for (NodeIndex node = 0; node < remap->size(); ++node) {
        if (const NodeIndex now = (*remap)[node]; now != no_node) {
            (*boxes)[now] = boxes_[node];
            // A control keeps its state and the check that the player gave.
            (*controls)[now] = controls_[node];
            (*states)[now] = static_cast<std::uint8_t>(states_[node] & element_state_checked);
        }
    }
    const auto moved = [&remap](NodeIndex node) noexcept {
        return node == no_node ? no_node : (*remap)[node];
    };
    // The states move before the arrays, which the struct takes.
    const NodeIndex hover = moved(hover_node_);
    const NodeIndex active = moved(active_node_);
    const NodeIndex focus = moved(focus_node_);
    const NodeIndex key_active = moved(key_active_node_);
    NodeChange change{
        .remap = std::move(*remap),
        .states = std::move(*states),
        .controls = std::move(*controls),
        .boxes = std::move(*boxes),
        .scratch = std::move(*scratch),
        .hover = hover,
        .active = active,
        .focus = focus,
        .key_active = key_active,
    };
    set_state_bits(tree.dom, change.states.span(), change.hover, element_state_hover);
    set_state_bits(tree.dom, change.states.span(), change.active, element_state_active);
    set_focus_states(tree.dom, change.states.span(), change.focus, focus_visible_);
    // The :active of the accept key is on the element only.
    if (change.key_active != no_node) {
        change.states[change.key_active] |= element_state_active;
    }
    return change;
}

std::expected<Document::BindChange, Error>
Document::bind(const BindingHost& host, std::uint64_t version, const Viewport& viewport,
               const DiagnosticSink& diagnostics) noexcept {
    std::expected<BoundTree, Error> tree = plan_.expand(source_, host, &diagnostics, &edits_);
    if (!tree) {
        return std::unexpected(tree.error());
    }
    const bool structure = same_structure(tree_, *tree);
    // With other items, the document needs the new tree also when it looks the
    // same: a click reads its arguments from the item.
    if (structure && same_items(tree_, *tree) && same_content(tree_, *tree)) {
        bound_version_ = version;
        bound_once_ = true;
        edits_changed_ = false;
        language_changed_ = false;
        return BindChange::none;
    }
    const bool tests_empty =
        std::ranges::any_of(sheets_.span(), [](const StyleSheetInput& input) noexcept {
            return input.sheet->tests_empty();
        });
    if (structure && same_attributes(tree_, *tree) &&
        !(tests_empty && changes_empty_text(tree_, *tree))) {
        if (const std::expected<void, Error> bound = bind_text(std::move(*tree), viewport);
            !bound) {
            return std::unexpected(bound.error());
        }
        bound_version_ = version;
        bound_once_ = true;
        edits_changed_ = false;
        language_changed_ = false;
        return BindChange::text;
    }
    paint_full_ = true;
    sweep_formulas();
    std::expected<InlineStyles, Error> inline_styles =
        InlineStyles::create(tree->dom, allocator_, DiagnosticSink::none());
    if (!inline_styles) {
        return std::unexpected(inline_styles.error());
    }
    std::expected<Array<NodeIndex>, Error> bound_of_source =
        map_sources(*tree, source_.nodes().size(), allocator_);
    if (!bound_of_source) {
        return std::unexpected(bound_of_source.error());
    }
    // A change of the nodes needs new arrays for them, with the pointer
    // states on the new nodes. The context finds the hover again after the
    // layout.
    std::expected<NodeChange, Error> nodes =
        change_nodes(*tree, bound_of_source->span(), structure);
    if (!nodes) {
        return std::unexpected(nodes.error());
    }
    const std::span<std::uint8_t> states = structure ? states_.span() : nodes->states.span();
    set_checked_states(tree->dom, states, structure ? controls_.span() : nodes->controls.span());
    const std::span<const NodeIndex> remap = nodes->remap.span();
    const auto moved = [structure, remap](NodeIndex node) noexcept {
        return structure ? node : remap[node];
    };
    show_input_texts(tree->dom, moved);
    set_blank_states(tree->dom, states);
    // The styles of the new tree come with it, so that a read of the
    // document never sees the new nodes with the old styles.
    std::expected<Presentation, Error> presentation =
        present(tree->dom, *inline_styles, states, viewport);
    if (!presentation) {
        return std::unexpected(presentation.error());
    }
    if (const std::expected<void, Error> changed = change_motion_from_shown(
            presentation->computed, tree->dom, structure ? std::span<const NodeIndex>() : remap,
            structure ? boxes_.span() : nodes->boxes.span());
        !changed) {
        return std::unexpected(changed.error());
    }
    if (!structure) {
        texts_.remap(moved);
        remap_ = std::move(nodes->remap);
        states_ = std::move(nodes->states);
        controls_ = std::move(nodes->controls);
        boxes_ = std::move(nodes->boxes);
        scratch_ = std::move(nodes->scratch);
        hover_node_ = nodes->hover;
        active_node_ = nodes->active;
        focus_node_ = nodes->focus;
        key_active_node_ = nodes->key_active;
        ++structure_generation_;
    }
    tree_ = std::move(*tree);
    inline_styles_ = std::move(*inline_styles);
    // The new styles point into the new tree.
    styled_tree_ = empty_tree(allocator_);
    bound_of_source_ = std::move(*bound_of_source);
    take(std::move(*presentation), viewport);
    follow_host_texts();
    bound_version_ = version;
    bound_once_ = true;
    edits_changed_ = false;
    language_changed_ = false;
    return structure ? BindChange::content : BindChange::nodes;
}

std::expected<void, Error> Document::bind_text(BoundTree tree, const Viewport& viewport) noexcept {
    show_input_texts(tree.dom, [](NodeIndex same) noexcept { return same; });
    // No attribute changed, so no selector and no style attribute gives
    // other values: only the runs with changed text need their fonts and
    // their shape again.
    const std::span<const Node> old_nodes = tree_.dom.nodes();
    const std::span<const Node> new_nodes = tree.dom.nodes();
    Array<std::uint8_t> changed(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = changed.reserve(new_nodes.size()); !reserved) {
        return reserved;
    }
    for (NodeIndex index = 0; index < new_nodes.size(); ++index) {
        changed.push_back_within_capacity(new_nodes[index].kind == NodeKind::text &&
                                                  old_nodes[index].name_or_text !=
                                                      new_nodes[index].name_or_text
                                              ? 1
                                              : 0);
    }
    // Shown styles from a cascade with transition values give the content
    // other text styles: then the build makes all runs again.
    const InlineContent* previous = content_from_shown_ ? nullptr : &inline_content_;
    std::expected<InlineContent, Error> content =
        InlineContent::build(tree.dom, computed_.styles(), font_faces_.span(), allocator_,
                             DiagnosticSink::none(), &shape_cache_, previous, changed.span());
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    // When the boxes are up to date, the next layout can lay out only the
    // lines of the containers with changed text.
    relayout_.clear();
    if (previous != nullptr && !needs_layout_ && !layout_animated_ &&
        !note_relayout(tree.dom, changed.span(), *content, places->span())) {
        relayout_.clear();
    }
    // The styles and the style attributes point into the attributes of the
    // tree of the last cascade: keep that tree.
    if (styled_tree_.dom.nodes().empty()) {
        styled_tree_ = std::move(tree_);
    }
    tree_ = std::move(tree);
    inline_content_ = std::move(*content);
    places_ = std::move(*places);
    content_from_shown_ = false;
    needs_layout_ = true;
    follow_host_texts();
    // The shown styles and their inline content follow the new text.
    show_after_change(viewport);
    if (content_from_shown_) {
        // The shown styles gave other inline content.
        relayout_.clear();
    }
    return {};
}

bool Document::note_relayout_containers(const Dom& dom, std::span<const std::uint8_t> changed,
                                        Array<std::uint8_t>& dirty) noexcept {
    const std::span<const Style> styles = computed_.styles();
    if (!dirty.reserve(changed.size())) {
        return false;
    }
    for (std::size_t index = 0; index < changed.size(); ++index) {
        dirty.push_back_within_capacity(0);
    }
    for (NodeIndex index = 0; index < changed.size(); ++index) {
        if (changed[index] == 0) {
            continue;
        }
        const NodeIndex container = run_container(dom, styles, index);
        if (container == no_node) {
            return false;
        }
        if (dirty[container] == 0 && !relayout_.push_back(container)) {
            return false;
        }
        dirty[container] = 1;
    }
    return true;
}

bool Document::note_relayout(const Dom& dom, std::span<const std::uint8_t> changed,
                             const InlineContent& content, std::span<GlyphPlace> places) noexcept {
    Array<std::uint8_t> dirty(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    if (!note_relayout_containers(dom, changed, dirty)) {
        return false;
    }
    // The other runs are copies: their glyphs keep the places of the last
    // layout, which the copies of their items find at other indices.
    const std::span<const InlineRun> old_runs = inline_content_.runs();
    const std::span<const InlineRun> new_runs = content.runs();
    std::size_t old_run = 0;
    std::size_t new_run = 0;
    while (old_run < old_runs.size() || new_run < new_runs.size()) {
        const bool old_dirty = old_run < old_runs.size() && dirty[old_runs[old_run].container] != 0;
        const bool new_dirty = new_run < new_runs.size() && dirty[new_runs[new_run].container] != 0;
        if (old_dirty || new_dirty) {
            old_run += old_dirty ? 1 : 0;
            new_run += new_dirty ? 1 : 0;
            continue;
        }
        if (old_run == old_runs.size() || new_run == new_runs.size() ||
            old_runs[old_run].container != new_runs[new_run].container) {
            return false;
        }
        copy_run_places(inline_content_, old_runs[old_run], content, new_runs[new_run], places);
        ++old_run;
        ++new_run;
    }
    return true;
}

void Document::copy_run_places(const InlineContent& old_content, const InlineRun& old_run,
                               const InlineContent& content, const InlineRun& run,
                               std::span<GlyphPlace> places) const noexcept {
    const std::span<const InlineItem> old_items = old_content.items(old_run);
    const std::span<const InlineItem> items = content.items(run);
    for (std::size_t number = 0; number < items.size() && number < old_items.size(); ++number) {
        for (std::uint32_t glyph = 0; glyph < items[number].glyph_count; ++glyph) {
            places[items[number].first_glyph + glyph] =
                places_[old_items[number].first_glyph + glyph];
        }
    }
    for (std::uint32_t glyph = 0; glyph < run.ellipsis_glyph_count; ++glyph) {
        places[run.first_ellipsis_glyph + glyph] = places_[old_run.first_ellipsis_glyph + glyph];
    }
}

std::expected<void, Error> Document::set_path(std::string_view path) noexcept {
    if (const std::expected<void, Error> reserved = path_.reserve(path.size()); !reserved) {
        return reserved;
    }
    for (const char character : path) {
        path_.push_back_within_capacity(character);
    }
    return {};
}

namespace {

// The parts of a bound tree that a hit test reads.
struct HitTree {
    std::span<const Node> nodes;
    std::span<const LayoutBox> boxes;
    std::span<const Style> styles;
};

// `point` in the space of the box of `node` before its own transform, from
// a point in the space of its parent. Paint applies the transforms from the
// top-level element down, and this undoes them one at a time in the same
// order.
std::expected<Point, NoInverse> into_box(const HitTree& tree, NodeIndex node,
                                         Point point) noexcept {
    const Style& style = tree.styles[node];
    if (!takes_transform(tree.nodes[node], style)) {
        return point;
    }
    const std::expected<Affine, NoInverse> back = inverse(box_transform(tree.boxes[node], style));
    if (!back) {
        return std::unexpected(back.error());
    }
    return Point{
        .x = back->x_of(point.x, point.y),
        .y = back->y_of(point.x, point.y),
    };
}

bool holds(const LayoutBox& box, Point point) noexcept {
    return point.x >= static_cast<double>(box.x) &&
           point.x < static_cast<double>(box.x + box.width) &&
           point.y >= static_cast<double>(box.y) &&
           point.y < static_cast<double>(box.y + box.height);
}

// True when `point`, in the space of the box, is in its padding box on each
// axis that clips, and inside its round corners when both axes clip.
bool in_padding_box(const LayoutBox& box, const Style& style, ClipAxes axes, Point point) noexcept {
    const auto left = static_cast<double>(box.x + box.border.left);
    const auto top = static_cast<double>(box.y + box.border.top);
    const auto right = static_cast<double>(box.x + box.width - box.border.right);
    const auto bottom = static_cast<double>(box.y + box.height - box.border.bottom);
    if ((axes.x && (point.x < left || point.x >= right)) ||
        (axes.y && (point.y < top || point.y >= bottom))) {
        return false;
    }
    if (!axes.x || !axes.y) {
        return true;
    }
    // The point is out when it is in the square of a round corner and out
    // of its ellipse.
    const std::array<float, radius_count> radii = padding_radii(box, style);
    const std::array<double, 4> corner_x = {left, right, right, left};
    const std::array<double, 4> corner_y = {top, top, bottom, bottom};
    const std::array<double, 4> sign_x = {1.0, -1.0, -1.0, 1.0};
    const std::array<double, 4> sign_y = {1.0, 1.0, -1.0, -1.0};
    for (std::size_t corner = 0; corner < corner_x.size(); ++corner) {
        const auto radius_x = static_cast<double>(radii.at(corner * 2));
        const auto radius_y = static_cast<double>(radii.at((corner * 2) + 1));
        if (radius_x <= 0.0 || radius_y <= 0.0) {
            continue;
        }
        const double center_x = corner_x.at(corner) + (sign_x.at(corner) * radius_x);
        const double center_y = corner_y.at(corner) + (sign_y.at(corner) * radius_y);
        const double offset_x = (point.x - center_x) * sign_x.at(corner);
        const double offset_y = (point.y - center_y) * sign_y.at(corner);
        if (offset_x < 0.0 && offset_y < 0.0) {
            const double unit_x = offset_x / radius_x;
            const double unit_y = offset_y / radius_y;
            if ((unit_x * unit_x) + (unit_y * unit_y) > 1.0) {
                return false;
            }
        }
    }
    return true;
}

// Finds the last element in paint order whose box holds a point, with the
// steps of a PaintWalk: paint draws that element on top. A box out of the
// clips around it gets no hit, and a transform with no inverse leaves no
// point in its boxes. Document::hit_test() finds the HitPoint of each node
// first, so each step costs the same at each depth.
class HitVisitor {
  public:
    struct Saved {};

    HitVisitor(const Document& document, std::span<const HitPoint> points) noexcept
        : document_(&document), points_(points) {}

    void box(NodeIndex node) noexcept { check(node); }
    void run(std::uint32_t run) noexcept {
        const InlineContent& content = document_->inline_content();
        for (const InlineItem& item : content.items(content.runs()[run])) {
            if (item.kind == InlineItemKind::open) {
                check(item.node);
            }
        }
    }
    void end_box(NodeIndex /*node*/) noexcept {}
    static Saved enter_clip(NodeIndex /*node*/) noexcept { return {}; }
    static Saved enter_layer(NodeIndex /*node*/) noexcept { return {}; }
    static Saved enter_atomic(NodeIndex /*node*/) noexcept { return {}; }
    static Saved enter_context(NodeIndex /*node*/) noexcept { return {}; }
    static void leave(const Saved& /*saved*/) noexcept {}
    [[nodiscard]] NodeIndex found() const noexcept { return found_; }

  private:
    void check(NodeIndex node) noexcept {
        const HitPoint& point = points_[node];
        const bool inside = point.holder == no_node || points_[point.holder].content_inside;
        if (inside && point.valid && document_->dom().nodes()[node].kind == NodeKind::element &&
            document_->styles()[node].pointer_events != PointerEvents::none &&
            holds(document_->boxes()[node], point.local)) {
            found_ = node;
        }
    }

    const Document* document_;
    std::span<const HitPoint> points_;
    NodeIndex found_ = no_node;
};

} // namespace

void Document::find_hit_points(float x_position, float y_position,
                               std::span<HitPoint> points) const noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    const HitTree tree{.nodes = nodes, .boxes = boxes_.span(), .styles = styles()};
    const HitPoint top{
        .local = Point{.x = static_cast<double>(x_position), .y = static_cast<double>(y_position)},
        .valid = true,
        .content_inside = true,
        .holder = no_node,
        .holder_self = no_node,
    };
    // A parent comes before its children: each node takes the point and the
    // clips from its parent and from the box that holds it.
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        const NodeIndex parent = nodes[node].parent;
        const Style& style = styles()[node];
        HitPoint& point = points[node];
        const HitPoint& outer = parent != no_node ? points[parent] : top;
        const Holders holders = holders_of(nodes[node], style, node, outer.holder_self);
        point.holder = holders.holder;
        point.holder_self = holders.holder_self;
        const std::expected<Point, NoInverse> local =
            outer.valid ? into_box(tree, node, outer.local) : std::unexpected(NoInverse{});
        point.valid = local.has_value();
        point.local = local.value_or(Point{});
        point.content_inside = point.holder == no_node || points[point.holder].content_inside;
        if (const ClipAxes axes = nodes[node].kind == NodeKind::element && boxes_[node].displayed
                                      ? clip_axes(tree_.dom, node, style)
                                      : ClipAxes{.x = false, .y = false};
            axes.x || axes.y) {
            point.content_inside = point.content_inside && point.valid &&
                                   in_padding_box(boxes_[node], style, axes, point.local);
        }
    }
}

NodeIndex Document::hit_test(float x_position, float y_position, const Viewport& viewport,
                             std::span<PaintLayer> layers,
                             std::span<HitPoint> points) const noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    NodeIndex found = no_node;
    if (layers.size() >= nodes.size() && points.size() >= nodes.size()) {
        find_hit_points(x_position, y_position, points);
        HitVisitor visitor(*this, points);
        PaintWalk<HitVisitor>(tree_.dom, styles(), boxes_.span(), inline_content_, layers, visitor)
            .run();
        found = visitor.found();
    }
    NodeIndex root = no_node;
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (nodes[node].parent == no_node && nodes[node].kind == NodeKind::element &&
            boxes_[node].displayed && nodes[node].name_or_text == "html") {
            root = node;
        }
    }
    if (found != no_node) {
        return found;
    }
    const bool in_viewport = x_position >= 0.0F && x_position < viewport.width &&
                             y_position >= 0.0F && y_position < viewport.height;
    return in_viewport ? root : no_node;
}

std::expected<Point, NoInverse> Document::local_point(NodeIndex node, float x_position,
                                                      float y_position) const noexcept {
    Point point{
        .x = static_cast<double>(x_position),
        .y = static_cast<double>(y_position),
    };
    // The walk up finds the parents, and the point goes into their boxes
    // from the top down, as in a hit test. A node with a box is at most
    // max_layout_depth deep; for a deeper node, which paint does not draw,
    // the walk stops there.
    const std::span<const Node> nodes = tree_.dom.nodes();
    std::array<NodeIndex, max_layout_depth> chain{};
    std::size_t count = 0;
    for (NodeIndex index = node; index != no_node && count < chain.size();
         index = nodes[index].parent) {
        chain.at(count++) = index;
    }
    const HitTree tree{.nodes = nodes, .boxes = boxes_.span(), .styles = styles()};
    while (count > 0) {
        const std::expected<Point, NoInverse> local = into_box(tree, chain.at(--count), point);
        if (!local) {
            return local;
        }
        point = *local;
    }
    return point;
}

bool Document::set_hover(NodeIndex node) noexcept {
    return move_state(hover_node_, node, element_state_hover);
}

bool Document::set_active(NodeIndex node) noexcept {
    const bool changed = move_state(active_node_, node, element_state_active);
    restore_active();
    return changed;
}

bool Document::set_focus(NodeIndex node) noexcept {
    if (node == focus_node_) {
        return false;
    }
    set_state(focus_node_, all_focus_states, false);
    set_focus_states(tree_.dom, states_.span(), node, focus_visible_);
    focus_node_ = node;
    needs_restyle_ = true;
    return true;
}

void Document::set_focus_visible(bool visible) noexcept {
    if (visible == focus_visible_) {
        return;
    }
    focus_visible_ = visible;
    if (focus_node_ != no_node) {
        set_own_state(focus_node_, element_state_focus_visible, false);
        set_focus_states(tree_.dom, states_.span(), focus_node_, visible);
        needs_restyle_ = true;
    }
}

void Document::toggle_checked(NodeIndex node) noexcept {
    states_[node] = static_cast<std::uint8_t>(states_[node] ^ element_state_checked);
    controls_[node].dirty = true;
    needs_restyle_ = true;
}

void Document::set_checked(NodeIndex node, bool checked) noexcept {
    set_own_state(node, element_state_checked, checked);
    controls_[node].pending = true;
    needs_restyle_ = true;
}

std::string_view Document::input_text(NodeIndex node) const noexcept {
    if (const ControlTexts::Entry* entry = texts_.find(node); entry != nullptr) {
        return {entry->data, entry->size};
    }
    const Attribute* value = tree_.dom.find_attribute(tree_.dom.nodes()[node], "value");
    return value != nullptr ? value->value : std::string_view();
}

std::uint32_t Document::input_caret(NodeIndex node) const noexcept {
    const std::string_view text = input_text(node);
    const auto size = static_cast<std::uint32_t>(text.size());
    const ControlState& control = controls_[node];
    // A new text from the host can be shorter, or have a character where
    // the caret was: the caret goes to the start of that character.
    std::uint32_t caret = control.has_caret ? std::min(control.caret, size) : size;
    while (caret > 0 && caret < size && is_utf8_continuation_byte(text[caret])) {
        --caret;
    }
    return caret;
}

void Document::set_input_caret(NodeIndex node, std::uint32_t caret) noexcept {
    controls_[node].caret = caret;
    controls_[node].has_caret = true;
    // The text can scroll to show the caret.
    needs_layout_ = true;
}

std::expected<void, Error> Document::set_input_text(NodeIndex node, std::string_view text,
                                                    std::uint32_t caret, bool bound) noexcept {
    if (const std::expected<void, Error> set = texts_.set(node, text, bound); !set) {
        return set;
    }
    set_input_caret(node, caret);
    show_input_texts(tree_.dom, [](NodeIndex same) noexcept { return same; });
    set_blank_states(tree_.dom, states_.span());
    needs_restyle_ = true;
    return {};
}

template <class Remap> void Document::show_input_texts(Dom& dom, Remap remap) const noexcept {
    const std::span<const Node> nodes = dom.nodes();
    for (const Node& node : nodes) {
        if (node.first_child == no_node || control_type(dom, node) != ControlType::text) {
            continue;
        }
        const Attribute* value = dom.find_attribute(node, "value");
        dom.set_text(node.first_child, value != nullptr ? value->value : std::string_view());
    }
    texts_.visit([&](const ControlTexts::Entry& entry) noexcept {
        const NodeIndex now = remap(entry.node);
        if (now != no_node && nodes[now].first_child != no_node) {
            dom.set_text(nodes[now].first_child, std::string_view(entry.data, entry.size));
        }
    });
}

double Document::range_value(NodeIndex node) const noexcept {
    const ControlState& control = controls_[node];
    if (control.dirty || control.pending) {
        return control.number;
    }
    const Node& element = tree_.dom.nodes()[node];
    return RangeRules::of(tree_.dom, element).default_value(tree_.dom, element);
}

void Document::set_range_value(NodeIndex node, double value, bool bound) noexcept {
    ControlState& control = controls_[node];
    control.number = value;
    control.pending = bound;
    control.dirty = control.dirty || !bound;
}

bool Document::end_pending() noexcept {
    bool changed = texts_.end_pending();
    if (changed) {
        show_input_texts(tree_.dom, [](NodeIndex same) noexcept { return same; });
        set_blank_states(tree_.dom, states_.span());
        follow_host_texts();
        needs_restyle_ = true;
    }
    const std::span<const Node> nodes = tree_.dom.nodes();
    for (NodeIndex index = 0; index < controls_.size(); ++index) {
        if (!controls_[index].pending) {
            continue;
        }
        controls_[index].pending = false;
        changed = true;
        if (control_type(tree_.dom, nodes[index]) == ControlType::checkbox) {
            const unsigned bits = states_[index] & ~unsigned{element_state_checked};
            states_[index] =
                static_cast<std::uint8_t>(bits | initial_states(tree_.dom, nodes[index]));
            needs_restyle_ = true;
        }
    }
    return changed;
}

bool Document::set_key_active(NodeIndex node) noexcept {
    if (node == key_active_node_) {
        return false;
    }
    set_own_state(key_active_node_, element_state_active, false);
    key_active_node_ = node;
    restore_active();
    needs_restyle_ = true;
    return true;
}

void Document::set_own_state(NodeIndex node, std::uint8_t state, bool set) noexcept {
    if (node == no_node) {
        return;
    }
    const unsigned bits = states_[node];
    states_[node] = static_cast<std::uint8_t>(set ? bits | state : bits & ~unsigned{state});
}

void Document::restore_active() noexcept {
    set_state(active_node_, element_state_active, true);
    set_own_state(key_active_node_, element_state_active, true);
}

bool Document::move_state(NodeIndex& current, NodeIndex node, std::uint8_t state) noexcept {
    if (node == current) {
        return false;
    }
    set_state(current, state, false);
    set_state(node, state, true);
    current = node;
    needs_restyle_ = true;
    return true;
}

void Document::set_state(NodeIndex node, std::uint8_t state, bool set) noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    for (NodeIndex index = node; index != no_node; index = nodes[index].parent) {
        const unsigned bits = states_[index];
        states_[index] = static_cast<std::uint8_t>(set ? bits | state : bits & ~unsigned{state});
    }
}

std::expected<void, Error> Document::follow_boxes(const Viewport& viewport) noexcept {
    if (!animations_.uses_other_boxes(boxes_.span())) {
        return {};
    }
    if (any_motion(needs_cascade)) {
        // The shown styles come with new inline content, which needs a layout:
        // the next update makes both.
        needs_shown_ = true;
        return {};
    }
    // Only the transforms change, and they do not change the layout.
    paint_full_ = true;
    return refresh_shown(viewport);
}

std::expected<void, Error> Document::layout(const Viewport& viewport) noexcept {
    // The natural sizes are for the nodes of the last image pass; after a
    // bind that changed the nodes, the next pass has them.
    const std::span<const ReplacedSize> replaced = replaced_.size() == tree_.dom.nodes().size()
                                                       ? replaced_.span()
                                                       : std::span<const ReplacedSize>();
    // After a change of only text, only the lines of its containers when
    // that moves no other box.
    if (!relayout_.empty() &&
        relayout_lines(tree_.dom.nodes(), styles(), inline_content_, viewport, boxes_.span(),
                       scratch_.span(), places_.span(), replaced, relayout_.span())) {
        // Without memory for the list, the paint does all again.
        paint_full_ = paint_full_ || !paint_lines_.append(relayout_.span());
    } else {
        if (const std::expected<void, Error> built =
                grids_.build(tree_.dom.nodes(), styles(), &inline_content_);
            !built) {
            needs_layout_ = true;
            return built;
        }
        compute_layout(tree_.dom.nodes(), styles(), &inline_content_, viewport, boxes_.span(),
                       scratch_.span(), places_.span(), replaced, &grids_);
        paint_full_ = true;
    }
    relayout_.clear();
    if (const std::expected<void, Error> followed = follow_boxes(viewport); !followed) {
        needs_layout_ = true;
        return followed;
    }
    scroll_inputs();
    needs_layout_ = false;
    return {};
}

float Document::caret_x(NodeIndex node) const noexcept {
    const LayoutBox& box = boxes_[node];
    float x_position = box.x + box.border.left + box.padding.left;
    const std::uint32_t caret = input_caret(node);
    const NodeIndex text = tree_.dom.nodes()[node].first_child;
    const std::uint32_t run = text == no_node ? no_run : inline_content_.run_at(text);
    if (run == no_run) {
        return x_position;
    }
    // The caret is at the start of the first glyph at or after it, or at
    // the end of the last glyph. Glyph places are from the box of their
    // container.
    const float container_x = boxes_[inline_content_.runs()[run].container].x;
    for (const InlineItem& item : inline_content_.items(inline_content_.runs()[run])) {
        if (item.kind != InlineItemKind::text || item.node != text) {
            continue;
        }
        const std::span<const InlineGlyph> glyphs = inline_content_.glyphs(item);
        const std::span<const GlyphPlace> places =
            places_.span().subspan(item.first_glyph, glyphs.size());
        for (std::size_t index = 0; index < glyphs.size(); ++index) {
            if (glyphs[index].cluster >= caret) {
                return container_x + places[index].x;
            }
            x_position = container_x + places[index].x + glyphs[index].advance;
        }
    }
    return x_position;
}

void Document::follow_host_texts() noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (control_type(tree_.dom, nodes[node]) != ControlType::text ||
            texts_.find(node) != nullptr) {
            continue;
        }
        ControlState& control = controls_[node];
        if (const std::uint64_t hash = text_hash(input_text(node)); hash != control.host_text) {
            control.host_text = hash;
            control.change_base = hash;
        }
    }
}

void Document::scroll_inputs() noexcept {
    const std::span<const Node> nodes = tree_.dom.nodes();
    for (NodeIndex node = 0; node < nodes.size(); ++node) {
        if (control_type(tree_.dom, nodes[node]) != ControlType::text ||
            nodes[node].first_child == no_node) {
            continue;
        }
        ControlState& control = controls_[node];
        const LayoutBox& box = boxes_[node];
        const float left = box.x + box.border.left + box.padding.left;
        const float right = box.x + box.width - box.border.right - box.padding.right;
        float scroll = 0.0F;
        if (node == focus_node_) {
            // The least move from the last one that shows the caret, and
            // no space after the end of the text.
            const float caret = caret_x(node);
            const std::uint32_t saved = controls_[node].caret;
            const bool had_caret = controls_[node].has_caret;
            controls_[node].caret = static_cast<std::uint32_t>(input_text(node).size());
            controls_[node].has_caret = true;
            const float end = caret_x(node);
            controls_[node].caret = saved;
            controls_[node].has_caret = had_caret;
            scroll = std::min(control.scroll, std::max(end - right, 0.0F));
            scroll = std::max(scroll, caret - right);
            scroll = std::min(scroll, caret - left);
            scroll = std::max(scroll, 0.0F);
        }
        control.scroll = scroll;
        if (scroll == 0.0F) {
            continue;
        }
        const std::uint32_t run = inline_content_.run_at(nodes[node].first_child);
        for (const InlineItem& item : inline_content_.items(inline_content_.runs()[run])) {
            if (item.kind == InlineItemKind::text) {
                for (std::size_t index = 0; index < item.glyph_count; ++index) {
                    places_[item.first_glyph + index].x -= scroll;
                }
            }
        }
    }
}

std::expected<void, Error> Document::clear_images() noexcept {
    const std::size_t count = tree_.dom.nodes().size();
    node_images_.clear();
    replaced_.clear();
    if (const std::expected<void, Error> reserved = node_images_.reserve(count); !reserved) {
        return reserved;
    }
    if (const std::expected<void, Error> reserved = replaced_.reserve(count); !reserved) {
        return reserved;
    }
    for (std::size_t index = 0; index < count; ++index) {
        node_images_.push_back_within_capacity(NodeImages{});
        replaced_.push_back_within_capacity(ReplacedSize{});
    }
    return {};
}

} // namespace rakit::ui
