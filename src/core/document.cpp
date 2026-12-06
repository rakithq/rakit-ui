#include "core/document.hpp"

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/event_handlers.hpp"
#include "core/font_face.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "rakit_ui.h"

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

// True when a rule of the sheets has :hover or :active, which no element has
// at the load.
// The state bits of the pseudo-classes that the sheets use.
std::uint8_t used_states(std::span<const StyleSheetInput> sheets) noexcept {
    unsigned states = 0;
    for (const StyleSheetInput& input : sheets) {
        for (const SimpleSelector& simple : input.sheet->simple_selectors()) {
            if (simple.kind != SimpleSelectorKind::pseudo_class) {
                continue;
            }
            if (simple.pseudo_class == PseudoClass::hover) {
                states |= element_state_hover;
            } else if (simple.pseudo_class == PseudoClass::active) {
                states |= element_state_active;
            } else if (simple.pseudo_class == PseudoClass::focus) {
                states |= element_state_focus;
            }
        }
    }
    return static_cast<std::uint8_t>(states);
}

} // namespace

std::expected<Document*, Error>
Document::create(Dom dom, StyleSheetList sheet_list, std::span<const StyleSheetInput> sheets,
                 std::span<const FontFace> faces, const Viewport& viewport,
                 const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept {
    std::expected<InlineStyles, Error> inline_styles =
        InlineStyles::create(dom, allocator, diagnostics);
    if (!inline_styles) {
        return std::unexpected(inline_styles.error());
    }
    // The warning flags are shared by more cascades: the later ones give
    // states to each element, so that the rules with :hover, :active and
    // :focus give their warnings at the load too.
    Array<std::uint8_t> reported(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    std::expected<ComputedStyles, Error> computed = compute_styles(
        dom, *inline_styles, sheets, diagnostics, viewport, allocator, ElementStates(), &reported);
    if (!computed) {
        return std::unexpected(computed.error());
    }
    // A rule for one state can override a rule for another state, so each
    // combination of the states that the sheets use gets a cascade.
    const unsigned used = used_states(sheets);
    for (unsigned states = used; states != 0; states = (states - 1) & used) {
        if (const std::expected<ComputedStyles, Error> checked = compute_styles(
                dom, *inline_styles, sheets, diagnostics, viewport, allocator,
                ElementStates{.bits = {}, .all = static_cast<std::uint8_t>(states)}, &reported);
            !checked) {
            return std::unexpected(checked.error());
        }
    }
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
    const std::size_t count = dom.nodes().size();
    Array<LayoutBox> boxes(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = boxes.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    Array<LayoutScratch> scratch(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = scratch.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    Array<std::uint8_t> states(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = states.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < count; ++index) {
        boxes.push_back_within_capacity(LayoutBox{});
        scratch.push_back_within_capacity(LayoutScratch{});
        states.push_back_within_capacity(0);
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
    std::expected<EventHandlers, Error> handlers =
        EventHandlers::create(dom, allocator, diagnostics);
    if (!handlers) {
        return std::unexpected(handlers.error());
    }
    return allocator.create<Document>(
        RKUI_MEMORY_TAG_DOCUMENT, std::move(dom), std::move(sheet_list), std::move(quiet_sheets),
        std::move(*inline_styles), std::move(*computed), std::move(*content), std::move(*places),
        std::move(boxes), std::move(scratch), std::move(states), std::move(*handlers), allocator);
}

std::expected<void, Error> Document::restyle(const Viewport& viewport) noexcept {
    std::expected<ComputedStyles, Error> computed =
        compute_styles(dom_, inline_styles_, sheets_.span(), DiagnosticSink::none(), viewport,
                       allocator_, ElementStates{.bits = states_.span(), .all = 0});
    if (!computed) {
        return std::unexpected(computed.error());
    }
    // The text depends on the styles, so it gets its fonts and its shape
    // again.
    std::expected<InlineContent, Error> content = InlineContent::build(
        dom_, computed->styles(), font_faces_.span(), allocator_, DiagnosticSink::none());
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    computed_ = std::move(*computed);
    inline_content_ = std::move(*content);
    places_ = std::move(*places);
    needs_layout_ = true;
    needs_restyle_ = false;
    return {};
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

NodeIndex Document::hit_test(float x_position, float y_position,
                             const Viewport& viewport) const noexcept {
    const std::span<const Node> nodes = dom_.nodes();
    NodeIndex root = no_node;
    for (auto index = static_cast<NodeIndex>(nodes.size()); index-- > 0;) {
        const LayoutBox& box = boxes_[index];
        if (nodes[index].kind != NodeKind::element || !box.displayed) {
            continue;
        }
        if (styles()[index].pointer_events != PointerEvents::none && x_position >= box.x &&
            x_position < box.x + box.width && y_position >= box.y &&
            y_position < box.y + box.height) {
            return index;
        }
        if (nodes[index].parent == no_node && nodes[index].name_or_text == "html") {
            root = index;
        }
    }
    const bool in_viewport = x_position >= 0.0F && x_position < viewport.width &&
                             y_position >= 0.0F && y_position < viewport.height;
    return in_viewport ? root : no_node;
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
    set_own_state(focus_node_, element_state_focus, false);
    set_own_state(node, element_state_focus, true);
    focus_node_ = node;
    needs_restyle_ = true;
    return true;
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
    const std::span<const Node> nodes = dom_.nodes();
    for (NodeIndex index = node; index != no_node; index = nodes[index].parent) {
        const unsigned bits = states_[index];
        states_[index] = static_cast<std::uint8_t>(set ? bits | state : bits & ~unsigned{state});
    }
}

void Document::layout(const Viewport& viewport) noexcept {
    compute_layout(dom_.nodes(), computed_.styles(), &inline_content_, viewport, boxes_.span(),
                   scratch_.span(), places_.span());
    needs_layout_ = false;
}

} // namespace rakit::ui
