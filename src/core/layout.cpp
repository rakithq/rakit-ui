#include "core/layout.hpp"

#include "core/box_transform.hpp"
#include "core/dom.hpp"
#include "core/grid.hpp"
#include "core/grid_tracks.hpp"
#include "core/inline_content.hpp"
#include "core/length.hpp"
#include "core/pixels.hpp"
#include "core/style.hpp"
#include "core/track_lists.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace rakit::ui {
namespace {

// A size that layout does not know yet, such as the height of a block with
// height: auto before its content.
constexpr float indefinite = -1.0F;
constexpr float no_limit = std::numeric_limits<float>::infinity();
constexpr float hundred = 100.0F;
constexpr float half = 0.5F;
// Text that is wider than its line by less than this still fits: a width
// that comes from the width of the text can be smaller by a rounding error.
// It is the unit of a length in Chrome.
constexpr float line_slack = 1.0F / 64.0F;

// The result of the layout of a block-level box, for its parent.
struct BlockResult {
    float border_height;
    // The margins that collapse through the top and the bottom edge of the
    // box: its own margin and the margins of children that adjoin it.
    MarginStrut top;
    MarginStrut bottom;
    // True when the top and the bottom margins collapse through the box: it
    // has no height and no content.
    bool through;
};

// The limits of a content size.
struct SizeLimits {
    float min;
    float max;

    [[nodiscard]] float clamp(float size) const noexcept {
        return std::max(std::min(size, max), min);
    }
};

// The value of a length in px: a percentage of `basis`, or 0 for a keyword
// and for a percentage of an indefinite basis. A percentage of a large
// basis stays inside max_length, as a length does, so that sums of a few
// sizes stay finite.
float resolve(const Length& length, float basis, const Style& style) noexcept {
    if (length.type == LengthType::pixels) {
        return length.value;
    }
    if (length.type == LengthType::percent && basis >= 0.0F) {
        return std::clamp(basis * length.value / hundred, -max_length, max_length);
    }
    if (length.type == LengthType::mixed) {
        // A percentage of an indefinite basis counts as 0.
        const float part = basis >= 0.0F ? basis * length.percent / hundred : 0.0F;
        return std::clamp(length.value + part, -max_length, max_length);
    }
    if (length.type == LengthType::formula) {
        return static_cast<float>(
            resolve_length(length, static_cast<double>(std::max(basis, 0.0F)), style.formulas));
    }
    return 0.0F;
}

// True when a size has a value in px: a length, or a percentage of a
// definite basis.
bool is_definite(const Length& length, float basis) noexcept {
    return length.type == LengthType::pixels || (length.has_percent() && basis >= 0.0F);
}

// The size of a number with no sign. <cmath> is not one of the headers of
// the core.
float magnitude(float value) noexcept {
    return std::max(value, -value);
}

// The ascent and the descent of a box on a line, with the half-leading of
// its line-height, from the baseline.
struct LineMetrics {
    float ascent;
    float descent;
};

float horizontal(const Edges& edges) noexcept {
    return edges.left + edges.right;
}
float vertical(const Edges& edges) noexcept {
    return edges.top + edges.bottom;
}

bool same_edges(const Edges& first, const Edges& second) noexcept {
    return first.top == second.top && first.right == second.right &&
           first.bottom == second.bottom && first.left == second.left;
}

bool same_input(const ContentInput& first, const ContentInput& second) noexcept {
    return first.content_width == second.content_width &&
           first.content_height == second.content_height && first.min_height == second.min_height &&
           first.max_height == second.max_height && first.margin_top == second.margin_top &&
           same_edges(first.border, second.border) && same_edges(first.padding, second.padding);
}

bool is_row(FlexDirection direction) noexcept {
    return direction == FlexDirection::row || direction == FlexDirection::row_reverse;
}

bool is_reverse(FlexDirection direction) noexcept {
    return direction == FlexDirection::row_reverse || direction == FlexDirection::column_reverse;
}

// The place of the first item and the space between items, for the free
// space of a line or of the lines.
struct Distribution {
    float offset;
    float between;
};

// Places items with justify-content or align-content. `alignment` is
// already one of normal, flex_start, flex_end, center and the space values.
// With negative free space, the space values act as flex-start, as in
// Chrome.
Distribution distribute(Alignment alignment, float free, std::uint32_t count) noexcept {
    const auto items = static_cast<float>(count);
    switch (alignment) {
    case Alignment::flex_end:
        return Distribution{.offset = free, .between = 0.0F};
    case Alignment::center:
        return Distribution{.offset = free * half, .between = 0.0F};
    case Alignment::space_between:
        if (free <= 0.0F || count < 2) {
            return Distribution{.offset = 0.0F, .between = 0.0F};
        }
        return Distribution{.offset = 0.0F, .between = free / (items - 1.0F)};
    case Alignment::space_around:
        if (free <= 0.0F) {
            return Distribution{.offset = 0.0F, .between = 0.0F};
        }
        return Distribution{.offset = free / items * half, .between = free / items};
    case Alignment::space_evenly:
        if (free <= 0.0F) {
            return Distribution{.offset = 0.0F, .between = 0.0F};
        }
        return Distribution{.offset = free / (items + 1.0F), .between = free / (items + 1.0F)};
    default:
        return Distribution{.offset = 0.0F, .between = 0.0F};
    }
}

// With negative free space, space-around and space-evenly fall back to
// start, as in Chrome.
Alignment fallback(Alignment alignment, float free) noexcept {
    if (free < 0.0F &&
        (alignment == Alignment::space_around || alignment == Alignment::space_evenly)) {
        return Alignment::start;
    }
    return alignment;
}

// Changes the values of justify-content that depend on the writing mode
// (start, end, left and right) to flex-start or flex-end. The library has
// only left-to-right, top-to-bottom text, so start is left or top.
Alignment main_alignment(Alignment alignment, bool row, bool reverse) noexcept {
    switch (alignment) {
    case Alignment::start:
    case Alignment::left:
        return reverse ? Alignment::flex_end : Alignment::flex_start;
    case Alignment::end:
        return reverse ? Alignment::flex_start : Alignment::flex_end;
    case Alignment::right:
        // In a column, left and right act as start.
        if (!row) {
            return reverse ? Alignment::flex_end : Alignment::flex_start;
        }
        return reverse ? Alignment::flex_start : Alignment::flex_end;
    case Alignment::normal:
    case Alignment::stretch:
        return Alignment::flex_start;
    default:
        return alignment;
    }
}

class LayoutEngine {
  public:
    LayoutEngine(std::span<const Node> nodes, std::span<const Style> styles,
                 const InlineContent* content, const Viewport& viewport, std::span<LayoutBox> boxes,
                 std::span<LayoutScratch> scratch, std::span<GlyphPlace> places,
                 std::span<const ReplacedSize> replaced, GridPlan* grids) noexcept
        : nodes_(nodes), styles_(styles), content_(content), viewport_(viewport), boxes_(boxes),
          scratch_(scratch), places_(places), replaced_(replaced), grids_(grids) {}

    // Lays out again only the lines of `containers` after a change of only
    // the text of their runs, when that cannot move another box (see
    // relayout_lines()). Gives false when it cannot.
    bool relayout(std::span<const NodeIndex> containers) noexcept {
        // All are checked before the first one changes.
        return std::ranges::all_of(
                   containers,
                   [this](NodeIndex container) noexcept { return can_relayout(container); }) &&
               std::ranges::all_of(containers, [this](NodeIndex container) noexcept {
                   return relayout_container(container);
               });
    }

    void run() noexcept {
        mark_boxes();
        mark_grids();
        layout_top_level();
        layout_all_absolute_boxes();
        move_relative_line_content();
        to_viewport_coordinates();
        scroll_content();
    }

  private:
    // True when the lines of `container` can change with no change of its
    // size or of another box: it is a block in block flow up to the top,
    // with no scroll container around or in it and no width that comes from
    // its content, and its children are only text and inline elements that
    // are not relative.
    [[nodiscard]] bool can_relayout(NodeIndex container) const noexcept {
        if (container >= nodes_.size() || nodes_[container].kind != NodeKind::element ||
            !boxes_[container].displayed || !scratch_[container].has_layout ||
            scratch_[container].scroll_owner != no_node || is_scroll_container(container)) {
            return false;
        }
        for (NodeIndex node = container; node != no_node; node = nodes_[node].parent) {
            const Style& style = styles_[node];
            if (style.display != Display::block || is_absolute(node) ||
                width_needs_content(style) || (node != container && is_scroll_container(node))) {
                return false;
            }
        }
        for (NodeIndex child = nodes_[container].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (nodes_[child].kind == NodeKind::element && boxes_[child].displayed &&
                !is_plain_inline(child)) {
                return false;
            }
        }
        return true;
    }

    // True when the content of a block can change its width.
    [[nodiscard]] static bool width_needs_content(const Style& style) noexcept {
        return style.width.is_content_size() || style.min_width.is_content_size() ||
               style.max_width.is_content_size() || style.aspect_ratio.has_ratio;
    }

    // True for an inline element whose children are all text or such
    // elements, and that is not relative: its boxes are only line parts.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    [[nodiscard]] bool is_plain_inline(NodeIndex index) const noexcept {
        if (styles_[index].display != Display::inline_level ||
            styles_[index].position != Positioning::static_value || is_replaced(index)) {
            return false;
        }
        for (NodeIndex child = nodes_[index].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (nodes_[child].kind == NodeKind::element && boxes_[child].displayed &&
                !is_plain_inline(child)) {
                return false;
            }
        }
        return true;
    }

    // relayout() for one container: the same input as its last layout. Gives
    // false when the content got another size.
    bool relayout_container(NodeIndex container) noexcept {
        const ContentInput input = scratch_[container].layout_input;
        const ContentResult before = scratch_[container].layout_result;
        // The children start as in mark_boxes(); the node after the
        // subtree has a smaller depth.
        const std::uint32_t depth = scratch_[container].depth;
        NodeIndex end = container + 1;
        for (; end < nodes_.size() && scratch_[end].depth > depth; ++end) {
            const ScrollArea scroll = boxes_[end].scroll;
            const bool displayed = boxes_[end].displayed;
            const LayoutScratch old = scratch_[end];
            scratch_[end] = LayoutScratch{};
            scratch_[end].depth = old.depth;
            scratch_[end].positioned_parent = old.positioned_parent;
            scratch_[end].scroll_owner = old.scroll_owner;
            scratch_[end].in_overflow = old.in_overflow;
            scratch_[end].scroll_shift_x = old.scroll_shift_x;
            scratch_[end].scroll_shift_y = old.scroll_shift_y;
            boxes_[end] = LayoutBox{};
            boxes_[end].displayed = displayed;
            boxes_[end].scroll = scroll;
        }
        LayoutScratch& scratch = scratch_[container];
        scratch.has_layout = false;
        scratch.measure_count = 0;
        scratch.next_measure = 0;
        scratch.max_content_width = -1.0F;
        scratch.min_content_width = -1.0F;
        const ContentResult after =
            layout_content(container, input.content_width, input.content_height,
                           SizeLimits{.min = input.min_height, .max = input.max_height});
        if (after.content_height != before.content_height ||
            after.first_baseline != before.first_baseline ||
            after.last_baseline != before.last_baseline ||
            after.has_content != before.has_content || after.top.size() != before.top.size() ||
            after.bottom.size() != before.bottom.size()) {
            return false;
        }
        // The line parts are relative to the container, which has its
        // place in viewport coordinates, scroll included.
        for (NodeIndex index = container + 1; index < end; ++index) {
            if (!boxes_[index].displayed) {
                continue;
            }
            const NodeIndex parent = offset_parent(index);
            if (parent != no_node) {
                boxes_[index].x += boxes_[parent].x;
                boxes_[index].y += boxes_[parent].y;
            }
        }
        return true;
    }

    // Gives each element with a box `displayed`, and zero values to the
    // other nodes. A parent comes before its children in the nodes.
    void mark_boxes() noexcept {
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            const Node& node = nodes_[index];
            const bool top_level = node.parent == no_node;
            const std::uint32_t depth = top_level ? 1 : scratch_[node.parent].depth + 1;
            scratch_[index] = LayoutScratch{};
            scratch_[index].depth = depth;
            // The scroll offset stays from the last layout.
            const ScrollArea scroll = boxes_[index].scroll;
            boxes_[index] = LayoutBox{};
            boxes_[index].scroll.x = scroll.next_x();
            boxes_[index].scroll.y = scroll.next_y();
            // The content of a template has no box, as in a browser, also
            // when the template itself has one.
            // A text node has a box when it is a flex item with text.
            const bool has_kind = node.kind == NodeKind::element
                                      ? styles_[index].display != Display::none
                                      : own_run(index) != no_run;
            boxes_[index].displayed =
                has_kind && depth <= max_layout_depth &&
                (top_level ||
                 (boxes_[node.parent].displayed && nodes_[node.parent].name_or_text != "template"));
            if (!top_level) {
                const NodeIndex parent = node.parent;
                scratch_[index].positioned_parent =
                    holds_absolute_boxes(nodes_[parent], styles_[parent])
                        ? parent
                        : scratch_[parent].positioned_parent;
            }
            if (boxes_[index].displayed && is_absolute(index)) {
                const NodeIndex holder = scratch_[index].positioned_parent;
                NodeIndex& first =
                    holder != no_node ? scratch_[holder].first_absolute : viewport_absolute_;
                scratch_[index].next_absolute = first;
                first = index;
            }
        }
    }

    // Gives each grid container its place in the plan.
    void mark_grids() noexcept {
        if (grids_ == nullptr) {
            return;
        }
        std::uint32_t number = 0;
        for (const Grid& grid : grids_->grids()) {
            scratch_[grid.node].grid = number++;
        }
    }

    // True for a container that has its grid in the plan.
    [[nodiscard]] bool is_grid(NodeIndex index) const noexcept {
        return scratch_[index].grid != no_grid;
    }

    [[nodiscard]] Grid& grid_of(NodeIndex index) const noexcept {
        return grids_->grids()[scratch_[index].grid];
    }

    // True for a box out of the flow: it does not change the place of the
    // other boxes, and its holder gives it its place.
    [[nodiscard]] bool is_absolute(NodeIndex index) const noexcept {
        return nodes_[index].kind == NodeKind::element &&
               styles_[index].position == Positioning::absolute;
    }

    // A place or a move in px.
    struct Offset {
        float x = 0.0F;
        float y = 0.0F;
    };

    // The static place of an absolute box in the border box of its holder:
    // the boxes between its parent and the holder are in the flow, so their
    // places add up.
    [[nodiscard]] Offset static_place_of(NodeIndex index) const noexcept {
        Offset result{.x = scratch_[index].static_x, .y = scratch_[index].static_y};
        const NodeIndex holder = scratch_[index].positioned_parent;
        for (NodeIndex node = nodes_[index].parent; node != holder && node != no_node;) {
            result.x += boxes_[node].x;
            result.y += boxes_[node].y;
            const NodeIndex offset = scratch_[node].offset_node;
            node = offset != no_node ? offset : nodes_[node].parent;
        }
        return result;
    }

    // The static place of an absolute box in a flex container, in its border
    // box: the place of the box as the only item
    // of the container (CSS Flexbox 1, section 4.1).
    [[nodiscard]] Offset flex_static_offset(NodeIndex container, NodeIndex index) const noexcept {
        const Style& style = styles_[container];
        const LayoutBox& outer = boxes_[container];
        const LayoutBox& box = boxes_[index];
        const bool row = is_row(style.flex_direction);
        const bool reverse = is_reverse(style.flex_direction);
        const float free_x = outer.width - horizontal(outer.border) - horizontal(outer.padding) -
                             box.width - horizontal(box.margin);
        const float free_y = outer.height - vertical(outer.border) - vertical(outer.padding) -
                             box.height - vertical(box.margin);
        const float main_free = row ? free_x : free_y;
        float main =
            distribute(main_alignment(style.justify_content, row, reverse), main_free, 1).offset;
        if (reverse) {
            main = main_free - main;
        }
        const float cross_free = row ? free_y : free_x;
        const Alignment self = styles_[index].align_self;
        float cross = 0.0F;
        switch (self == Alignment::auto_value ? style.align_items : self) {
        case Alignment::flex_end:
        case Alignment::end:
        case Alignment::self_end:
            cross = cross_free;
            break;
        case Alignment::center:
            cross = cross_free * half;
            break;
        default:
            break;
        }
        if (style.flex_wrap == FlexWrap::wrap_reverse) {
            cross = cross_free - cross;
        }
        const float left = outer.border.left + outer.padding.left;
        const float top = outer.border.top + outer.padding.top;
        return row ? Offset{.x = left + main, .y = top + cross}
                   : Offset{.x = left + cross, .y = top + main};
    }

    // The static place of an absolute box in a grid container, in its border
    // box: its place as the only item of a grid with one cell. The cell is the
    // content box of the container, or its padding box when the container holds
    // the absolute box (CSS Grid 1, section 9).
    [[nodiscard]] Offset grid_static_offset(NodeIndex container, NodeIndex index) const noexcept {
        const LayoutBox& outer = boxes_[container];
        const LayoutBox& box = boxes_[index];
        const Edges padding =
            scratch_[index].positioned_parent == container ? Edges{} : outer.padding;
        const float free_x = outer.width - horizontal(outer.border) - horizontal(padding) -
                             box.width - horizontal(box.margin);
        const float free_y = outer.height - vertical(outer.border) - vertical(padding) -
                             box.height - vertical(box.margin);
        return Offset{
            .x = outer.border.left + padding.left +
                 aligned_offset(cell_alignment(container, index, GridAxis::columns), free_x),
            .y = outer.border.top + padding.top +
                 aligned_offset(cell_alignment(container, index, GridAxis::rows), free_y),
        };
    }

    // Absolute boxes come after the flow, when the size of each holder is
    // known. A holder comes before the boxes in it in node order, so its own
    // box is done before its absolute boxes.
    void layout_all_absolute_boxes() noexcept {
        layout_absolute_boxes(no_node);
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            if (boxes_[index].displayed && scratch_[index].first_absolute != no_node) {
                layout_absolute_boxes(index);
            }
        }
    }

    // Lays out the absolute boxes that `holder` holds, in its padding box
    // (CSS 2, section 10.1): no_node for the viewport.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void layout_absolute_boxes(NodeIndex holder) noexcept {
        NodeIndex index = holder != no_node ? scratch_[holder].first_absolute : viewport_absolute_;
        float left = 0.0F;
        float top = 0.0F;
        float width = viewport_.width;
        float height = viewport_.height;
        if (holder != no_node) {
            const LayoutBox& box = boxes_[holder];
            left = box.border.left;
            top = box.border.top;
            width = box.width - horizontal(box.border);
            height = box.height - vertical(box.border);
        }
        for (; index != no_node; index = scratch_[index].next_absolute) {
            layout_absolute(index, left, top, width, height);
        }
    }

    // Lays out one absolute box in the padding box of its holder: `left`
    // and `top` are the place of the padding box in the border box of the
    // holder.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void layout_absolute(NodeIndex index, float left, float top, float width,
                         float height) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        box.border = border_of(style);
        box.padding = padding_of(style, width);
        box.margin = margin_of(style, width);
        const float horizontal_edges = horizontal(box.border) + horizontal(box.padding);
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const bool fills_width =
            !style.inset[side_left].is_auto() && !style.inset[side_right].is_auto();
        // Without a height, two insets give the height (CSS 2, section
        // 10.6.4).
        const bool fills_height = !style.inset[side_top].is_auto() &&
                                  !style.inset[side_bottom].is_auto() &&
                                  !is_definite(style.height, height) &&
                                  !style.height.is_content_size() && !is_replaced(index);
        const float filled_height =
            fills_height
                ? std::max(absolute_space(style.inset[side_top], style.inset[side_bottom], height,
                                          vertical(box.margin), vertical_edges, style),
                           0.0F)
                : indefinite;
        const float content_width = used_width(
            index,
            WidthSpace{
                .width = width,
                .height = height,
                .available = absolute_space(style.inset[side_left], style.inset[side_right], width,
                                            horizontal(box.margin), horizontal_edges, style),
                .auto_width = fills_width ? AutoWidth::fill : AutoWidth::fit,
                .horizontal_edges = horizontal_edges,
                .vertical_edges = vertical_edges,
                // A box that fills its width gets its height from it.
                .filled_height = fills_width && style.width.is_auto() ? indefinite : filled_height,
            });
        box.width = content_width + horizontal_edges;
        const HeightSizes sizes = height_sizes(index, content_width, height);
        const SizeLimits limits = sizes.limits;
        float content_height = sizes.definite;
        if (content_height < 0.0F && fills_height) {
            content_height = limits.clamp(filled_height);
        }
        const ContentResult content = layout_content(index, content_width, content_height, limits);
        box.height =
            (content_height >= 0.0F ? content_height : limits.clamp(content.content_height)) +
            vertical_edges;
        share_free_space(style.inset[side_left], style.inset[side_right], style.margin[side_left],
                         style.margin[side_right], width, box.width, style, box.margin.left,
                         box.margin.right);
        share_free_space(style.inset[side_top], style.inset[side_bottom], style.margin[side_top],
                         style.margin[side_bottom], height, box.height, style, box.margin.top,
                         box.margin.bottom);
        Offset static_place = static_place_of(index);
        if (const NodeIndex parent = nodes_[index].parent;
            parent != no_node && is_flex_container(styles_[parent].display)) {
            const Offset offset = flex_static_offset(parent, index);
            static_place.x += offset.x;
            static_place.y += offset.y;
        } else if (parent != no_node && is_grid(parent)) {
            const Offset offset = grid_static_offset(parent, index);
            static_place.x += offset.x;
            static_place.y += offset.y;
        }
        box.x = left + place_between(style.inset[side_left], style.inset[side_right], width,
                                     box.margin.left, box.margin.right, box.width,
                                     static_place.x - left, style);
        box.y = top + place_between(style.inset[side_top], style.inset[side_bottom], height,
                                    box.margin.top, box.margin.bottom, box.height,
                                    static_place.y - top, style);
        scratch_[index].offset_node = scratch_[index].positioned_parent;
        scratch_[index].viewport_offset = scratch_[index].positioned_parent == no_node;
    }

    // The space for the content of an absolute box on one axis, in a holder
    // of `size`: the holder less the insets that are not auto and the edges
    // of the box.
    [[nodiscard]] static float absolute_space(const Length& start, const Length& end, float size,
                                              float margins, float edges,
                                              const Style& style) noexcept {
        return size - resolve(start, size, style) - resolve(end, size, style) - margins - edges;
    }

    // With both insets, auto margins take the free space (CSS Position 3,
    // section 5.1): equal margins, or start margin 0 when it is negative.
    static void share_free_space(const Length& start, const Length& end, const Length& margin_start,
                                 const Length& margin_end, float size, float box_size,
                                 const Style& style, float& used_start, float& used_end) noexcept {
        if (start.is_auto() || end.is_auto() ||
            (!margin_start.is_auto() && !margin_end.is_auto())) {
            return;
        }
        const float free = size - resolve(start, size, style) - resolve(end, size, style) -
                           box_size - used_start - used_end;
        if (margin_start.is_auto() && margin_end.is_auto()) {
            used_start = std::max(free * half, 0.0F);
            used_end = free - used_start;
        } else if (margin_start.is_auto()) {
            used_start = free;
        } else {
            used_end = free;
        }
    }

    // The place of the border box of an absolute box on one axis, from the
    // start of the padding box of its holder: from the start inset, else
    // from the end inset, else the static place (`static_offset`, the margin
    // corner in the flow).
    [[nodiscard]] static float place_between(const Length& start, const Length& end, float size,
                                             float margin_start, float margin_end, float box_size,
                                             float static_offset, const Style& style) noexcept {
        if (!start.is_auto()) {
            return resolve(start, size, style) + margin_start;
        }
        if (!end.is_auto()) {
            return size - resolve(end, size, style) - margin_end - box_size;
        }
        return static_offset + margin_start;
    }

    // The first node with a box, from `child` on in its parent.
    [[nodiscard]] NodeIndex next_box(NodeIndex child) const noexcept {
        while (child != no_node && (!boxes_[child].displayed || is_absolute(child))) {
            child = nodes_[child].next_sibling;
        }
        return child;
    }

    [[nodiscard]] NodeIndex first_box(NodeIndex parent) const noexcept {
        return next_box(nodes_[parent].first_child);
    }

    [[nodiscard]] NodeIndex following_box(NodeIndex child) const noexcept {
        return next_box(nodes_[child].next_sibling);
    }

    // The top-level elements are the blocks of a container of the size of
    // the viewport. Each one is the root of its own block formatting
    // context, as the root element of a browser.
    void layout_top_level() noexcept {
        float cursor = 0.0F;
        MarginStrut pending;
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            if (nodes_[index].parent != no_node || !boxes_[index].displayed) {
                continue;
            }
            // A top-level absolute box is in the viewport, with its static
            // place in the flow of the top-level boxes.
            if (is_absolute(index)) {
                scratch_[index].static_y = cursor + pending.size();
                continue;
            }
            const BlockResult result = layout_block_level(index, viewport_.width, viewport_.height);
            LayoutBox& box = boxes_[index];
            box.x = box.margin.left;
            MarginStrut before = pending;
            before.add(result.top);
            box.y = cursor + before.size();
            if (result.through) {
                pending = before;
                pending.add(result.bottom);
            } else {
                cursor = box.y + result.border_height;
                pending = result.bottom;
            }
        }
    }

    // Layout gives each box a place relative to the border box of its
    // parent. A parent comes before its children, so one pass in node order
    // adds the place of the parent.
    void to_viewport_coordinates() noexcept {
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            const NodeIndex offset = scratch_[index].offset_node;
            const NodeIndex parent = offset != no_node ? offset : nodes_[index].parent;
            if (!boxes_[index].displayed || scratch_[index].viewport_offset) {
                continue;
            }
            if (styles_[index].position == Positioning::relative) {
                move_relative(index);
            }
            if (parent == no_node) {
                continue;
            }
            boxes_[index].x += boxes_[parent].x;
            boxes_[index].y += boxes_[parent].y;
        }
    }

    // The glyphs and boxes on a line are relative to the container of the
    // run, not to the inline box around them: they move with each relative
    // inline box that they are in. The relative box itself moves in
    // to_viewport_coordinates().
    void move_relative_line_content() noexcept {
        if (content_ == nullptr) {
            return;
        }
        for (const InlineRun& run : content_->runs()) {
            if (boxes_[run.container].displayed) {
                move_run_content(run);
            }
        }
    }

    // move_relative_line_content() for one run: the offset of the relative
    // inline boxes that each item is in.
    void move_run_content(const InlineRun& run) noexcept {
        // The offset outside each open inline box, to give back at its end.
        std::array<Offset, max_layout_depth> outer{};
        std::size_t depth = 0;
        Offset current;
        for (const InlineItem& item : content_->items(run)) {
            if (item.kind == InlineItemKind::open) {
                move_box(item.node, current);
                if (depth < outer.size()) {
                    outer.at(depth++) = current;
                }
                if (styles_[item.node].position == Positioning::relative) {
                    const Offset own = relative_offset(item.node, run.container);
                    current.x += own.x;
                    current.y += own.y;
                }
            } else if (item.kind == InlineItemKind::close) {
                if (depth > 0) {
                    current = outer.at(--depth);
                }
            } else if (item.kind == InlineItemKind::atomic) {
                move_box(item.node, current);
            } else if (item.kind == InlineItemKind::text) {
                for (std::uint32_t glyph = 0; glyph < item.glyph_count; ++glyph) {
                    places_[item.first_glyph + glyph].x += current.x;
                    places_[item.first_glyph + glyph].y += current.y;
                }
            }
        }
    }

    // The box that the place of `index` is relative to.
    [[nodiscard]] NodeIndex offset_parent(NodeIndex index) const noexcept {
        if (scratch_[index].viewport_offset) {
            return no_node;
        }
        const NodeIndex offset = scratch_[index].offset_node;
        return offset != no_node ? offset : nodes_[index].parent;
    }

    // Finds the scroll size of each scroll container, keeps its offset in
    // that size, and moves the boxes and glyphs in it by the offset. Boxes
    // are in viewport coordinates with no scroll here.
    void scroll_content() noexcept {
        // A parent comes before its children, and the offset parent of a box
        // is one of its parents.
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            LayoutBox& box = boxes_[index];
            box.scroll.width = std::max(box.width - horizontal(box.border), 0.0F);
            box.scroll.height = std::max(box.height - vertical(box.border), 0.0F);
            const NodeIndex parent = offset_parent(index);
            if (!box.displayed || parent == no_node) {
                continue;
            }
            LayoutScratch& scratch = scratch_[index];
            if (is_scroll_container(parent)) {
                scratch.scroll_owner = parent;
                scratch.in_overflow = true;
            } else {
                scratch.scroll_owner = scratch_[parent].scroll_owner;
                scratch.in_overflow = scratch_[parent].in_overflow &&
                                      computed_overflow(styles_[parent]).x == Overflow::visible &&
                                      computed_overflow(styles_[parent]).y == Overflow::visible;
            }
        }
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            if (boxes_[index].displayed && scratch_[index].in_overflow) {
                add_overflow(scratch_[index].scroll_owner, index);
            }
        }
        add_line_overflow();
        add_grid_overflow();
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            LayoutBox& box = boxes_[index];
            if (!box.displayed || !is_scroll_container(index)) {
                box.scroll.x = 0.0F;
                box.scroll.y = 0.0F;
                continue;
            }
            const float client_width = box.width - horizontal(box.border);
            const float client_height = box.height - vertical(box.border);
            box.scroll.x = std::clamp(box.scroll.x, 0.0F, box.scroll.width - client_width);
            box.scroll.y = std::clamp(box.scroll.y, 0.0F, box.scroll.height - client_height);
        }
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            const NodeIndex parent = offset_parent(index);
            if (!boxes_[index].displayed || parent == no_node) {
                continue;
            }
            LayoutScratch& scratch = scratch_[index];
            scratch.scroll_shift_x = scratch_[parent].scroll_shift_x;
            scratch.scroll_shift_y = scratch_[parent].scroll_shift_y;
            if (is_scroll_container(parent)) {
                scratch.scroll_shift_x -= boxes_[parent].scroll.x;
                scratch.scroll_shift_y -= boxes_[parent].scroll.y;
            }
            boxes_[index].x += scratch.scroll_shift_x;
            boxes_[index].y += scratch.scroll_shift_y;
        }
        scroll_line_content();
    }

    // Adds the box of `index` to the scrollable overflow of `owner` (CSS
    // Overflow 3, section 2.2, as Chrome does it): its border box, and for a
    // child in the flow, its margin box at its place in the flow with the
    // end padding of the owner after it.
    void add_overflow(NodeIndex owner, NodeIndex index) noexcept {
        LayoutBox& area = boxes_[owner];
        const LayoutBox& box = boxes_[index];
        const float left = area.x + area.border.left;
        const float top = area.y + area.border.top;
        area.scroll.width = std::max(area.scroll.width, box.x + box.width - left);
        area.scroll.height = std::max(area.scroll.height, box.y + box.height - top);
        // The columns and rows of a grid count, and not the margins of its
        // items (see add_grid_overflow()).
        if (nodes_[index].parent != owner || is_absolute(index) || is_grid(owner) ||
            scratch_[index].offset_node != no_node) {
            return;
        }
        const float flow_right = box.x - scratch_[index].relative_x + box.width + box.margin.right;
        const float flow_bottom =
            box.y - scratch_[index].relative_y + box.height + box.margin.bottom;
        area.scroll.width = std::max(area.scroll.width, flow_right + area.padding.right - left);
        area.scroll.height = std::max(area.scroll.height, flow_bottom + area.padding.bottom - top);
    }

    // The columns and rows of a grid that scrolls add to its scroll size, with
    // its end padding, as in Chrome.
    void add_grid_overflow() noexcept {
        if (grids_ == nullptr) {
            return;
        }
        for (const Grid& grid : grids_->grids()) {
            LayoutBox& area = boxes_[grid.node];
            if (area.displayed && is_scroll_container(grid.node)) {
                area.scroll.width =
                    std::max(area.scroll.width, horizontal(area.padding) + grid.end_x);
                area.scroll.height =
                    std::max(area.scroll.height, vertical(area.padding) + grid.end_y);
            }
        }
    }

    // The lines of a run in a scroll container are in its flow: their glyphs
    // and their height add to its scroll size, with its end padding.
    void add_line_overflow() noexcept {
        if (content_ == nullptr) {
            return;
        }
        for (const InlineRun& run : content_->runs()) {
            const NodeIndex owner = run.container;
            if (!boxes_[owner].displayed || !is_scroll_container(owner)) {
                continue;
            }
            LayoutBox& area = boxes_[owner];
            const float content_height = scratch_[owner].layout_result.content_height;
            area.scroll.height = std::max(area.scroll.height,
                                          area.padding.top + content_height + area.padding.bottom);
            for (const InlineItem& item : content_->items(run)) {
                area.scroll.width =
                    std::max(area.scroll.width, line_item_right(area, item) + area.padding.right);
            }
        }
    }

    // The right side of an item of a line in a scroll container, from the
    // left of its padding box: the margin box of an atomic box, or the last
    // glyph of a text that does not hang at the end of a line.
    [[nodiscard]] float line_item_right(const LayoutBox& area,
                                        const InlineItem& item) const noexcept {
        if (item.kind == InlineItemKind::atomic) {
            const LayoutBox& box = boxes_[item.node];
            return box.x + box.width + box.margin.right - (area.x + area.border.left);
        }
        float right = 0.0F;
        if (item.kind == InlineItemKind::text) {
            const std::span<const InlineGlyph> glyphs = content_->glyphs(item);
            for (std::size_t glyph = 0; glyph < glyphs.size(); ++glyph) {
                if ((glyphs[glyph].flags & glyph_space) == 0) {
                    right = std::max(right, places_[item.first_glyph + glyph].x +
                                                glyphs[glyph].advance - area.border.left);
                }
            }
        }
        return right;
    }

    // Glyph places are relative to the box of the container of their run:
    // a scroll container moves the glyphs of its own runs.
    void scroll_line_content() noexcept {
        if (content_ == nullptr) {
            return;
        }
        for (const InlineRun& run : content_->runs()) {
            const ScrollArea& scroll = boxes_[run.container].scroll;
            if (scroll.x == 0.0F && scroll.y == 0.0F) {
                continue;
            }
            for (const InlineItem& item : content_->items(run)) {
                if (item.kind != InlineItemKind::text) {
                    continue;
                }
                for (std::uint32_t glyph = 0; glyph < item.glyph_count; ++glyph) {
                    places_[item.first_glyph + glyph].x -= scroll.x;
                    places_[item.first_glyph + glyph].y -= scroll.y;
                }
            }
        }
    }

    void move_box(NodeIndex index, Offset offset) noexcept {
        boxes_[index].x += offset.x;
        boxes_[index].y += offset.y;
    }

    // Moves a relative box by its insets (CSS 2, section 9.4.3). Its
    // children move with it.
    void move_relative(NodeIndex index) noexcept {
        NodeIndex holder = nodes_[index].parent;
        if (const NodeIndex offset = scratch_[index].offset_node; offset != no_node) {
            holder = offset;
        }
        const Offset offset = relative_offset(index, holder);
        scratch_[index].relative_x = offset.x;
        scratch_[index].relative_y = offset.y;
        move_box(index, offset);
    }

    // The offset of a relative box from its insets, in the content box of
    // `parent`, the box that holds it in the flow.
    [[nodiscard]] Offset relative_offset(NodeIndex index, NodeIndex parent) const noexcept {
        const Style& style = styles_[index];
        float width = viewport_.width;
        float height = viewport_.height;
        if (parent != no_node) {
            const LayoutBox& outer = boxes_[parent];
            width = outer.width - horizontal(outer.border) - horizontal(outer.padding);
            height = outer.height - vertical(outer.border) - vertical(outer.padding);
        }
        // A percentage of a height that depends on the content acts as auto.
        if (!has_definite_height(parent)) {
            height = indefinite;
        }
        const auto offset = [&style](const Length& start, const Length& end, float size) noexcept {
            if (!start.is_auto() && is_definite(start, size)) {
                return resolve(start, size, style);
            }
            return end.is_auto() || !is_definite(end, size) ? 0.0F : -resolve(end, size, style);
        };
        return Offset{
            .x = offset(style.inset[side_left], style.inset[side_right], width),
            .y = offset(style.inset[side_top], style.inset[side_bottom], height),
        };
    }

    // True when the height of the content box of `index` does not depend on
    // its content: a length, or a percentage of such a height. no_node is
    // the viewport.
    [[nodiscard]] bool has_definite_height(NodeIndex index) const noexcept {
        for (; index != no_node; index = nodes_[index].parent) {
            const Length& height = styles_[index].height;
            if (height.type == LengthType::pixels) {
                return true;
            }
            if (!height.has_percent()) {
                return false;
            }
        }
        return true;
    }

    // The run of a text node that is a flex item, or no_run.
    [[nodiscard]] std::uint32_t own_run(NodeIndex index) const noexcept {
        if (content_ == nullptr) {
            return no_run;
        }
        const std::uint32_t run = content_->run_at(index);
        return run != no_run && content_->runs()[run].container == index ? run : no_run;
    }

    // The run that starts at the child `child` of `container`, or no_run.
    [[nodiscard]] std::uint32_t run_from(NodeIndex container, NodeIndex child) const noexcept {
        if (content_ == nullptr) {
            return no_run;
        }
        const std::uint32_t run = content_->run_at(child);
        return run != no_run && content_->runs()[run].container == container ? run : no_run;
    }

    // True for a box that a line holds: an inline element, an inline-block,
    // an inline-flex, an inline-grid or a br. With no inline content, these act
    // as blocks.
    [[nodiscard]] bool is_inline_box(NodeIndex index) const noexcept {
        const Display display = styles_[index].display;
        return content_ != nullptr &&
               (display == Display::inline_level || is_atomic_inline(display));
    }

    // True for a replaced element with a natural size.
    [[nodiscard]] bool is_replaced(NodeIndex index) const noexcept {
        return index < replaced_.size() && replaced_[index].width > 0.0F &&
               replaced_[index].height > 0.0F;
    }

    // The aspect ratio of a box, which gives one of its content sizes from
    // the other one (CSS Sizing 4, section 5.1).
    struct BoxRatio {
        // The width at a height of 1, or 0 for a box with no ratio.
        float value = 0.0F;
        // The edges in the sizes of the ratio: 0 for a ratio of the content
        // box.
        float horizontal_edges = 0.0F;
        float vertical_edges = 0.0F;

        [[nodiscard]] bool exists() const noexcept { return value > 0.0F; }
        [[nodiscard]] float width_at(float content_height) const noexcept {
            return std::clamp(((content_height + vertical_edges) * value) - horizontal_edges, 0.0F,
                              max_length);
        }
        [[nodiscard]] float height_at(float content_width) const noexcept {
            return std::clamp(((content_width + horizontal_edges) / value) - vertical_edges, 0.0F,
                              max_length);
        }
    };

    // The ratio of aspect-ratio, or the natural ratio of a replaced element.
    // With auto, a ratio is for the content box, and the natural one comes
    // first. A ratio with a 0 acts as auto.
    [[nodiscard]] BoxRatio ratio_of(NodeIndex index, float horizontal_edges,
                                    float vertical_edges) const noexcept {
        const Style& style = styles_[index];
        const AspectRatio& ratio = style.aspect_ratio;
        const bool has_ratio = ratio.has_ratio && ratio.width > 0.0F && ratio.height > 0.0F;
        if (is_replaced(index) && (ratio.is_auto || !has_ratio)) {
            return BoxRatio{.value = replaced_[index].width / replaced_[index].height};
        }
        if (!has_ratio) {
            return BoxRatio{};
        }
        const bool border_box = !ratio.is_auto && style.box_sizing == BoxSizing::border_box;
        return BoxRatio{
            .value = ratio.width / ratio.height,
            .horizontal_edges = border_box ? horizontal_edges : 0.0F,
            .vertical_edges = border_box ? vertical_edges : 0.0F,
        };
    }

    // What an auto width does.
    enum class AutoWidth : std::uint8_t {
        // It fills the available space, also when the box has a ratio.
        stretch,
        // The same, but the min and max heights do not limit it through the
        // ratio: justify-self: stretch in a grid, as in Chrome.
        stretch_only,
        // It fills the available space, but a height with a ratio comes
        // first.
        fill,
        // It is the width of the content in the available space.
        fit,
    };

    // The space for the width of a box.
    struct WidthSpace {
        // The size of the containing block. A negative value is indefinite.
        float width = indefinite;
        float height = indefinite;
        // The space for the content box.
        float available = 0.0F;
        AutoWidth auto_width = AutoWidth::fill;
        // The borders and paddings of the box.
        float horizontal_edges = 0.0F;
        float vertical_edges = 0.0F;
        // The content height that a box has from its container and not from
        // its height property, or indefinite.
        float filled_height = indefinite;
        // True when filled_height is the height of a cell of a grid with
        // align-self: normal. Then the content does not make the width from
        // the ratio larger, as in Chrome.
        bool fills_cell = false;
    };

    // The width of the content for min-content, max-content or fit-content,
    // where fit-content also stands for auto. `ratio_width` is the width
    // that a height gives, or indefinite.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float content_width_for(NodeIndex index, LengthType type, float available,
                            float ratio_width) noexcept {
        if (ratio_width >= 0.0F) {
            return ratio_width;
        }
        if (type == LengthType::min_content) {
            return intrinsic_width(index, false);
        }
        const float widest = intrinsic_width(index, true);
        return type == LengthType::max_content
                   ? widest
                   : std::min(widest, std::max(intrinsic_width(index, false), available));
    }

    // The width that the height of a box gives through its ratio, or
    // indefinite: the height of its property, or the one that it fills.
    [[nodiscard]] static float width_from_height(const Style& style, const BoxRatio& ratio,
                                                 const WidthSpace& space) noexcept {
        float height = space.filled_height;
        if (height < 0.0F && is_definite(style.height, space.height)) {
            height = specified_content(style.height, space.height, space.vertical_edges, style);
        }
        if (!ratio.exists() || height < 0.0F) {
            return indefinite;
        }
        return ratio.width_at(
            limits_of(style.min_height, style.max_height, space.height, space.vertical_edges, style)
                .clamp(height));
    }

    // The limits of the content width of a box from its min and max widths.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    SizeLimits width_limits(NodeIndex index, const WidthSpace& space, float ratio_width) noexcept {
        const Style& style = styles_[index];
        set_content_repeats(index, space);
        SizeLimits limits =
            limits_of(style.min_width, style.max_width, space.width, space.horizontal_edges, style);
        if (style.max_width.is_content_size()) {
            limits.max =
                content_width_for(index, style.max_width.type, space.available, ratio_width);
        }
        if (style.min_width.is_content_size()) {
            limits.min =
                content_width_for(index, style.min_width.type, space.available, ratio_width);
        }
        return limits;
    }

    // The limits of a content width that does not come from the width
    // property: `limits`, and the min and max heights through the ratio of
    // the box (CSS Sizing 4, section 5.1).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    SizeLimits ratio_limits(NodeIndex index, const WidthSpace& space, const BoxRatio& ratio,
                            float ratio_width, SizeLimits limits) noexcept {
        const Style& style = styles_[index];
        if (!ratio.exists()) {
            return limits;
        }
        // The content makes a width from the ratio larger, unless it
        // scrolls.
        if (ratio_width >= 0.0F && style.min_width.is_auto() && !is_replaced(index) &&
            !is_scroll_container(index) && !(space.fills_cell && style.height.is_auto())) {
            limits.min = std::min(intrinsic_width(index, false), limits.max);
        }
        const SizeLimits heights = limits_of(style.min_height, style.max_height, space.height,
                                             space.vertical_edges, style);
        limits.min = std::max(limits.min, std::min(ratio.width_at(heights.min), limits.max));
        if (heights.max < no_limit) {
            limits.max = std::min(limits.max, ratio.width_at(heights.max));
        }
        return limits;
    }

    // The content width of a box inside its min and max widths.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float used_width(NodeIndex index, const WidthSpace& space) noexcept {
        const Style& style = styles_[index];
        const BoxRatio ratio = ratio_of(index, space.horizontal_edges, space.vertical_edges);
        const bool only_stretches =
            style.width.is_auto() && space.auto_width == AutoWidth::stretch_only;
        const bool stretches =
            only_stretches || (style.width.is_auto() && space.auto_width == AutoWidth::stretch);
        const float ratio_width = stretches ? indefinite : width_from_height(style, ratio, space);
        const SizeLimits limits = width_limits(index, space, ratio_width);
        if (is_definite(style.width, space.width)) {
            return std::max(limits.clamp(specified_content(style.width, space.width,
                                                           space.horizontal_edges, style)),
                            0.0F);
        }
        // A block fills the available space, but not an image, or a box whose
        // height gives its width.
        const bool fills =
            stretches || (space.auto_width == AutoWidth::fill && !style.width.is_content_size() &&
                          ratio_width < 0.0F && !is_replaced(index));
        const LengthType type =
            style.width.is_content_size() ? style.width.type : LengthType::fit_content;
        const float content =
            fills ? space.available : content_width_for(index, type, space.available, ratio_width);
        if (only_stretches) {
            return std::max(limits.clamp(content), 0.0F);
        }
        return std::max(ratio_limits(index, space, ratio, ratio_width, limits).clamp(content),
                        0.0F);
    }

    // The sizes of a box on the vertical axis at its content width.
    struct HeightSizes {
        // The limits of the content height.
        SizeLimits limits;
        // The content height inside the limits from the height property or
        // the ratio of the box, or indefinite.
        float definite;
    };

    // The height of the content of a box with the content height `height`. In
    // a row of flex items with a single line, the stretched items have the
    // height of the container (CSS Flexbox 1, section 9.4), so their content
    // does not count, as in Chrome.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float content_height_in(NodeIndex index, float content_width, float height) noexcept {
        const Style& style = styles_[index];
        if (height >= 0.0F && is_flex_container(style.display) && is_row(style.flex_direction) &&
            style.flex_wrap == FlexWrap::nowrap && first_box(index) != no_node) {
            return std::max(height, measure_content(index, content_width).fixed_height);
        }
        // The rows of a grid fill the height.
        if (height >= 0.0F && is_grid(index)) {
            return layout_content(index, content_width, height,
                                  SizeLimits{.min = 0.0F, .max = no_limit}, Pass::measure)
                .fixed_height;
        }
        return content_height_at(index, content_width);
    }

    // The content height of a box for min-content, max-content and
    // fit-content: the height of its ratio, else of its content.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float natural_height(NodeIndex index, float content_width, float height) noexcept {
        const LayoutBox& box = boxes_[index];
        const BoxRatio ratio = ratio_of(index, horizontal(box.border) + horizontal(box.padding),
                                        vertical(box.border) + vertical(box.padding));
        return ratio.exists() ? ratio.height_at(content_width)
                              : content_height_in(index, content_width, height);
    }

    // The content height that a box gets from its container, for
    // height_limits(): the content height of a grid depends on it, as its rows
    // can fill it.
    [[nodiscard]] float grid_height(NodeIndex index, float height) const noexcept {
        return is_grid(index) ? height : indefinite;
    }

    // The limits of the content height of a box from its min and max
    // heights. `height` is its content height, or indefinite.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    SizeLimits height_limits(NodeIndex index, float content_width, float containing_height,
                             float height) noexcept {
        const Style& style = styles_[index];
        const LayoutBox& box = boxes_[index];
        SizeLimits limits = limits_of(style.min_height, style.max_height, containing_height,
                                      vertical(box.border) + vertical(box.padding), style);
        if (style.min_height.is_content_size()) {
            limits.min = natural_height(index, content_width, height);
        }
        if (style.max_height.is_content_size()) {
            limits.max = natural_height(index, content_width, height);
        }
        return limits;
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    HeightSizes height_sizes(NodeIndex index, float content_width,
                             float containing_height) noexcept {
        const Style& style = styles_[index];
        const LayoutBox& box = boxes_[index];
        const float edges = vertical(box.border) + vertical(box.padding);
        const bool has_height = is_definite(style.height, containing_height);
        const BoxRatio ratio =
            ratio_of(index, horizontal(box.border) + horizontal(box.padding), edges);
        float height = indefinite;
        if (has_height) {
            height = specified_content(style.height, containing_height, edges, style);
        } else if (ratio.exists()) {
            height = ratio.height_at(content_width);
        }
        HeightSizes sizes{
            .limits = height_limits(index, content_width, containing_height, height),
            .definite = indefinite,
        };
        if (height < 0.0F) {
            return sizes;
        }
        // The content makes a height from the ratio larger, unless it
        // scrolls.
        if (!has_height && style.min_height.is_auto() && !is_replaced(index) &&
            !is_scroll_container(index)) {
            sizes.limits.min =
                std::min(content_height_in(index, content_width, height), sizes.limits.max);
        }
        sizes.definite = sizes.limits.clamp(height);
        return sizes;
    }

    [[nodiscard]] static Edges border_of(const Style& style) noexcept {
        return Edges{
            .top = style.border_width(side_top),
            .right = style.border_width(side_right),
            .bottom = style.border_width(side_bottom),
            .left = style.border_width(side_left),
        };
    }

    // Percentages of paddings and margins are parts of the width of the
    // containing block, also for the top and the bottom.
    // A calc() can resolve below 0: a padding is 0 then, as in a browser.
    [[nodiscard]] static Edges padding_of(const Style& style, float containing_width) noexcept {
        const auto padding = [&](std::size_t side) noexcept {
            return std::max(resolve(style.padding.at(side), containing_width, style), 0.0F);
        };
        return Edges{
            .top = padding(side_top),
            .right = padding(side_right),
            .bottom = padding(side_bottom),
            .left = padding(side_left),
        };
    }

    // An auto margin is 0 here.
    [[nodiscard]] static Edges margin_of(const Style& style, float containing_width) noexcept {
        return Edges{
            .top = resolve(style.margin[side_top], containing_width, style),
            .right = resolve(style.margin[side_right], containing_width, style),
            .bottom = resolve(style.margin[side_bottom], containing_width, style),
            .left = resolve(style.margin[side_left], containing_width, style),
        };
    }

    // The limits of a content size from min and max sizes, which give a
    // border box size for box-sizing: border-box. A min size of auto is 0
    // here. In a min size, a percentage of an indefinite basis counts as 0;
    // a max size with such a percentage has no limit.
    [[nodiscard]] static SizeLimits limits_of(const Length& min_size, const Length& max_size,
                                              float basis, float edges,
                                              const Style& style) noexcept {
        const float to_content = style.box_sizing == BoxSizing::border_box ? edges : 0.0F;
        SizeLimits limits{.min = 0.0F, .max = no_limit};
        if (is_definite(max_size, basis)) {
            limits.max = std::max(resolve(max_size, basis, style) - to_content, 0.0F);
        }
        if (min_size.type == LengthType::pixels || min_size.has_percent()) {
            limits.min = std::max(resolve(min_size, basis, style) - to_content, 0.0F);
        }
        return limits;
    }

    // The content size from a width or height that has a value.
    [[nodiscard]] static float specified_content(const Length& size, float basis, float edges,
                                                 const Style& style) noexcept {
        const float value = resolve(size, basis, style);
        return std::max(style.box_sizing == BoxSizing::border_box ? value - edges : value, 0.0F);
    }

    // True for a button that lays out its content in block flow: it puts the
    // content in the middle of its height. A button that is a flex or a grid
    // container places its items as its style tells.
    [[nodiscard]] bool is_button_block(NodeIndex index) const noexcept {
        return nodes_[index].kind == NodeKind::element && nodes_[index].name_or_text == "button" &&
               !is_item_container(styles_[index].display);
    }

    // True when the box is the root of a block formatting context, so that
    // its margins do not collapse with the margins of its children.
    [[nodiscard]] bool is_formatting_root(NodeIndex index) const noexcept {
        const NodeIndex parent = nodes_[index].parent;
        return parent == no_node || is_item_container(styles_[parent].display) ||
               is_item_container(styles_[index].display) ||
               styles_[index].display == Display::inline_block || is_scroll_container(index) ||
               is_absolute(index) || is_button_block(index);
    }

    [[nodiscard]] bool is_scroll_container(NodeIndex index) const noexcept {
        return ui::is_scroll_container(nodes_[index], styles_[index]);
    }

    // Sets the width and the horizontal margins of a block in block flow
    // (CSS 2, section 10.3.3). Gives the content width.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float block_width(NodeIndex index, float containing_width, float containing_height) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const bool auto_left = style.margin[side_left].is_auto();
        const bool auto_right = style.margin[side_right].is_auto();
        const float content =
            used_width(index, WidthSpace{
                                  .width = containing_width,
                                  .height = containing_height,
                                  .available = containing_width - horizontal(box.margin) - edges,
                                  .auto_width = AutoWidth::fill,
                                  .horizontal_edges = edges,
                                  .vertical_edges = vertical(box.border) + vertical(box.padding),
                              });
        if (auto_left || auto_right) {
            const float free = containing_width - content - edges - horizontal(box.margin);
            if (free > 0.0F) {
                if (auto_left && auto_right) {
                    box.margin.left = free * half;
                    box.margin.right = free * half;
                } else if (auto_left) {
                    box.margin.left = free;
                } else {
                    box.margin.right = free;
                }
            }
        }
        box.width = content + edges;
        return content;
    }

    // The sizes of a block-level box before the layout of its content.
    struct BlockSizes {
        float content_width;
        float vertical_edges;
        SizeLimits limits;
        bool has_height;
        float definite_height;
    };

    // Sets the edges of a block-level box and gives its sizes. A function of
    // its own, so that its temporaries are not on the stack of the
    // recursive layout_block_level() (a debug build keeps them there).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    BlockSizes block_sizes(NodeIndex index, float containing_width,
                           float containing_height) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        box.border = border_of(style);
        box.padding = padding_of(style, containing_width);
        box.margin = margin_of(style, containing_width);
        const float content_width = block_width(index, containing_width, containing_height);
        const HeightSizes heights = height_sizes(index, content_width, containing_height);
        return BlockSizes{
            .content_width = content_width,
            .vertical_edges = vertical(box.border) + vertical(box.padding),
            .limits = heights.limits,
            .has_height = heights.definite >= 0.0F,
            .definite_height = heights.definite,
        };
    }

    // Lays out a block-level box in block flow: its size, its edges and its
    // content. The parent gives it its place.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    BlockResult layout_block_level(NodeIndex index, float containing_width,
                                   float containing_height) noexcept {
        LayoutBox& box = boxes_[index];
        const BlockSizes sizes = block_sizes(index, containing_width, containing_height);
        const float vertical_edges = sizes.vertical_edges;
        const SizeLimits limits = sizes.limits;
        const bool has_height = sizes.has_height;
        const float definite_height = sizes.definite_height;

        const ContentResult content =
            layout_content(index, sizes.content_width, definite_height, limits);
        const bool root = is_formatting_root(index);
        const bool collapse_top = !root && box.border.top == 0.0F && box.padding.top == 0.0F;
        const bool collapse_bottom =
            !root && !has_height && box.border.bottom == 0.0F && box.padding.bottom == 0.0F;

        float content_height = definite_height;
        bool bottom_collapses = false;
        if (!has_height) {
            // The margins of the last children stay inside the box when they
            // do not collapse with its bottom margin.
            bottom_collapses = collapse_bottom;
            content_height = limits.clamp(content.content_height +
                                          (bottom_collapses ? 0.0F : content.bottom.size()));
            // A min or max height that changes the height keeps them inside
            // too.
            if (bottom_collapses && content_height != content.content_height) {
                bottom_collapses = false;
                content_height = limits.clamp(content.content_height + content.bottom.size());
            }
        }
        box.height = content_height + vertical_edges;

        BlockResult result{
            .border_height = box.height,
            .top = content.top,
            .bottom = strut_of(box.margin.bottom),
            .through = false,
        };
        if (bottom_collapses) {
            result.bottom.add(content.bottom);
        }
        // A box with an auto height or a height of zero, no content and no
        // edges collapses its margins through it (CSS 2, section 8.3.1). As
        // in Chrome, a height that min and max sizes make zero counts.
        const bool zero_height =
            bottom_collapses || (has_height && definite_height == 0.0F &&
                                 box.border.bottom == 0.0F && box.padding.bottom == 0.0F && !root);
        result.through =
            collapse_top && zero_height && !content.has_content && content_height == 0.0F;
        return result;
    }

    [[nodiscard]] static MarginStrut strut_of(float margin) noexcept {
        MarginStrut strut;
        strut.add(margin);
        return strut;
    }

    // What a caller needs from a layout of content.
    enum class Pass : std::uint8_t {
        // Only the size: an earlier result for the same input is enough.
        measure,
        // The size and the boxes of the children.
        final_layout,
    };

    // Lays out the content of a box whose edges are known: block flow or
    // flex layout. `content_height` is the definite content height, or
    // indefinite. `limits` limit an auto content height. The scratch keeps
    // the results, so that the same input again does no work. Then each box
    // gets a full layout at most a few times more than its parent, and
    // nested flex containers do not take exponential time.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    ContentResult layout_content(NodeIndex index, float content_width, float content_height,
                                 SizeLimits limits, Pass pass = Pass::final_layout) noexcept {
        const LayoutScratch& scratch = scratch_[index];
        const LayoutBox& box = boxes_[index];
        const ContentInput input{
            .content_width = content_width,
            .content_height = content_height,
            .min_height = limits.min,
            .max_height = limits.max,
            .margin_top = box.margin.top,
            .border = box.border,
            .padding = box.padding,
        };
        if (scratch.has_layout && same_input(scratch.layout_input, input)) {
            return scratch.layout_result;
        }
        if (pass == Pass::measure) {
            for (std::size_t entry = 0; entry < scratch.measure_count; ++entry) {
                if (same_input(scratch.measure_inputs.at(entry), input)) {
                    return scratch.measure_results.at(entry);
                }
            }
        }
        ContentResult result{};
        if (is_replaced(index)) {
            // An auto height keeps the aspect ratio of the image.
            const ReplacedSize size = replaced_[index];
            result.content_height =
                content_height >= 0.0F ? content_height : content_width * size.height / size.width;
            result.top = strut_of(box.margin.top);
            result.has_content = true;
        } else if (is_flex_container(styles_[index].display)) {
            result.content_height =
                layout_flex(index, content_width, content_height, limits, result.fixed_height);
            result.top = strut_of(box.margin.top);
            result.has_content = true;
            set_flex_baselines(index, result);
        } else if (is_grid(index)) {
            result.content_height = layout_grid(index, content_width, content_height, limits, pass,
                                                result.fixed_height);
            result.top = strut_of(box.margin.top);
            result.has_content = true;
            // A measure does not place the items, so it has no baseline.
            if (pass == Pass::final_layout) {
                set_grid_baselines(index, result);
            }
        } else {
            const bool root = is_formatting_root(index);
            const bool collapse_top = !root && box.border.top == 0.0F && box.padding.top == 0.0F;
            result = layout_block_children(index, content_width, content_height, collapse_top);
            // The root of a formatting context, such as a flex item, keeps
            // the bottom margins of its last children inside.
            if (root) {
                result.content_height += result.bottom.size();
                result.bottom = MarginStrut();
            }
        }
        if (is_button_block(index)) {
            center_button_content(index,
                                  content_height >= 0.0F ? content_height
                                                         : limits.clamp(result.content_height),
                                  result);
        }
        // A form control has the height and the baseline of its look,
        // whatever its content.
        if (const IntrinsicSize intrinsic = intrinsic_of(index); intrinsic.width >= 0.0F) {
            result.content_height = intrinsic.height;
            result.first_baseline = box.border.top + box.padding.top + intrinsic.baseline;
            result.last_baseline = result.first_baseline;
            result.has_content = true;
        }
        // The layout of the children changes only their own entries, so the
        // reference is still valid.
        LayoutScratch& saved = scratch_[index];
        // A measure of a grid does not place its items.
        saved.has_layout = pass == Pass::final_layout || !is_grid(index);
        saved.layout_input = input;
        saved.layout_result = result;
        saved.measure_inputs.at(saved.next_measure) = input;
        saved.measure_results.at(saved.next_measure) = result;
        saved.next_measure =
            static_cast<std::uint8_t>((saved.next_measure + 1U) % saved.measure_inputs.size());
        saved.measure_count = static_cast<std::uint8_t>(
            std::min<std::size_t>(saved.measure_count + 1U, saved.measure_inputs.size()));
        return result;
    }

    // Moves the content of a button to the middle of its content box, with the
    // height `height`, when the box is higher than the content, as Chrome
    // does. Content that is higher than the box stays at the top. The boxes
    // and glyphs of the last layout of the content are relative to the
    // button, so only they move, and not the boxes in them.
    void center_button_content(NodeIndex button, float height, ContentResult& result) noexcept {
        // Negative margins can give the content a height below 0.
        const float offset = (height - std::max(result.content_height, 0.0F)) * half;
        if (offset <= 0.0F) {
            return;
        }
        for (NodeIndex child = nodes_[button].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (const std::uint32_t run = run_from(button, child); run != no_run) {
                move_run_down(content_->runs()[run], offset);
            }
            if (!boxes_[child].displayed) {
                continue;
            }
            if (is_absolute(child)) {
                scratch_[child].static_y += offset;
            } else if (!is_inline_box(child)) {
                boxes_[child].y += offset;
            }
        }
        if (result.first_baseline != no_baseline) {
            result.first_baseline += offset;
            result.last_baseline += offset;
        }
    }

    // Moves the boxes and the glyphs on the lines of a run down by `offset`.
    void move_run_down(const InlineRun& run, float offset) noexcept {
        for (const InlineItem& item : content_->items(run)) {
            switch (item.kind) {
            case InlineItemKind::open:
            case InlineItemKind::atomic:
            case InlineItemKind::line_break:
                boxes_[item.node].y += offset;
                break;
            case InlineItemKind::text:
                for (std::uint32_t glyph = 0; glyph < item.glyph_count; ++glyph) {
                    places_[item.first_glyph + glyph].y += offset;
                }
                break;
            case InlineItemKind::close:
                break;
            }
        }
    }

    // Lays out the children of a block container in block flow, and
    // collapses their margins. `content_height` is the definite content
    // height of the container, or indefinite. When `collapse_top` is true,
    // the margins at the top of the children collapse with the top margin
    // of the container. The bottom margins of the last children are in the
    // result; the caller adds them to the content height when they do not
    // collapse with the bottom margin of the container.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    ContentResult layout_block_children(NodeIndex index, float content_width, float content_height,
                                        bool collapse_top) noexcept {
        const LayoutBox& container = boxes_[index];
        const float offset_x = container.border.left + container.padding.left;
        const float offset_y = container.border.top + container.padding.top;
        ContentResult result{
            .content_height = 0.0F,
            .first_baseline = no_baseline,
            .last_baseline = no_baseline,
            .top = strut_of(container.margin.top),
            .bottom = MarginStrut(),
            .has_content = false,
        };
        // A text node that is a flex item holds only its own run.
        if (nodes_[index].kind == NodeKind::text) {
            const RunResult run =
                layout_run(own_run(index), content_width, content_height, offset_x, offset_y);
            result.content_height = run.height;
            result.has_content = run.has_lines;
            result.first_baseline = run.first_baseline;
            result.last_baseline = run.last_baseline;
            return result;
        }
        Flow flow{
            .cursor = 0.0F,
            .pending = MarginStrut(),
            .offset_x = offset_x,
            .offset_y = offset_y,
            .collapse_top = collapse_top,
        };
        for (NodeIndex child = nodes_[index].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (const std::uint32_t run = run_from(index, child); run != no_run) {
                child = place_run(run, child, content_width, content_height, flow, result);
                continue;
            }
            if (!boxes_[child].displayed || is_inline_box(child)) {
                continue;
            }
            if (is_absolute(child)) {
                scratch_[child].static_x = offset_x;
                scratch_[child].static_y = offset_y + flow_top(flow, result);
                continue;
            }
            place_block_child(child, content_width, content_height, flow, result);
        }
        result.content_height = flow.cursor;
        result.bottom = flow.pending;
        return result;
    }

    // The state of block flow in a container.
    struct Flow {
        // The bottom of the last box with content, and the margins after it.
        float cursor = 0.0F;
        MarginStrut pending;
        // The top left corner of the content box in the border box.
        float offset_x = 0.0F;
        float offset_y = 0.0F;
        // True when the margins at the top of the children collapse with the
        // top margin of the container.
        bool collapse_top = false;
    };

    // The top of the next box in the flow, in the content box.
    [[nodiscard]] static float flow_top(const Flow& flow, const ContentResult& result) noexcept {
        return result.has_content || !flow.collapse_top ? flow.cursor + flow.pending.size() : 0.0F;
    }

    // Lays out the lines of a run that starts at `child`, as an anonymous
    // block box: margins do not collapse through it, and it has none of its
    // own. Gives the last node of the run.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    NodeIndex place_run(std::uint32_t run, NodeIndex child, float content_width,
                        float content_height, Flow& flow, ContentResult& result) noexcept {
        const float top = flow_top(flow, result);
        const RunResult lines =
            layout_run(run, content_width, content_height, flow.offset_x, flow.offset_y + top);
        const bool has_lines = add_lines(lines, result);
        if (has_lines) {
            flow.cursor = top + lines.height;
            flow.pending = MarginStrut();
        }
        // An absolute box between the nodes of a run is not on its lines: its
        // static place is after them, as a block.
        const NodeIndex last = content_->runs()[run].last_node;
        for (; child != last; child = nodes_[child].next_sibling) {
            if (boxes_[child].displayed && is_absolute(child)) {
                scratch_[child].static_x = flow.offset_x;
                scratch_[child].static_y = flow.offset_y + (has_lines ? flow.cursor : top);
            }
        }
        return last;
    }

    // Lays out a block-level child of a container in block flow, and
    // collapses its margins.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void place_block_child(NodeIndex child, float content_width, float content_height, Flow& flow,
                           ContentResult& result) noexcept {
        const BlockResult block = layout_block_level(child, content_width, content_height);
        LayoutBox& box = boxes_[child];
        box.x = flow.offset_x + box.margin.left;
        float top = 0.0F;
        if (!result.has_content && flow.collapse_top) {
            // The margins go through the top of the container.
            result.top.add(block.top);
            if (block.through) {
                result.top.add(block.bottom);
            } else {
                result.has_content = true;
                flow.cursor = block.border_height;
                flow.pending = block.bottom;
            }
        } else {
            MarginStrut before = flow.pending;
            before.add(block.top);
            top = flow.cursor + before.size();
            if (block.through) {
                flow.pending = before;
                flow.pending.add(block.bottom);
            } else {
                result.has_content = true;
                flow.cursor = top + block.border_height;
                flow.pending = block.bottom;
            }
        }
        box.y = flow.offset_y + top;
        const ContentResult& inner = scratch_[child].layout_result;
        if (inner.first_baseline != no_baseline) {
            if (result.first_baseline == no_baseline) {
                result.first_baseline = box.y + inner.first_baseline;
            }
            // Chrome uses the first baseline of a flex or grid container here
            // too.
            result.last_baseline = box.y + (is_item_container(styles_[child].display)
                                                ? inner_baseline(child, inner.first_baseline)
                                                : inner.last_baseline);
        }
    }

    // The result of the layout of a run, in px of the border box of its
    // container.
    struct RunResult {
        float height = 0.0F;
        float first_baseline = no_baseline;
        float last_baseline = no_baseline;
        bool has_lines = false;
    };

    // Adds the baselines of a run to the result of its container. Gives
    // false for a run with no line.
    static bool add_lines(const RunResult& lines, ContentResult& result) noexcept {
        if (!lines.has_lines) {
            return false;
        }
        if (result.first_baseline == no_baseline) {
            result.first_baseline = lines.first_baseline;
        }
        result.last_baseline = lines.last_baseline;
        result.has_content = true;
        return true;
    }

    // One unit of the content of a run, as the line layout steps over it: a
    // glyph of a text item, or one other item.
    struct Cursor {
        std::uint32_t item;
        std::uint32_t glyph;

        bool operator==(const Cursor&) const = default;
    };

    [[nodiscard]] const InlineItem& item_at(std::uint32_t item) const noexcept {
        return content_->items()[item];
    }

    // The width that a unit adds to a line.
    [[nodiscard]] float unit_width(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        switch (item.kind) {
        case InlineItemKind::text:
            return content_->glyphs()[item.first_glyph + unit.glyph].advance;
        case InlineItemKind::open: {
            const LayoutBox& box = boxes_[item.node];
            return box.margin.left + box.border.left + box.padding.left;
        }
        case InlineItemKind::close: {
            const LayoutBox& box = boxes_[item.node];
            return box.margin.right + box.border.right + box.padding.right;
        }
        case InlineItemKind::atomic: {
            const LayoutBox& box = boxes_[item.node];
            return box.margin.left + box.width + box.margin.right;
        }
        case InlineItemKind::line_break:
            return 0.0F;
        }
        return 0.0F;
    }

    // The width of a unit that starts `position` px after the start of its
    // line: a tab goes to the next tab stop, or to the one after it when the
    // next one is closer than half a space (CSS Text 3, section 4.2).
    [[nodiscard]] float unit_width_at(Cursor unit, float position) const noexcept {
        const InlineItem& item = item_at(unit.item);
        if (item.kind != InlineItemKind::text) {
            return unit_width(unit);
        }
        const InlineGlyph& glyph = content_->glyphs()[item.first_glyph + unit.glyph];
        if ((glyph.flags & glyph_tab) == 0 || glyph.advance <= 0.0F) {
            return glyph.advance;
        }
        const float stops = floor_pixels(position / glyph.advance) + 1.0F;
        float width = (stops * glyph.advance) - position;
        if (width < glyph.advance / tab_size_spaces * half) {
            width += glyph.advance;
        }
        return width;
    }

    // The flags of a unit: a glyph has its own; an atomic box has soft wrap
    // opportunities on both sides when its line can wrap.
    [[nodiscard]] std::uint8_t unit_flags(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        if (item.kind == InlineItemKind::text) {
            const std::uint8_t flags = content_->glyphs()[item.first_glyph + unit.glyph].flags;
            return item.wraps
                       ? flags
                       : static_cast<std::uint8_t>(flags & ~std::uint32_t{glyph_break_after});
        }
        return 0;
    }

    // A space that hangs at the end of a line or that collapses at its start:
    // a space glyph of text that wraps.
    [[nodiscard]] bool is_hanging_space(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        return item.kind == InlineItemKind::text && item.wraps &&
               (content_->glyphs()[item.first_glyph + unit.glyph].flags & glyph_space) != 0;
    }

    // How a unit counts at the end of a line.
    enum class LineEnd : std::uint8_t {
        // Text or an atomic box: the spaces before it do not hang.
        solid,
        // A space that hangs.
        hanging,
        // The edge of a box. At the end of a line, it goes after the last
        // solid unit, and the spaces before it hang, as in Chrome.
        edge,
    };

    [[nodiscard]] LineEnd line_end_of(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        if (item.kind == InlineItemKind::open || item.kind == InlineItemKind::close) {
            return LineEnd::edge;
        }
        return is_hanging_space(unit) ? LineEnd::hanging : LineEnd::solid;
    }

    // A space that collapses at the start of a line.
    [[nodiscard]] bool is_collapsible_space(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        return item.kind == InlineItemKind::text &&
               (content_->glyphs()[item.first_glyph + unit.glyph].flags & glyph_collapsible) != 0;
    }

    // True when a soft wrap opportunity comes before an atomic unit.
    [[nodiscard]] bool breaks_before(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        return item.kind == InlineItemKind::atomic && item.wraps;
    }

    [[nodiscard]] Cursor next(Cursor unit) const noexcept {
        const InlineItem& item = item_at(unit.item);
        if (item.kind == InlineItemKind::text && unit.glyph + 1 < item.glyph_count) {
            return Cursor{.item = unit.item, .glyph = unit.glyph + 1};
        }
        return Cursor{.item = unit.item + 1, .glyph = 0};
    }

    // The first unit at or after `unit` that exists: text items with no glyphs
    // have no units.
    [[nodiscard]] Cursor skip_empty(Cursor unit, std::uint32_t end) const noexcept {
        while (unit.item < end && item_at(unit.item).kind == InlineItemKind::text &&
               unit.glyph >= item_at(unit.item).glyph_count) {
            unit = Cursor{.item = unit.item + 1, .glyph = 0};
        }
        return unit;
    }

    // The ascent and descent of a box with the font metrics `metrics` and
    // the line-height of `style`, with its half-leading (CSS 2, section
    // 10.8.1). As in Chrome, the top gets the smaller half in whole px.
    [[nodiscard]] static LineMetrics leading(float ascent, float descent, float line_gap,
                                             const Style& style) noexcept {
        float height = ascent + descent + line_gap;
        if (style.line_height.type != LineHeightType::normal) {
            height = line_height_pixels(style);
        }
        const float top = floor_pixels((height - (ascent + descent)) * half);
        return LineMetrics{.ascent = ascent + top, .descent = height - (ascent + top)};
    }

    // The line metrics of the inline box of an element on a line, with the
    // fonts of its text item when it has one.
    [[nodiscard]] LineMetrics box_metrics(NodeIndex element,
                                          const InlineItem* text) const noexcept {
        const FontBoxMetrics metrics = content_->metrics(element);
        float ascent = metrics.ascent;
        float descent = metrics.descent;
        // With line-height: normal, fallback fonts can make the box taller.
        if (text != nullptr && styles_[element].line_height.type == LineHeightType::normal) {
            ascent = std::max(ascent, text->ascent);
            descent = std::max(descent, text->descent);
        }
        return leading(ascent, descent, metrics.line_gap, styles_[element]);
    }

    // The baseline of an inline-block from the top of its border box: the
    // last line in it, else the bottom margin edge (CSS 2, section 10.8.1).
    // An inline-flex and an inline-grid have their first baseline (CSS Flexbox 1,
    // section 8.5, and CSS Grid 1, section 10.6). A button acts as in Chrome:
    // with no line, its baseline is the bottom of its content box, and when it
    // scrolls, it keeps the baseline of its last line, inside its border box.
    [[nodiscard]] float atomic_baseline(NodeIndex atomic) const noexcept {
        const LayoutBox& box = boxes_[atomic];
        const ContentResult& inner = scratch_[atomic].layout_result;
        if (is_item_container(styles_[atomic].display)) {
            return inner.first_baseline != no_baseline
                       ? inner_baseline(atomic, inner.first_baseline)
                       : box.height + box.margin.bottom;
        }
        if (is_button_block(atomic)) {
            if (inner.last_baseline == no_baseline) {
                return box.height - box.border.bottom - box.padding.bottom;
            }
            return is_scroll_container(atomic) ? std::clamp(inner.last_baseline, 0.0F, box.height)
                                               : inner.last_baseline;
        }
        const OverflowAxes overflow = computed_overflow(styles_[atomic]);
        if (inner.last_baseline != no_baseline && overflow.x == Overflow::visible &&
            overflow.y == Overflow::visible) {
            return inner.last_baseline;
        }
        return box.height + box.margin.bottom;
    }

    // Lays out the atomic boxes of a run, so that their sizes are known
    // before the lines.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void prepare_run(const InlineRun& run, float content_width, float content_height) noexcept {
        for (const InlineItem& item : content_->items(run)) {
            if (!boxes_[item.node].displayed) {
                continue;
            }
            const Style& style = styles_[item.node];
            LayoutBox& box = boxes_[item.node];
            switch (item.kind) {
            case InlineItemKind::open:
                box.border = border_of(style);
                box.padding = padding_of(style, content_width);
                box.margin = margin_of(style, content_width);
                break;
            case InlineItemKind::atomic:
                layout_atomic(item.node, content_width, content_height);
                break;
            case InlineItemKind::line_break:
                box.border = Edges{};
                box.padding = Edges{};
                box.margin = Edges{};
                break;
            default:
                break;
            }
            // A text item has no box of its own. The node of an item can be
            // the container itself: a text node that is a flex item.
            if (item.kind != InlineItemKind::text && item.node != run.container) {
                scratch_[item.node].offset_node = run.container;
            }
        }
    }

    // Lays out an inline-block, an inline-flex or an inline-grid: its width is
    // its width property, else the fit-content width (CSS 2, section 10.3.9).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void layout_atomic(NodeIndex index, float containing_width, float containing_height) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        box.border = border_of(style);
        box.padding = padding_of(style, containing_width);
        box.margin = margin_of(style, containing_width);
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const float content_width =
            used_width(index, WidthSpace{
                                  .width = containing_width,
                                  .height = containing_height,
                                  .available = containing_width - horizontal(box.margin) - edges,
                                  .auto_width = AutoWidth::fit,
                                  .horizontal_edges = edges,
                                  .vertical_edges = vertical_edges,
                              });
        box.width = content_width + edges;
        const HeightSizes sizes = height_sizes(index, content_width, containing_height);
        const ContentResult content =
            layout_content(index, content_width, sizes.definite, sizes.limits);
        box.height =
            (sizes.definite >= 0.0F ? sizes.definite : sizes.limits.clamp(content.content_height)) +
            vertical_edges;
    }

    // The state of the line breaking of a run.
    struct LineState {
        Cursor start;
        Cursor end;
        // The width of the line up to `end`, with no spaces that hang at its
        // end.
        float width;
        // True when the line ends at a forced break.
        bool forced;
    };

    // Finds the end of the line that starts at `start`: the last soft wrap
    // opportunity where the line fits `available`, or the first one when
    // nothing fits (CSS Text 3, section 5).
    [[nodiscard]] LineState find_line(Cursor start, std::uint32_t end,
                                      float available) const noexcept {
        LineState line{.start = start, .end = start, .width = 0.0F, .forced = false};
        float width = 0.0F;
        float solid_width = 0.0F;
        bool has_break = false;
        LineState best = line;
        for (Cursor unit = skip_empty(start, end); unit.item < end;
             unit = skip_empty(next(unit), end)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::line_break) {
                line.end = next(unit);
                line.width = solid_width;
                line.forced = true;
                return line;
            }
            if (breaks_before(unit) && solid_width > 0.0F) {
                best =
                    LineState{.start = start, .end = unit, .width = solid_width, .forced = false};
                has_break = true;
            }
            const float size = unit_width_at(unit, width);
            const LineEnd role = line_end_of(unit);
            width += size;
            if (role == LineEnd::solid) {
                solid_width = width;
            } else if (role == LineEnd::edge) {
                solid_width += size;
            }
            if (role == LineEnd::solid && solid_width > available + line_slack && has_break) {
                return best;
            }
            const std::uint8_t flags = unit_flags(unit);
            if ((flags & glyph_break_after) != 0 ||
                (item.kind == InlineItemKind::atomic && item.wraps)) {
                best = LineState{
                    .start = start,
                    .end = next(unit),
                    .width = solid_width,
                    .forced = false,
                };
                take_edges(best, end);
                has_break = true;
            }
        }
        line.end = Cursor{.item = end, .glyph = 0};
        line.width = solid_width;
        return line;
    }

    // Moves the end of a line that ends at a soft wrap opportunity past the
    // edges after it: the ends of boxes, and boxes with no content, stay on
    // the line, as in Chrome.
    void take_edges(LineState& line, std::uint32_t end) const noexcept {
        std::size_t open = 0;
        float solid_width = line.width;
        for (Cursor unit = skip_empty(line.end, end); unit.item < end;
             unit = skip_empty(next(unit), end)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::open) {
                ++open;
            } else if (item.kind == InlineItemKind::close) {
                open -= open != 0 ? 1 : 0;
            } else {
                return;
            }
            solid_width += unit_width(unit);
            if (open == 0) {
                line.end = next(unit);
                line.width = solid_width;
            }
        }
    }

    // The horizontal offset of the content of a line: text-align with the
    // free space of the line. A line that overflows starts at the left.
    [[nodiscard]] static float align_offset(const Style& style, float free) noexcept {
        if (free <= 0.0F) {
            return 0.0F;
        }
        switch (style.text_align) {
        case TextAlign::end:
        case TextAlign::right:
            return free;
        case TextAlign::center:
            return free * half;
        default:
            return 0.0F;
        }
    }

    // Lays out the lines of a run in `content_width`, from (offset_x,
    // offset_y) in the border box of the container. `content_height` is the
    // definite content height of the container, or indefinite. Sets the boxes of its
    // inline elements, atomic boxes and br elements, and the places of its
    // glyphs.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    RunResult layout_run(std::uint32_t run_index, float content_width, float content_height,
                         float offset_x, float offset_y) noexcept {
        RunResult result;
        if (run_index == no_run) {
            return result;
        }
        const InlineRun& run = content_->runs()[run_index];
        prepare_run(run, content_width, content_height);
        for (const InlineItem& item : content_->items(run)) {
            if (item.kind == InlineItemKind::open || item.kind == InlineItemKind::line_break) {
                boxes_[item.node].width = -1.0F;
                scratch_[item.node].break_line_part = false;
            }
        }
        const std::uint32_t end = run.first_item + run.item_count;
        Cursor unit = skip_empty(Cursor{.item = run.first_item, .glyph = 0}, end);
        float top = 0.0F;
        OpenBoxes open_boxes;
        while (unit.item < end) {
            // A collapsible space at the start of a line goes away.
            while (unit.item < end && is_collapsible_space(unit)) {
                place_glyph(unit, offset_x, offset_y + top);
                unit = skip_empty(next(unit), end);
            }
            if (unit.item >= end) {
                break;
            }
            const LineState line = find_line(unit, end, content_width);
            top +=
                place_line(run, line, content_width, offset_x, offset_y + top, open_boxes, result);
            unit = skip_empty(line.end, end);
        }
        // A box with no part, for example in a run of only white space, gets
        // an empty box at the start of the run.
        for (const InlineItem& item : content_->items(run)) {
            LayoutBox& box = boxes_[item.node];
            if ((item.kind == InlineItemKind::open || item.kind == InlineItemKind::line_break) &&
                box.width < 0.0F) {
                box.x = offset_x;
                box.y = offset_y;
                box.width = 0.0F;
                box.height = 0.0F;
            }
        }
        result.height = top;
        return result;
    }

    void place_glyph(Cursor unit, float x_position, float baseline) noexcept {
        const InlineItem& item = item_at(unit.item);
        if (item.kind == InlineItemKind::text) {
            places_[item.first_glyph + unit.glyph] = GlyphPlace{.x = x_position, .y = baseline};
        }
    }

    // The ascent and descent of the line from `line.start` to `line.end`,
    // from the strut of the container and the boxes on the line. Gives false
    // in `has_solid` for a line with no text that does not hang, no box and
    // no edges. Such a line has no height, unless it ends at a forced break.
    [[nodiscard]] LineMetrics line_metrics(const InlineRun& run, const LineState& line,
                                           std::span<const NodeIndex> open_boxes,
                                           bool& has_solid) const noexcept {
        LineMetrics extent = box_metrics(run.container, nullptr);
        const auto add = [&extent](LineMetrics box) noexcept {
            extent.ascent = std::max(extent.ascent, box.ascent);
            extent.descent = std::max(extent.descent, box.descent);
        };
        has_solid = false;
        // The boxes that continue from the line before are on this line too.
        for (const NodeIndex open : open_boxes) {
            add(box_metrics(open, nullptr));
        }
        const std::uint32_t end = run.first_item + run.item_count;
        for (Cursor unit = line.start; !(unit == line.end) && unit.item < end; unit = next(unit)) {
            const InlineItem& item = item_at(unit.item);
            switch (item.kind) {
            case InlineItemKind::text:
                if (unit.glyph < item.glyph_count) {
                    add(box_metrics(item.style_node, &item));
                    has_solid = has_solid || !is_hanging_space(unit);
                }
                break;
            case InlineItemKind::open:
            case InlineItemKind::close:
            case InlineItemKind::line_break:
                add(box_metrics(item.node, nullptr));
                has_solid = has_solid || unit_width(unit) != 0.0F;
                break;
            case InlineItemKind::atomic: {
                const LayoutBox& atomic = boxes_[item.node];
                const float baseline = atomic.margin.top + atomic_baseline(item.node);
                add(LineMetrics{
                    .ascent = baseline,
                    .descent = atomic.margin.top + atomic.height + atomic.margin.bottom - baseline,
                });
                has_solid = true;
                break;
            }
            }
        }
        return extent;
    }

    // The inline elements that are open at a place of a run, outermost
    // first. The layout calls itself for each level of the tree, so the
    // depth of the tree limits their count.
    struct OpenBoxes {
        std::array<NodeIndex, max_layout_depth> nodes{};
        // True when the box has a part on the current line: a box gets no
        // part on a line where it holds only spaces that hang, or nothing.
        std::array<bool, max_layout_depth> placed{};
        std::size_t count = 0;

        [[nodiscard]] std::span<const NodeIndex> span() const noexcept {
            return std::span(nodes).first(count);
        }
        void push(NodeIndex node, bool has_part) noexcept {
            if (count < nodes.size()) {
                placed.at(count) = has_part;
                nodes.at(count++) = node;
            }
        }
        // Gives true when the box that closes had a part on the line.
        bool pop() noexcept {
            if (count == 0) {
                return false;
            }
            --count;
            return placed.at(count);
        }
    };

    // The last solid unit of a line: the spaces after it hang. A space
    // before the end of a box at the end of a line hangs too.
    [[nodiscard]] Cursor last_solid(const InlineRun& run, const LineState& line) const noexcept {
        Cursor last = line.start;
        bool found = false;
        const std::uint32_t end = run.first_item + run.item_count;
        for (Cursor unit = line.start; !(unit == line.end) && unit.item < end; unit = next(unit)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::text && unit.glyph >= item.glyph_count) {
                continue;
            }
            if (line_end_of(unit) == LineEnd::solid) {
                last = unit;
                found = true;
            }
        }
        return found ? last : line.end;
    }

    // Places the units of one line, and gives its height.
    float place_line(const InlineRun& run, const LineState& line, float content_width,
                     float offset_x, float top, OpenBoxes& open_boxes, RunResult& result) noexcept {
        bool has_solid = false;
        const LineMetrics extent = line_metrics(run, line, open_boxes.span(), has_solid);
        const bool has_content = has_solid || line.forced;
        const float height = has_content ? extent.ascent + extent.descent : 0.0F;
        const float baseline = top + (has_content ? extent.ascent : 0.0F);
        const Style& style = styles_[run.container];
        const std::uint32_t end = run.first_item + run.item_count;
        const float free = content_width - line.width;
        const float pen = offset_x + align_offset(style, free);
        // justify stretches the spaces of each line but the last one and the
        // lines that end at a forced break.
        const Cursor solid = last_solid(run, line);
        float expansion = 0.0F;
        if (style.text_align == TextAlign::justify && !line.forced && free > 0.0F &&
            line.end.item < end) {
            const std::uint32_t spaces = count_spaces(line, solid);
            expansion = spaces == 0 ? 0.0F : free / static_cast<float>(spaces);
        }
        // The boxes that go on from the line before get a part on this line
        // when it has text or boxes.
        for (std::size_t index = 0; index < open_boxes.count; ++index) {
            open_boxes.placed.at(index) = has_solid;
            const NodeIndex node = open_boxes.nodes.at(index);
            if (has_solid && scratch_[node].break_line_part) {
                boxes_[node].width = -1.0F;
                scratch_[node].break_line_part = false;
            }
            if (has_solid) {
                add_line_part(node, pen, baseline);
            }
        }
        const float solid_end = place_units(
            LinePlacement{
                .line = line,
                .solid = has_solid ? solid : line.end,
                .end = end,
                .pen = pen,
                .baseline = baseline,
                .expansion = expansion,
                .empty_break = !has_solid && line.forced,
                .has_solid = has_solid,
            },
            open_boxes);
        // The boxes that go on to the next line end at the last text of this
        // one.
        for (std::size_t index = 0; index < open_boxes.count; ++index) {
            if (open_boxes.placed.at(index)) {
                add_line_part(open_boxes.nodes.at(index), solid_end, baseline);
            }
        }
        if (has_content) {
            if (result.first_baseline == no_baseline) {
                result.first_baseline = baseline;
            }
            result.last_baseline = baseline;
            result.has_lines = true;
        }
        return height;
    }

    // The values for the placement of the units of a line.
    struct LinePlacement {
        LineState line;
        // The last unit that does not hang, or line.end for a line with no
        // such unit.
        Cursor solid;
        // The end of the items of the run.
        std::uint32_t end;
        float pen;
        float baseline;
        // The px that justify adds after each space before `solid`.
        float expansion;
        // True for a line with only a forced break: a box that starts on it
        // gets a part, as for <span><br></span>.
        bool empty_break;
        // True when the line has text, boxes or edges that do not hang.
        bool has_solid;
    };

    // Places the units of a line, and gives the end of its last unit that
    // does not hang. The edges of boxes after that unit, in the spaces that
    // hang, give no parts: the boxes end at the last text.
    float place_units(const LinePlacement& placement, OpenBoxes& open_boxes) noexcept {
        float pen = placement.pen;
        float solid_end = pen;
        // A line with only edges of boxes has no trailing spaces.
        bool before_solid = placement.has_solid;
        // True after a space that hangs, past the last text that does not
        // hang: the end of a box there goes to the end of the text.
        bool hanging = false;
        for (Cursor unit = placement.line.start;
             !(unit == placement.line.end) && unit.item < placement.end; unit = next(unit)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::text && unit.glyph >= item.glyph_count) {
                continue;
            }
            const float width = unit_width_at(unit, pen - placement.pen);
            if (item.kind == InlineItemKind::open || item.kind == InlineItemKind::close) {
                const float end = place_edge(item, placement, open_boxes,
                                             BoxEdgePlace{
                                                 .unit = unit,
                                                 .pen = pen,
                                                 .solid_end = solid_end,
                                                 .width = width,
                                                 .before_solid = before_solid,
                                                 .hanging = hanging,
                                             });
                solid_end = end;
            } else {
                place_unit(unit, pen, placement.baseline);
            }
            pen += width;
            const bool space = is_hanging_space(unit);
            if (before_solid && space) {
                pen += placement.expansion;
            }
            if (before_solid && !space && item.kind != InlineItemKind::close) {
                solid_end = pen;
            }
            hanging = hanging || (!before_solid && space);
            before_solid = before_solid && !(unit == placement.solid);
        }
        return solid_end;
    }

    // The place of the edge of a box on a line.
    struct BoxEdgePlace {
        Cursor unit;
        float pen;
        // The end of the last text that does not hang.
        float solid_end;
        float width;
        bool before_solid;
        // True after a space that hangs.
        bool hanging;
    };

    // Places the start or the end edge of an inline box. Gives the end of the
    // text that does not hang after the edge: the edges at the end of a box
    // count as text for the boxes around it.
    float place_edge(const InlineItem& item, const LinePlacement& placement, OpenBoxes& open_boxes,
                     const BoxEdgePlace& place) noexcept {
        const LayoutBox& box = boxes_[item.node];
        // An edge after the spaces that hang goes after the last text.
        const bool trailing = place.hanging && !placement.empty_break;
        const float start = trailing ? place.solid_end : place.pen;
        if (item.kind == InlineItemKind::open) {
            // A box with no content after the last text still gets a part,
            // as in Chrome.
            const bool has_part = place.before_solid || placement.empty_break ||
                                  (placement.has_solid && is_empty_box(place.unit, placement));
            open_boxes.push(item.node, has_part);
            if (has_part) {
                add_line_part(item.node, start + box.margin.left, placement.baseline);
                scratch_[item.node].break_line_part = !placement.has_solid;
            }
            return trailing ? start + place.width : place.solid_end;
        }
        if (open_boxes.pop()) {
            add_line_part(item.node, start + box.padding.right + box.border.right,
                          placement.baseline);
        }
        return start + place.width;
    }

    // True when the box that opens at `open` has only edges of boxes before
    // its end, and ends on the line.
    [[nodiscard]] bool is_empty_box(Cursor open, const LinePlacement& placement) const noexcept {
        std::size_t depth = 0;
        for (Cursor unit = open; !(unit == placement.line.end) && unit.item < placement.end;
             unit = next(unit)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::open) {
                ++depth;
            } else if (item.kind == InlineItemKind::close) {
                if (--depth == 0) {
                    return true;
                }
            } else if (item.kind != InlineItemKind::text || unit.glyph < item.glyph_count) {
                return false;
            }
        }
        return false;
    }

    // Adds the part of an open inline box at `x` on a line to its box.
    void add_line_part(NodeIndex node, float x_position, float baseline) noexcept {
        const LayoutBox& box = boxes_[node];
        const FontBoxMetrics metrics = content_->metrics(node);
        add_fragment(node, x_position, x_position,
                     baseline - metrics.ascent - box.padding.top - box.border.top,
                     baseline + metrics.descent + box.padding.bottom + box.border.bottom);
    }

    // The spaces of a line that justify stretches: the spaces before its
    // last at that does not hang.
    [[nodiscard]] std::uint32_t count_spaces(const LineState& line, Cursor solid) const noexcept {
        std::uint32_t spaces = 0;
        for (Cursor unit = line.start; !(unit == line.end) && !(unit == solid); unit = next(unit)) {
            const InlineItem& item = item_at(unit.item);
            if (item.kind == InlineItemKind::text && unit.glyph >= item.glyph_count) {
                continue;
            }
            if (is_hanging_space(unit)) {
                ++spaces;
            }
        }
        return spaces;
    }

    // Places one unit at `pen` on the baseline: a glyph, or the edge of a box.
    void place_unit(Cursor unit, float pen, float baseline) noexcept {
        const InlineItem& item = item_at(unit.item);
        LayoutBox& box = boxes_[item.node];
        switch (item.kind) {
        case InlineItemKind::text:
            place_glyph(unit, pen, baseline);
            return;
        case InlineItemKind::open:
        case InlineItemKind::close:
            // place_units gives the parts of the edges of boxes.
            return;
        case InlineItemKind::line_break:
            add_line_part(item.node, pen, baseline);
            return;
        case InlineItemKind::atomic:
            box.x = pen + box.margin.left;
            box.y = baseline - atomic_baseline(item.node);
            return;
        }
    }

    // Adds a part of an inline box to its box: the box of an inline element
    // is the box around all of its parts, as getBoundingClientRect gives it.
    // A width of -1 marks a box with no part yet. The parts of a line extend
    // from the open item to the close item; a box on more than one line
    // gets the line ends from the glyphs between.
    void add_fragment(NodeIndex node, float left, float right, float top, float bottom) noexcept {
        LayoutBox& box = boxes_[node];
        if (box.width < 0.0F) {
            box.x = left;
            box.y = top;
            box.width = right - left;
            box.height = bottom - top;
            return;
        }
        const float new_left = std::min(box.x, left);
        const float new_top = std::min(box.y, top);
        const float new_right = std::max(box.x + box.width, right);
        const float new_bottom = std::max(box.y + box.height, bottom);
        box.x = new_left;
        box.y = new_top;
        box.width = new_right - new_left;
        box.height = new_bottom - new_top;
    }

    // The intrinsic size of a form control, or none with no inline content.
    [[nodiscard]] IntrinsicSize intrinsic_of(NodeIndex index) const noexcept {
        return content_ != nullptr ? content_->intrinsic(index) : IntrinsicSize{};
    }

    // The max-content or min-content width of the content box of a box with
    // no text: the widths of its children, side by side in a flex row, else
    // one over the other. Percentages of the width of the container count as
    // auto here, because the container width depends on this width.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float intrinsic_width(NodeIndex index, bool max_content) noexcept {
        // A form control has the size of its look, whatever its content.
        if (const IntrinsicSize intrinsic = intrinsic_of(index); intrinsic.width >= 0.0F) {
            return intrinsic.width;
        }
        return content_intrinsic_width(index, max_content);
    }

    // intrinsic_width() from the content of a box.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float content_intrinsic_width(NodeIndex index, bool max_content) noexcept {
        const float cached =
            max_content ? scratch_[index].max_content_width : scratch_[index].min_content_width;
        if (cached >= 0.0F) {
            return cached;
        }
        const Style& style = styles_[index];
        float result = 0.0F;
        if (is_replaced(index)) {
            result = replaced_[index].width;
        } else if (nodes_[index].kind == NodeKind::text) {
            result = run_intrinsic_width(own_run(index), max_content);
        } else if (is_flex_container(style.display)) {
            const bool side_by_side = is_row(style.flex_direction) &&
                                      (max_content || style.flex_wrap == FlexWrap::nowrap);
            std::uint32_t count = 0;
            for (NodeIndex child = first_box(index); child != no_node;
                 child = following_box(child)) {
                const float width = outer_intrinsic_width(child, max_content);
                result = side_by_side ? result + width : std::max(result, width);
                ++count;
            }
            if (side_by_side && count > 1) {
                result +=
                    gap_of(style.column_gap, indefinite, style) * static_cast<float>(count - 1);
            }
        } else if (is_grid(index)) {
            result = grid_intrinsic_width(index, max_content);
        } else {
            result = block_intrinsic_width(index, max_content);
        }
        (max_content ? scratch_[index].max_content_width : scratch_[index].min_content_width) =
            result;
        return result;
    }

    // The intrinsic width of a box in block flow: the widest of its runs and
    // of its block children.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float block_intrinsic_width(NodeIndex index, bool max_content) noexcept {
        float result = 0.0F;
        for (NodeIndex child = nodes_[index].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (const std::uint32_t run = run_from(index, child); run != no_run) {
                result = std::max(result, run_intrinsic_width(run, max_content));
                child = content_->runs()[run].last_node;
                continue;
            }
            if (boxes_[child].displayed && !is_inline_box(child) && !is_absolute(child)) {
                result = std::max(result, outer_intrinsic_width(child, max_content));
            }
        }
        return result;
    }

    // The width that a unit adds to the intrinsic width of a run, where the
    // width of the container is not known: percentages are 0.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float intrinsic_unit_width(Cursor unit, bool max_content, float position) noexcept {
        const InlineItem& item = item_at(unit.item);
        const Style& style = styles_[item.node];
        switch (item.kind) {
        case InlineItemKind::text:
            return unit_width_at(unit, position);
        case InlineItemKind::open:
            return resolve(style.margin[side_left], indefinite, style) +
                   style.border_width(side_left) +
                   std::max(resolve(style.padding[side_left], indefinite, style), 0.0F);
        case InlineItemKind::close:
            return resolve(style.margin[side_right], indefinite, style) +
                   style.border_width(side_right) +
                   std::max(resolve(style.padding[side_right], indefinite, style), 0.0F);
        case InlineItemKind::atomic:
            return outer_intrinsic_width(item.node, max_content);
        case InlineItemKind::line_break:
            return 0.0F;
        }
        return 0.0F;
    }

    // The max-content width of a run: its widest line with no soft wraps;
    // or its min-content width: its widest part between two soft wrap
    // opportunities (CSS Sizing 3, section 5). Spaces that hang do not
    // count.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float run_intrinsic_width(std::uint32_t run_index, bool max_content) noexcept {
        if (run_index == no_run) {
            return 0.0F;
        }
        const InlineRun& run = content_->runs()[run_index];
        const std::uint32_t end = run.first_item + run.item_count;
        float result = 0.0F;
        float width = 0.0F;
        float solid = 0.0F;
        bool line_start = true;
        for (Cursor unit = skip_empty(Cursor{.item = run.first_item, .glyph = 0}, end);
             unit.item < end; unit = skip_empty(next(unit), end)) {
            const InlineItem& item = item_at(unit.item);
            const bool space = is_hanging_space(unit);
            if (item.kind == InlineItemKind::line_break) {
                result = std::max(result, solid);
                width = 0.0F;
                solid = 0.0F;
                line_start = true;
                continue;
            }
            if (line_start && is_collapsible_space(unit)) {
                continue;
            }
            if (!max_content && breaks_before(unit)) {
                result = std::max(result, solid);
                width = 0.0F;
                solid = 0.0F;
            }
            width += intrinsic_unit_width(unit, max_content, width);
            if (!space) {
                solid = width;
                line_start = false;
            }
            const bool opportunity = (unit_flags(unit) & glyph_break_after) != 0 ||
                                     (item.kind == InlineItemKind::atomic && item.wraps);
            if (!max_content && opportunity) {
                result = std::max(result, solid);
                width = 0.0F;
                solid = 0.0F;
                line_start = true;
            }
        }
        return std::max(result, solid);
    }

    // The width that a child adds to the intrinsic width of its parent:
    // its border box and its margins. Percentages count as 0 or auto.
    // `heights` can give the heights that WidthSpace has.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float outer_intrinsic_width(NodeIndex index, bool max_content,
                                const WidthSpace& heights) noexcept {
        const Style& style = styles_[index];
        const Edges border = border_of(style);
        const Edges padding = padding_of(style, indefinite);
        const Edges margin = margin_of(style, indefinite);
        const float edges = horizontal(border) + horizontal(padding);
        // An image whose width or max width has a percentage can become as
        // small as its container (CSS Sizing 3, section 5.2.2).
        if (!max_content && is_replaced(index) &&
            (style.width.has_percent() || style.max_width.has_percent())) {
            return std::max(limits_of(style.min_width, keyword_length(LengthType::none), indefinite,
                                      edges, style)
                                .min,
                            0.0F) +
                   edges + horizontal(margin);
        }
        // With no space, the content has its min-content width, and with
        // endless space its max-content width.
        return used_width(index,
                          WidthSpace{
                              .width = indefinite,
                              .height = heights.height,
                              .available = max_content ? no_limit : 0.0F,
                              .auto_width = AutoWidth::fit,
                              .horizontal_edges = edges,
                              .vertical_edges = vertical(border) + vertical(padding),
                              .filled_height = heights.filled_height,
                          }) +
               edges + horizontal(margin);
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float outer_intrinsic_width(NodeIndex index, bool max_content) noexcept {
        return outer_intrinsic_width(index, max_content, WidthSpace());
    }

    // The values of a flex container that its items use.
    struct FlexContext {
        NodeIndex container;
        bool row;
        bool reverse;
        bool single_line;
        // wrap-reverse puts the cross start at the bottom of a row or the
        // right of a column.
        bool wrap_reverse;
        float content_width;
        float content_height;
        // The content size of the container on each axis, or indefinite.
        float main_size;
        float cross_size;
        float main_gap;
        float cross_gap;
    };

    [[nodiscard]] Alignment item_alignment(NodeIndex container, NodeIndex item) const noexcept {
        const Alignment self = styles_[item].align_self;
        return self == Alignment::auto_value ? styles_[container].align_items : self;
    }

    // True when an item takes the cross size of its line (CSS Flexbox 1,
    // section 9.4, step 11).
    [[nodiscard]] bool stretches(const FlexContext& flex, NodeIndex item) const noexcept {
        const Style& style = styles_[item];
        const Alignment alignment = item_alignment(flex.container, item);
        if (alignment != Alignment::normal && alignment != Alignment::stretch) {
            return false;
        }
        const Length cross = flex.row ? style.height : style.width;
        const std::size_t start = flex.row ? side_top : side_left;
        const std::size_t end = flex.row ? side_bottom : side_right;
        return cross.is_auto() && !style.margin.at(start).is_auto() &&
               !style.margin.at(end).is_auto();
    }

    // True when an item aligns its baseline with the other items of its line
    // that have `alignment`. An item with no text has no baseline, so it
    // gets one at the bottom of its border box (CSS Flexbox 1, section 8.5).
    // Only a row aligns baselines; in a column, they act as flex-start.
    [[nodiscard]] bool aligns_baseline(NodeIndex container, NodeIndex item,
                                       Alignment alignment) const noexcept {
        const Style& style = styles_[item];
        return is_row(styles_[container].flex_direction) &&
               item_alignment(container, item) == alignment && !style.margin[side_top].is_auto() &&
               !style.margin[side_bottom].is_auto();
    }

    // The baselines of a flex container from the top of its border box (CSS
    // Flexbox 1, section 8.5).
    void set_flex_baselines(NodeIndex container, ContentResult& result) const noexcept {
        const NodeIndex first = first_box(container);
        if (first == no_node) {
            return;
        }
        NodeIndex last_line = first;
        while (scratch_[last_line].line_end != no_node) {
            last_line = scratch_[last_line].line_end;
        }
        result.first_baseline = baseline_of_line(container, first, Alignment::baseline);
        result.last_baseline = baseline_of_line(container, last_line, Alignment::last_baseline);
    }

    // The baseline that a line gives to its container: the one of the items
    // that align their baselines with `alignment`, else the one of the items
    // that align the other baselines. Else, for Alignment::baseline, the
    // first baseline of the item at the left or the top, and for
    // Alignment::last_baseline the last baseline of the item at the right or
    // the bottom, also in a reverse direction, as in Chrome.
    [[nodiscard]] float baseline_of_line(NodeIndex container, NodeIndex line,
                                         Alignment alignment) const noexcept {
        const bool wants_first = alignment == Alignment::baseline;
        const bool takes_line_start = wants_first != is_reverse(styles_[container].flex_direction);
        const Alignment other = wants_first ? Alignment::last_baseline : Alignment::baseline;
        NodeIndex aligned = no_node;
        NodeIndex other_aligned = no_node;
        NodeIndex edge = line;
        for (NodeIndex item = line; item != scratch_[line].line_end; item = following_box(item)) {
            if (aligns_baseline(container, item, alignment)) {
                aligned = item;
            } else if (aligns_baseline(container, item, other)) {
                other_aligned = item;
            }
            edge = takes_line_start ? edge : item;
        }
        const bool uses_other = aligned == no_node && other_aligned != no_node;
        const NodeIndex fallback_item = uses_other ? other_aligned : edge;
        const NodeIndex item = aligned != no_node ? aligned : fallback_item;
        return boxes_[item].y +
               (wants_first != uses_other ? first_baseline_of(item) : last_baseline_of(item));
    }

    // A baseline of the content of a box, as the box gives it to the boxes
    // around it: the one of a scroll container stays in its border box (CSS
    // Align 3, section 9.1).
    [[nodiscard]] float inner_baseline(NodeIndex index, float baseline) const noexcept {
        return is_scroll_container(index) ? std::clamp(baseline, 0.0F, boxes_[index].height)
                                          : baseline;
    }

    // The first and the last baseline of a flex item from the top of its
    // border box: the baselines of its lines, else the bottom of the border
    // box (CSS Flexbox 1, section 8.5).
    [[nodiscard]] float first_baseline_of(NodeIndex item) const noexcept {
        const float baseline = scratch_[item].layout_result.first_baseline;
        return baseline != no_baseline ? inner_baseline(item, baseline) : boxes_[item].height;
    }

    [[nodiscard]] float last_baseline_of(NodeIndex item) const noexcept {
        const float baseline = scratch_[item].layout_result.last_baseline;
        return baseline != no_baseline ? inner_baseline(item, baseline) : boxes_[item].height;
    }

    // The edges of a box on the main and the cross axis.
    [[nodiscard]] static float main_edges(const FlexContext& flex, const LayoutBox& box) noexcept {
        return flex.row ? horizontal(box.border) + horizontal(box.padding)
                        : vertical(box.border) + vertical(box.padding);
    }

    [[nodiscard]] static float cross_edges(const FlexContext& flex, const LayoutBox& box) noexcept {
        return flex.row ? vertical(box.border) + vertical(box.padding)
                        : horizontal(box.border) + horizontal(box.padding);
    }

    [[nodiscard]] static float cross_margins(const FlexContext& flex,
                                             const LayoutBox& box) noexcept {
        return flex.row ? vertical(box.margin) : horizontal(box.margin);
    }

    // The width of an item in a column: its width, the width of the line
    // for a stretched item of a single line, or else the fit-content width.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float column_item_width(const FlexContext& flex, NodeIndex item) noexcept {
        return used_width(item,
                          item_space(flex, item,
                                     flex.single_line && stretches(flex, item) ? AutoWidth::stretch
                                                                               : AutoWidth::fit));
    }

    // The space for the width of an item whose edges are known.
    [[nodiscard]] WidthSpace item_space(const FlexContext& flex, NodeIndex item,
                                        AutoWidth auto_width) const noexcept {
        const LayoutBox& box = boxes_[item];
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        // An item of a row with a single line can fill the height of its
        // container (CSS Flexbox 1, section 9.8).
        const bool fills_height =
            flex.row && flex.single_line && flex.content_height >= 0.0F && stretches(flex, item);
        return WidthSpace{
            .width = flex.content_width,
            .height = flex.content_height,
            .available = flex.content_width - horizontal(box.margin) - edges,
            .auto_width = auto_width,
            .horizontal_edges = edges,
            .vertical_edges = vertical_edges,
            .filled_height =
                fills_height
                    ? std::max(flex.content_height - vertical(box.margin) - vertical_edges, 0.0F)
                    : indefinite,
        };
    }

    // The sizes of an item on the main axis, in px of the content box: its
    // flex base size, and its min and max sizes.
    struct MainSizes {
        float base = 0.0F;
        SizeLimits limits;
    };

    // True when an item has an automatic minimum size, for `min_property` on
    // the main axis. A scroll container has none: its minimum is 0 (CSS
    // Flexbox 1, section 4.5).
    [[nodiscard]] bool has_automatic_min(NodeIndex item,
                                         const Length& min_property) const noexcept {
        return min_property.is_auto() && !is_scroll_container(item);
    }

    // The main sizes of an item in a row.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    MainSizes row_main_sizes(const FlexContext& flex, NodeIndex item,
                             const Length& basis) noexcept {
        const Style& style = styles_[item];
        const WidthSpace space = item_space(flex, item, AutoWidth::fit);
        const BoxRatio ratio = ratio_of(item, space.horizontal_edges, space.vertical_edges);
        const float ratio_width = width_from_height(style, ratio, space);
        // The min and max heights limit the sizes of the content, and not
        // the size that the item gets from its line.
        const SizeLimits content_limits =
            ratio_limits(item, space, ratio, ratio_width, SizeLimits{.min = 0.0F, .max = no_limit});
        MainSizes sizes{.base = 0.0F, .limits = width_limits(item, space, ratio_width)};
        if (is_definite(basis, space.width)) {
            sizes.base = specified_content(basis, space.width, space.horizontal_edges, style);
        } else {
            const LengthType type = basis.is_content_size() ? basis.type : LengthType::max_content;
            sizes.base =
                content_limits.clamp(content_width_for(item, type, space.available, ratio_width));
        }
        if (has_automatic_min(item, style.min_width)) {
            // The min-content size, but not more than a width that the item
            // has.
            float smallest = content_limits.clamp(
                content_width_for(item, LengthType::min_content, space.available, ratio_width));
            if (is_definite(style.width, space.width)) {
                smallest = std::min(smallest, specified_content(style.width, space.width,
                                                                space.horizontal_edges, style));
            }
            sizes.limits.min = std::min(smallest, sizes.limits.max);
        }
        return sizes;
    }

    // The main sizes of an item in a column, at its width `scratch.cross`.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    MainSizes column_main_sizes(const FlexContext& flex, NodeIndex item,
                                const Length& basis) noexcept {
        const Style& style = styles_[item];
        const LayoutBox& box = boxes_[item];
        const float width = scratch_[item].cross;
        const float edges = vertical(box.border) + vertical(box.padding);
        const BoxRatio ratio =
            ratio_of(item, horizontal(box.border) + horizontal(box.padding), edges);
        MainSizes sizes{
            .base = 0.0F,
            .limits = height_limits(item, width, flex.content_height, indefinite),
        };
        if (is_definite(basis, flex.content_height)) {
            sizes.base = specified_content(basis, flex.content_height, edges, style);
        } else {
            sizes.base = ratio.exists() ? ratio.height_at(width) : content_height_at(item, width);
        }
        if (has_automatic_min(item, style.min_height)) {
            // The height of the content, but not more than a height that the
            // item has.
            float smallest = ratio.exists() ? smallest_ratio_height(flex, item, ratio)
                                            : content_height_at(item, width);
            if (is_definite(style.height, flex.content_height)) {
                smallest = std::min(
                    smallest, specified_content(style.height, flex.content_height, edges, style));
            }
            sizes.limits.min = std::min(smallest, sizes.limits.max);
        }
        return sizes;
    }

    // The automatic minimum height of an item with a ratio in a column. The
    // min and max widths limit it through the ratio (CSS Flexbox 1, section
    // 4.5).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float smallest_ratio_height(const FlexContext& flex, NodeIndex item,
                                const BoxRatio& ratio) noexcept {
        const float width = scratch_[item].cross;
        const float natural = ratio.height_at(width);
        const float content =
            is_replaced(item) ? natural : std::max(natural, content_height_at(item, width));
        const SizeLimits widths =
            width_limits(item, item_space(flex, item, AutoWidth::fit), indefinite);
        const float lowest = widths.min > 0.0F ? ratio.height_at(widths.min) : 0.0F;
        const float highest = widths.max < no_limit ? ratio.height_at(widths.max) : no_limit;
        return std::max(std::min(content, highest), lowest);
    }

    // The content height of an item at its content width, with no definite
    // height.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float content_height_at(NodeIndex item, float width) noexcept {
        const LayoutBox& box = boxes_[item];
        const ContentResult content = measure_content(item, width);
        // The margins of the last children are inside a box that has an edge
        // under them.
        const bool has_edge = box.border.bottom > 0.0F || box.padding.bottom > 0.0F;
        return content.content_height + (has_edge ? content.bottom.size() : 0.0F);
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    ContentResult measure_content(NodeIndex index, float width) noexcept {
        return layout_content(index, width, indefinite, SizeLimits{.min = 0.0F, .max = no_limit},
                              Pass::measure);
    }

    // Sets the edges, the flex base size, the hypothetical main size and
    // the main size limits of an item (CSS Flexbox 1, section 9.2).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void prepare_item(const FlexContext& flex, NodeIndex item) noexcept {
        const Style& style = styles_[item];
        LayoutBox& box = boxes_[item];
        // Percentages of margins and paddings are parts of the container
        // width on both axes.
        box.border = border_of(style);
        box.padding = padding_of(style, flex.content_width);
        box.margin = margin_of(style, flex.content_width);
        LayoutScratch& scratch = scratch_[item];
        const float edges = main_edges(flex, box);
        scratch.main_extra = edges + (flex.row ? horizontal(box.margin) : vertical(box.margin));
        if (!flex.row) {
            scratch.cross = column_item_width(flex, item);
        }
        const Length main_property = flex.row ? style.width : style.height;
        const Length basis = style.flex_basis.is_auto() ? main_property : style.flex_basis;
        const MainSizes sizes =
            flex.row ? row_main_sizes(flex, item, basis) : column_main_sizes(flex, item, basis);
        scratch.flex_base = sizes.base;
        scratch.min_main = sizes.limits.min;
        scratch.max_main = sizes.limits.max;
        scratch.hypothetical_main = sizes.limits.clamp(sizes.base);
        scratch.target_main = scratch.hypothetical_main;
    }

    // Puts the items from `first` into one line, and gives the first item
    // after the line (CSS Flexbox 1, section 9.3).
    [[nodiscard]] NodeIndex line_end(const FlexContext& flex, NodeIndex first,
                                     float available) const noexcept {
        float used = 0.0F;
        NodeIndex item = first;
        while (item != no_node) {
            const float outer = scratch_[item].hypothetical_main + scratch_[item].main_extra;
            if (!flex.single_line && item != first && used + flex.main_gap + outer > available) {
                break;
            }
            used += (item == first ? 0.0F : flex.main_gap) + outer;
            item = following_box(item);
        }
        return item;
    }

    // Resolves the flexible lengths of the items of one line (CSS Flexbox 1,
    // section 9.7).
    void resolve_flexible_lengths(NodeIndex first, NodeIndex end, float main_size,
                                  float gap) noexcept {
        float gaps = 0.0F;
        float hypothetical = 0.0F;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            gaps += item == first ? 0.0F : gap;
            hypothetical += scratch_[item].hypothetical_main + scratch_[item].main_extra;
        }
        const bool grow = hypothetical + gaps < main_size;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            LayoutScratch& scratch = scratch_[item];
            const float factor = grow ? styles_[item].flex_grow : styles_[item].flex_shrink;
            scratch.target_main = scratch.hypothetical_main;
            scratch.frozen = factor == 0.0F ||
                             (grow && scratch.flex_base > scratch.hypothetical_main) ||
                             (!grow && scratch.flex_base < scratch.hypothetical_main);
        }
        const float initial_free = free_space(first, end, main_size - gaps);
        // Each round freezes at least one item.
        for (NodeIndex round = first; round != end; round = following_box(round)) {
            if (!flex_round(first, end, main_size - gaps, initial_free, grow)) {
                break;
            }
        }
    }

    // The free space of a line: frozen items count with their target size,
    // the other items with their flex base size.
    [[nodiscard]] float free_space(NodeIndex first, NodeIndex end, float available) const noexcept {
        float used = 0.0F;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            const LayoutScratch& scratch = scratch_[item];
            used += (scratch.frozen ? scratch.target_main : scratch.flex_base) + scratch.main_extra;
        }
        return available - used;
    }

    // One round of the loop of section 9.7, step 4. Gives false when all
    // items are frozen.
    bool flex_round(NodeIndex first, NodeIndex end, float available, float initial_free,
                    bool grow) noexcept {
        float factors = 0.0F;
        float scaled_factors = 0.0F;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            if (!scratch_[item].frozen) {
                const float factor = grow ? styles_[item].flex_grow : styles_[item].flex_shrink;
                factors += factor;
                scaled_factors += factor * scratch_[item].flex_base;
            }
        }
        if (factors == 0.0F) {
            return false;
        }
        float remaining = free_space(first, end, available);
        if (factors < 1.0F && magnitude(initial_free * factors) < magnitude(remaining)) {
            remaining = initial_free * factors;
        }
        float total_violation = 0.0F;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            LayoutScratch& scratch = scratch_[item];
            if (scratch.frozen) {
                continue;
            }
            float target = scratch.flex_base;
            if (grow) {
                target += remaining * styles_[item].flex_grow / factors;
            } else if (scaled_factors > 0.0F) {
                target +=
                    remaining * styles_[item].flex_shrink * scratch.flex_base / scaled_factors;
            }
            const float clamped = std::max(
                SizeLimits{.min = scratch.min_main, .max = scratch.max_main}.clamp(target), 0.0F);
            scratch.target_main = clamped;
            scratch.violation = clamped - target;
            total_violation += scratch.violation;
        }
        // With no total violation, all items are frozen. Else freeze the
        // items whose limits changed their size in the direction of the
        // total.
        bool open = false;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            LayoutScratch& scratch = scratch_[item];
            if (scratch.frozen) {
                continue;
            }
            if (total_violation == 0.0F || (total_violation > 0.0F && scratch.violation > 0.0F) ||
                (total_violation < 0.0F && scratch.violation < 0.0F)) {
                scratch.frozen = true;
            } else {
                open = true;
            }
        }
        return open;
    }

    // A gap in px: normal is 0 in a flex container.
    // A gap is 0 or more, also for a calc() that resolves below 0.
    [[nodiscard]] static float gap_of(const Length& gap, float basis, const Style& style) noexcept {
        return gap.type == LengthType::normal ? 0.0F : std::max(resolve(gap, basis, style), 0.0F);
    }

    // Lays out the content of a flex container (CSS Flexbox 1, section 9).
    // Gives the content height of the container, and sets `fixed_height` as
    // ContentResult has it.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float layout_flex(NodeIndex index, float content_width, float content_height, SizeLimits limits,
                      float& fixed_height) noexcept {
        const Style& style = styles_[index];
        const bool row = is_row(style.flex_direction);
        FlexContext flex{
            .container = index,
            .row = row,
            .reverse = is_reverse(style.flex_direction),
            .single_line = style.flex_wrap == FlexWrap::nowrap,
            .wrap_reverse = style.flex_wrap == FlexWrap::wrap_reverse,
            .content_width = content_width,
            .content_height = content_height,
            .main_size = row ? content_width : content_height,
            .cross_size = row ? content_height : content_width,
            .main_gap = gap_of(row ? style.column_gap : style.row_gap,
                               row ? content_width : content_height, style),
            .cross_gap = gap_of(row ? style.row_gap : style.column_gap,
                                row ? content_height : content_width, style),
        };
        const NodeIndex first = first_box(index);
        for (NodeIndex item = first; item != no_node; item = following_box(item)) {
            prepare_item(flex, item);
        }
        const bool definite_main = flex.main_size >= 0.0F;
        if (!definite_main) {
            // A column with an auto height gets the size of its largest
            // line, inside its min and max heights.
            float largest = 0.0F;
            for (NodeIndex line = first; line != no_node;) {
                const NodeIndex end = line_end(flex, line, limits.max);
                largest = std::max(largest, line_main_size(flex, line, end, true));
                line = end;
            }
            flex.main_size = limits.clamp(largest);
        }
        for (NodeIndex line = first; line != no_node;) {
            const NodeIndex end = line_end(flex, line, flex.main_size);
            scratch_[line].line_end = end;
            resolve_flexible_lengths(line, end, flex.main_size, flex.main_gap);
            line = end;
        }
        for (NodeIndex item = first; item != no_node; item = following_box(item)) {
            size_cross(flex, item, definite_main);
        }
        const float container_cross = place_lines(flex, first, limits);
        if (row && flex.single_line && first != no_node) {
            fixed_height = scratch_[first].fixed_cross;
        }
        for (NodeIndex line = first; line != no_node; line = scratch_[line].line_end) {
            for (NodeIndex item = line; item != scratch_[line].line_end;
                 item = following_box(item)) {
                stretch_item(flex, item, scratch_[line].line_cross, definite_main);
            }
            place_main(flex, line);
            place_cross(flex, line, container_cross);
        }
        return row ? container_cross : flex.main_size;
    }

    // The outer main size of the items of a line, with the gaps between
    // them: with their hypothetical sizes, or with their target sizes.
    [[nodiscard]] float line_main_size(const FlexContext& flex, NodeIndex first, NodeIndex end,
                                       bool hypothetical) const noexcept {
        float used = 0.0F;
        for (NodeIndex item = first; item != end; item = following_box(item)) {
            const LayoutScratch& scratch = scratch_[item];
            used += (item == first ? 0.0F : flex.main_gap) + scratch.main_extra +
                    (hypothetical ? scratch.hypothetical_main : scratch.target_main);
        }
        return used;
    }

    // Lays out an item at its main size, and sets its hypothetical cross
    // size (CSS Flexbox 1, section 9.4, step 7).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void size_cross(const FlexContext& flex, NodeIndex item, bool definite_main) noexcept {
        LayoutBox& box = boxes_[item];
        LayoutScratch& scratch = scratch_[item];
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const float horizontal_edges = horizontal(box.border) + horizontal(box.padding);
        const float target = scratch.target_main;
        if (flex.row) {
            const HeightSizes sizes = height_sizes(item, target, flex.content_height);
            const SizeLimits limits = sizes.limits;
            const float height = sizes.definite;
            // A stretched item gets its final layout after the lines.
            const ContentResult content =
                layout_content(item, target, height, limits,
                               stretches(flex, item) ? Pass::measure : Pass::final_layout);
            scratch.cross = height >= 0.0F ? height : limits.clamp(content.content_height);
            box.width = target + horizontal_edges;
            box.height = scratch.cross + vertical_edges;
            return;
        }
        // The main size of an item is definite when the main size of the
        // container is definite. Else the limits keep the content of the
        // item, such as a nested flex column, at the target size.
        if (!stretches(flex, item) || !flex.single_line) {
            // The main size is the height that gives a width through the
            // ratio of the item (CSS Flexbox 1, section 9.8).
            WidthSpace space = item_space(flex, item, AutoWidth::fit);
            space.filled_height = target;
            scratch.cross = used_width(item, space);
        }
        layout_content(item, scratch.cross, definite_main ? target : indefinite,
                       SizeLimits{.min = target, .max = target},
                       stretches(flex, item) && !flex.single_line ? Pass::measure
                                                                  : Pass::final_layout);
        box.width = scratch.cross + horizontal_edges;
        box.height = target + vertical_edges;
    }

    // The cross size of a line: its largest item, or the items that align
    // their baselines (CSS Flexbox 1, section 9.4, step 8). Sets the baseline
    // of the line.
    float line_cross_size(const FlexContext& flex, NodeIndex line, SizeLimits limits) noexcept {
        float cross = 0.0F;
        // The same for the items that do not stretch, and the smallest sizes
        // of the items that stretch.
        float fixed = 0.0F;
        // The largest distances from the baseline to the top and to the
        // bottom of the items that align their baselines. They can be
        // negative.
        float ascent = no_baseline;
        float descent = no_baseline;
        for (NodeIndex item = line; item != scratch_[line].line_end; item = following_box(item)) {
            const LayoutBox& box = boxes_[item];
            if (aligns_baseline(flex.container, item, Alignment::baseline)) {
                const float baseline = first_baseline_of(item);
                ascent = std::max(ascent, box.margin.top + baseline);
                descent = std::max(descent, box.height - baseline + box.margin.bottom);
                continue;
            }
            const float outside = cross_edges(flex, box) + cross_margins(flex, box);
            cross = std::max(cross, scratch_[item].cross + outside);
            const float smallest =
                stretches(flex, item)
                    ? limits_of(styles_[item].min_height, styles_[item].max_height,
                                flex.content_height, cross_edges(flex, box), styles_[item])
                          .min
                    : scratch_[item].cross;
            fixed = std::max(fixed, smallest + outside);
        }
        if (ascent != no_baseline) {
            scratch_[line].line_baseline = ascent;
            cross = std::max(cross, ascent + descent);
            fixed = std::max(fixed, ascent + descent);
        }
        scratch_[line].fixed_cross = fixed;
        if (!flex.single_line) {
            return cross;
        }
        // A single line has the cross size of a container that has one.
        if (flex.cross_size >= 0.0F) {
            return flex.cross_size;
        }
        return flex.row ? limits.clamp(cross) : cross;
    }

    // Sets the cross size and the place of each line (CSS Flexbox 1,
    // section 9.4, steps 8 and 15), and gives the content size of the
    // container on the cross axis.
    float place_lines(const FlexContext& flex, NodeIndex first, SizeLimits limits) noexcept {
        float lines_size = 0.0F;
        std::uint32_t line_count = 0;
        for (NodeIndex line = first; line != no_node; line = scratch_[line].line_end) {
            scratch_[line].line_cross = line_cross_size(flex, line, limits);
            lines_size += (line_count == 0 ? 0.0F : flex.cross_gap) + scratch_[line].line_cross;
            ++line_count;
        }
        // An auto cross size is the size of the lines inside the min and max
        // sizes of the container. In a column, the cross size is definite.
        const float container_cross =
            flex.cross_size >= 0.0F ? flex.cross_size : limits.clamp(lines_size);
        // A single line has no free space for align-content.
        if (first != no_node) {
            scratch_[first].line_position = 0.0F;
        }
        if (!flex.single_line) {
            const Distribution distribution =
                distribute_lines(flex, first, container_cross - lines_size, line_count);
            float position = distribution.offset;
            for (NodeIndex line = first; line != no_node; line = scratch_[line].line_end) {
                scratch_[line].line_position = position;
                position += scratch_[line].line_cross + flex.cross_gap + distribution.between;
            }
        }
        return container_cross;
    }

    // Applies align-content to the lines. normal and stretch share the free
    // space between the lines.
    Distribution distribute_lines(const FlexContext& flex, NodeIndex first, float free,
                                  std::uint32_t line_count) noexcept {
        Alignment alignment = fallback(styles_[flex.container].align_content, free);
        switch (alignment) {
        case Alignment::normal:
        case Alignment::stretch:
            if (free > 0.0F) {
                const float extra = free / static_cast<float>(line_count);
                for (NodeIndex line = first; line != no_node; line = scratch_[line].line_end) {
                    scratch_[line].line_cross += extra;
                }
            }
            return Distribution{.offset = 0.0F, .between = 0.0F};
        // start and end follow the writing mode, so wrap-reverse does not
        // change their side.
        case Alignment::start:
            alignment = flex.wrap_reverse ? Alignment::flex_end : Alignment::flex_start;
            break;
        case Alignment::end:
            alignment = flex.wrap_reverse ? Alignment::flex_start : Alignment::flex_end;
            break;
        default:
            break;
        }
        return distribute(alignment, free, line_count);
    }

    // Gives a stretched item the cross size of its line, and lays it out
    // again (CSS Flexbox 1, section 9.4, step 11).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void stretch_item(const FlexContext& flex, NodeIndex item, float line_cross,
                      bool definite_main) noexcept {
        if (!stretches(flex, item)) {
            return;
        }
        LayoutBox& box = boxes_[item];
        LayoutScratch& scratch = scratch_[item];
        const float edges = cross_edges(flex, box);
        const WidthSpace space = item_space(flex, item, AutoWidth::stretch);
        const SizeLimits limits =
            flex.row
                ? height_limits(item, scratch.target_main, flex.content_height,
                                grid_height(item, line_cross - cross_margins(flex, box) - edges))
                : width_limits(item, space, indefinite);
        const float cross =
            std::max(limits.clamp(line_cross - cross_margins(flex, box) - edges), 0.0F);
        scratch.cross = cross;
        if (flex.row) {
            layout_content(item, scratch.target_main, cross,
                           SizeLimits{.min = cross, .max = cross});
            box.height = cross + edges;
            return;
        }
        layout_content(item, cross, definite_main ? scratch.target_main : indefinite,
                       SizeLimits{.min = scratch.target_main, .max = scratch.target_main});
        box.width = cross + edges;
    }

    // The two margins of a box on an axis: the start side and the end side.
    struct AxisMargins {
        float* start;
        float* end;
        bool start_auto;
        bool end_auto;
    };

    [[nodiscard]] AxisMargins axis_margins(NodeIndex item, bool horizontal_axis) noexcept {
        LayoutBox& box = boxes_[item];
        const Style& style = styles_[item];
        if (horizontal_axis) {
            return AxisMargins{
                .start = &box.margin.left,
                .end = &box.margin.right,
                .start_auto = style.margin[side_left].is_auto(),
                .end_auto = style.margin[side_right].is_auto(),
            };
        }
        return AxisMargins{
            .start = &box.margin.top,
            .end = &box.margin.bottom,
            .start_auto = style.margin[side_top].is_auto(),
            .end_auto = style.margin[side_bottom].is_auto(),
        };
    }

    // Gives the free space of a line to the auto margins of its items on
    // the main axis. Gives false when the items have no auto margin.
    bool share_auto_margins(const FlexContext& flex, NodeIndex line, float free) noexcept {
        const NodeIndex end = scratch_[line].line_end;
        std::uint32_t auto_margins = 0;
        for (NodeIndex item = line; item != end; item = following_box(item)) {
            const AxisMargins margins = axis_margins(item, flex.row);
            auto_margins += (margins.start_auto ? 1U : 0U) + (margins.end_auto ? 1U : 0U);
        }
        if (auto_margins == 0) {
            return false;
        }
        const float share = free / static_cast<float>(auto_margins);
        for (NodeIndex item = line; item != end; item = following_box(item)) {
            const AxisMargins margins = axis_margins(item, flex.row);
            *margins.start += margins.start_auto ? share : 0.0F;
            *margins.end += margins.end_auto ? share : 0.0F;
        }
        return true;
    }

    // Places the items of a line on the main axis: auto margins first, then
    // justify-content (CSS Flexbox 1, section 9.5).
    void place_main(const FlexContext& flex, NodeIndex line) noexcept {
        const NodeIndex end = scratch_[line].line_end;
        const float free = flex.main_size - line_main_size(flex, line, end, false);
        std::uint32_t count = 0;
        for (NodeIndex item = line; item != end; item = following_box(item)) {
            ++count;
        }
        Distribution distribution{.offset = 0.0F, .between = 0.0F};
        if (free <= 0.0F || !share_auto_margins(flex, line, free)) {
            const Alignment justify = fallback(styles_[flex.container].justify_content, free);
            distribution = distribute(main_alignment(justify, flex.row, flex.reverse), free, count);
        }
        const LayoutBox& container = boxes_[flex.container];
        const float origin = flex.row ? container.border.left + container.padding.left
                                      : container.border.top + container.padding.top;
        float position = distribution.offset;
        for (NodeIndex item = line; item != end; item = following_box(item)) {
            const AxisMargins margins = axis_margins(item, flex.row);
            LayoutBox& box = boxes_[item];
            const float size = flex.row ? box.width : box.height;
            position += flex.reverse ? *margins.end : *margins.start;
            const float logical = flex.reverse ? flex.main_size - position - size : position;
            (flex.row ? box.x : box.y) = origin + logical;
            position += size + (flex.reverse ? *margins.start : *margins.end) + flex.main_gap +
                        distribution.between;
        }
    }

    // The place of an item in its line on the cross axis, from the start of
    // the line to its margin box: auto margins first, then align-self (CSS
    // Flexbox 1, section 9.6). `last_descent` is the largest bottom margin
    // of the items that align their last baselines.
    float cross_offset(const FlexContext& flex, NodeIndex item, NodeIndex line,
                       float last_descent) noexcept {
        const LayoutBox& box = boxes_[item];
        const AxisMargins margins = axis_margins(item, !flex.row);
        const float size = flex.row ? box.height : box.width;
        const float line_cross = scratch_[line].line_cross;
        const float free = line_cross - size - *margins.start - *margins.end;
        if (free > 0.0F && (margins.start_auto || margins.end_auto)) {
            const float share = margins.start_auto && margins.end_auto ? free * half : free;
            *margins.start += margins.start_auto ? share : 0.0F;
            *margins.end += margins.end_auto ? share : 0.0F;
            return 0.0F;
        }
        if (aligns_baseline(flex.container, item, Alignment::baseline)) {
            return scratch_[line].line_baseline - box.margin.top - first_baseline_of(item);
        }
        if (aligns_baseline(flex.container, item, Alignment::last_baseline)) {
            return line_cross - last_descent - box.margin.top - last_baseline_of(item);
        }
        // start, end, self-start and self-end follow the writing mode, so
        // wrap-reverse does not change their side.
        switch (item_alignment(flex.container, item)) {
        // A column has no baselines to align, so last baseline falls back
        // to flex-end, as in Chrome.
        case Alignment::flex_end:
        case Alignment::last_baseline:
            return free;
        case Alignment::start:
        case Alignment::self_start:
            return flex.wrap_reverse ? free : 0.0F;
        case Alignment::end:
        case Alignment::self_end:
            return flex.wrap_reverse ? 0.0F : free;
        case Alignment::center:
            return free * half;
        default:
            return 0.0F;
        }
    }

    // Places the items of a line on the cross axis. wrap-reverse starts the
    // lines and the items at the cross end.
    void place_cross(const FlexContext& flex, NodeIndex line, float container_cross) noexcept {
        const LayoutBox& container = boxes_[flex.container];
        const float origin = flex.row ? container.border.top + container.padding.top
                                      : container.border.left + container.padding.left;
        // The last baselines are at the bottom of the border boxes.
        float last_descent = 0.0F;
        for (NodeIndex item = line; item != scratch_[line].line_end; item = following_box(item)) {
            if (aligns_baseline(flex.container, item, Alignment::last_baseline)) {
                const LayoutBox& box = boxes_[item];
                last_descent =
                    std::max(last_descent, box.height - last_baseline_of(item) + box.margin.bottom);
            }
        }
        for (NodeIndex item = line; item != scratch_[line].line_end; item = following_box(item)) {
            const float offset = cross_offset(flex, item, line, last_descent);
            LayoutBox& box = boxes_[item];
            const float size = flex.row ? box.height : box.width;
            // With wrap-reverse, the cross start is the bottom or the right
            // side, so the margin on that side comes first.
            const float start_margin = flex.row ? box.margin.top : box.margin.left;
            const float end_margin = flex.row ? box.margin.bottom : box.margin.right;
            const float position = scratch_[line].line_position +
                                   (flex.wrap_reverse ? end_margin : start_margin) + offset;
            const float logical = flex.wrap_reverse ? container_cross - position - size : position;
            (flex.row ? box.y : box.x) = origin + logical;
        }
    }

    // Sets the sizes of the tracks of a grid on one axis before size_tracks().
    // A percentage of an indefinite `basis` acts as auto (CSS Grid 1, section
    // 7.2.1).
    static void prepare_tracks(std::span<GridTrack> tracks, const Style& style,
                               float basis) noexcept {
        for (GridTrack& track : tracks) {
            const Length& min = track.size.min;
            const Length& max = track.size.max;
            TrackMin min_kind = TrackMin::automatic;
            if (is_definite(min, basis)) {
                min_kind = TrackMin::fixed;
            } else if (min.type == LengthType::min_content) {
                min_kind = TrackMin::min_content;
            } else if (min.type == LengthType::max_content) {
                min_kind = TrackMin::max_content;
            }
            TrackMax max_kind = TrackMax::automatic;
            const bool fit_content = track.size.kind == TrackSizeKind::fit_content;
            if (is_definite(max, basis)) {
                max_kind = fit_content ? TrackMax::fit_content : TrackMax::fixed;
            } else if (max.type == LengthType::fraction) {
                max_kind = TrackMax::fraction;
            } else if (max.type == LengthType::min_content) {
                max_kind = TrackMax::min_content;
            } else if (max.type == LengthType::max_content || fit_content) {
                max_kind = TrackMax::max_content;
            }
            set_track(track, min_kind, std::max(resolve(min, basis, style), 0.0F), max_kind,
                      max_kind == TrackMax::fraction ? max.value
                                                     : std::max(resolve(max, basis, style), 0.0F));
        }
    }

    // The size of an item with its margins, from the smallest size of its
    // content on the axis, for tracks that ask for the automatic minimum (CSS
    // Grid 1, section 6.6). `fixed` is true for an item with a size of its own.
    // `edges` are the margins, borders and paddings, and `space` is the space
    // that item.min_content has for the baseline.
    [[nodiscard]] float item_minimum(const GridItem& item, GridAxis axis,
                                     std::span<const GridTrack> tracks, float gap, bool fixed,
                                     const SizeLimits& limits, float edges,
                                     float space = 0.0F) const noexcept {
        const Style& style = styles_[item.node];
        if (fixed) {
            return item.min_content;
        }
        const bool in_automatic = std::ranges::any_of(tracks, [](const GridTrack& track) noexcept {
            return track.min == TrackMin::automatic;
        });
        const bool in_fraction = std::ranges::any_of(
            tracks, [](const GridTrack& track) noexcept { return track.is_fraction(); });
        const Length& min_size = axis == GridAxis::columns ? style.min_width : style.min_height;
        if (!min_size.is_auto() || is_scroll_container(item.node) || !in_automatic ||
            (in_fraction && tracks.size() > 1)) {
            // A min height from the content counts as 0 here, as in Chrome.
            return (axis == GridAxis::rows && min_size.is_content_size() ? 0.0F : limits.min) +
                   edges;
        }
        // Not more than the largest size of its tracks, when they have one.
        float largest = gap * static_cast<float>(tracks.size() - 1);
        for (const GridTrack& track : tracks) {
            largest += track.max == TrackMax::fixed ? track.limit : no_limit;
        }
        return std::min(item.min_content, std::max(largest, edges + space));
    }

    // True for a size that is also the smallest size of an item, for
    // item_minimum().
    [[nodiscard]] static bool gives_minimum(const Length& size) noexcept {
        return size.type == LengthType::pixels || size.type == LengthType::min_content ||
               size.type == LengthType::max_content;
    }

    // Finds the sizes of the columns of a grid, and gives their sum with the
    // gaps. `content_width` is the space for them, or indefinite. With
    // `has_rows`, the rows have their places, and an item with a ratio gets its
    // width from its height.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float size_columns(NodeIndex index, GridSpace space, float content_width,
                       bool has_rows = false) noexcept {
        const Style& style = styles_[index];
        const Grid& grid = grid_of(index);
        const std::span<GridTrack> tracks = grids_->tracks(grid, GridAxis::columns);
        const float gap = gap_of(style.column_gap, content_width, style);
        prepare_tracks(tracks, style, content_width);
        for (GridItem& item : grids_->items(grid)) {
            const std::span<GridTrack> spanned = tracks_of(tracks, item.columns);
            const NeededSizes needed = needed_sizes(spanned, space);
            if (!boxes_[item.node].displayed) {
                continue;
            }
            WidthSpace heights;
            if (has_rows && has_ratio(item.node)) {
                heights.height = cell_of(grid, item, GridAxis::rows).size;
                const Style& item_style = styles_[item.node];
                heights.filled_height = filled_height(
                    index, item.node, heights.height,
                    vertical(border_of(item_style)) + vertical(padding_of(item_style, indefinite)) +
                        vertical(margin_of(item_style, indefinite)),
                    true);
            }
            if (needed.minimum || needed.min_content) {
                item.min_content = outer_intrinsic_width(item.node, false, heights);
            }
            if (needed.max_content) {
                item.max_content = outer_intrinsic_width(item.node, true, heights);
            }
            if (needed.minimum) {
                item.minimum = column_minimum(item, spanned, gap);
            }
        }
        size_tracks(tracks, grids_->items(grid), grids_->order(grid),
                    TrackSizing{
                        .axis = GridAxis::columns,
                        .space = space,
                        .available = content_width,
                        .gap = gap,
                        .stretch = stretches_tracks(style.justify_content),
                    });
        return total_size(tracks, gap);
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float column_minimum(const GridItem& item, std::span<const GridTrack> tracks,
                         float gap) noexcept {
        const Style& style = styles_[item.node];
        const Edges border = border_of(style);
        const Edges padding = padding_of(style, indefinite);
        const float edges = horizontal(border) + horizontal(padding);
        const WidthSpace space{
            .width = indefinite,
            .height = indefinite,
            .available = 0.0F,
            .auto_width = AutoWidth::fit,
            .horizontal_edges = edges,
            .vertical_edges = vertical(border) + vertical(padding),
        };
        return item_minimum(item, GridAxis::columns, tracks, gap, gives_minimum(style.width),
                            width_limits(item.node, space, indefinite),
                            edges + horizontal(margin_of(style, indefinite)));
    }

    // True when the auto tracks take the free space (CSS Grid 1, section 12.8).
    [[nodiscard]] static bool stretches_tracks(Alignment alignment) noexcept {
        return alignment == Alignment::normal || alignment == Alignment::stretch;
    }

    // Finds the sizes of the rows of a grid whose columns have their places,
    // and gives their sum with the gaps. `content_height` is the space for
    // them, or indefinite; then `limits` are the limits of the height.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float size_rows(NodeIndex index, float content_height, SizeLimits limits) noexcept {
        const Style& style = styles_[index];
        const Grid& grid = grid_of(index);
        const std::span<GridTrack> tracks = grids_->tracks(grid, GridAxis::rows);
        const float gap = gap_of(style.row_gap, content_height, style);
        const GridSpace space =
            content_height >= 0.0F ? GridSpace::definite : GridSpace::indefinite;
        prepare_tracks(tracks, style, content_height);
        bool has_baselines = false;
        for (GridItem& item : grids_->items(grid)) {
            const std::span<GridTrack> spanned = tracks_of(tracks, item.rows);
            const NeededSizes needed = needed_sizes(spanned, space);
            if (!boxes_[item.node].displayed) {
                continue;
            }
            item.aligns_baseline = has_baseline_alignment(index, item.node);
            if (item.aligns_baseline || needed.minimum || needed.min_content ||
                needed.max_content) {
                measure_row_item(index, item, spanned, gap);
            }
            item.aligns_baseline =
                item.aligns_baseline &&
                (has_line_baseline(item.node) || !has_percent_height(styles_[item.node]) ||
                 has_fixed_sizes(spanned));
            if (item.aligns_baseline) {
                has_baselines = true;
                item.baseline = item_baseline(index, item.node);
                float& baseline = track_baseline(index, item);
                baseline = std::max(baseline, item.baseline);
            }
        }
        if (has_baselines) {
            add_baseline_space(index, gap);
        }
        size_tracks(tracks, grids_->items(grid), grids_->order(grid),
                    TrackSizing{
                        .axis = GridAxis::rows,
                        .space = space,
                        .available = content_height,
                        .min_size = limits.min,
                        .max_size = limits.max,
                        .gap = gap,
                        .stretch = stretches_tracks(style.align_content),
                    });
        return total_size(tracks, gap);
    }

    // The start and the size of the tracks of an item, which have their places.
    struct GridCell {
        float start;
        float size;
    };

    [[nodiscard]] GridCell cell_of(const Grid& grid, const GridItem& item,
                                   GridAxis axis) const noexcept {
        const std::span<GridTrack> tracks = tracks_of(grids_->tracks(grid, axis), item.range(axis));
        const float start = tracks.front().position;
        return GridCell{
            .start = start,
            .size = tracks.back().position + tracks.back().base - start,
        };
    }

    // The height of an item with its margins, at the width that its columns
    // give it.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void measure_row_item(NodeIndex container, GridItem& item, std::span<const GridTrack> tracks,
                          float gap) noexcept {
        const GridCell columns = cell_of(grid_of(container), item, GridAxis::columns);
        const float content_width = cell_item_width(container, item.node, columns.size, indefinite);
        const LayoutBox& box = boxes_[item.node];
        const float edges = vertical(box.border) + vertical(box.padding);
        const HeightSizes sizes = height_sizes(item.node, content_width, indefinite);
        // The baseline needs the places of the content.
        const Pass pass = item.aligns_baseline ? Pass::final_layout : Pass::measure;
        float height = sizes.definite;
        if (height < 0.0F) {
            const ContentResult content =
                layout_content(item.node, content_width, indefinite, sizes.limits, pass);
            height = sizes.limits.clamp(content.content_height);
        } else if (pass == Pass::final_layout) {
            layout_content(item.node, content_width, height, sizes.limits);
        }
        boxes_[item.node].height = height + edges;
        item.min_content = height + edges + vertical(box.margin);
        item.max_content = item.min_content;
        item.minimum = row_minimum(item, tracks, gap, 0.0F);
    }

    // item_minimum() for the rows of an item that has its width.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float row_minimum(const GridItem& item, std::span<const GridTrack> tracks, float gap,
                      float space) noexcept {
        const LayoutBox& box = boxes_[item.node];
        const float content_width = box.width - horizontal(box.border) - horizontal(box.padding);
        return item_minimum(
            item, GridAxis::rows, tracks, gap, gives_minimum(styles_[item.node].height),
            height_sizes(item.node, content_width, indefinite).limits,
            vertical(box.border) + vertical(box.padding) + vertical(box.margin), space);
    }

    // True when an item has the alignment that aligns its baseline with the
    // other items of its row (CSS Grid 1, section 10.6).
    [[nodiscard]] bool has_baseline_alignment(NodeIndex container, NodeIndex item) const noexcept {
        const Alignment alignment = cell_alignment(container, item, GridAxis::rows);
        return (alignment == Alignment::baseline || alignment == Alignment::last_baseline) &&
               !has_auto_margin(styles_[item], GridAxis::rows);
    }

    [[nodiscard]] bool uses_last_baseline(NodeIndex container, NodeIndex item) const noexcept {
        return cell_alignment(container, item, GridAxis::rows) == Alignment::last_baseline;
    }

    // True for an item with a baseline of its own. The baseline of another item
    // is the bottom of its box. Then an item whose height is a part of the size
    // of its rows does not align its baseline, when that size comes from the
    // items.
    [[nodiscard]] bool has_line_baseline(NodeIndex item) const noexcept {
        return scratch_[item].layout_result.first_baseline != no_baseline;
    }

    [[nodiscard]] static bool has_percent_height(const Style& style) noexcept {
        return style.height.has_percent() || style.min_height.has_percent() ||
               style.max_height.has_percent();
    }

    [[nodiscard]] static bool has_fixed_sizes(std::span<const GridTrack> tracks) noexcept {
        return std::ranges::all_of(tracks, [](const GridTrack& track) noexcept {
            return track.min == TrackMin::fixed && track.max == TrackMax::fixed;
        });
    }

    // The distance from the top of the margin box of an item to its first
    // baseline, or from the bottom to its last baseline.
    [[nodiscard]] float item_baseline(NodeIndex container, NodeIndex item) const noexcept {
        const LayoutBox& box = boxes_[item];
        return uses_last_baseline(container, item)
                   ? box.margin.bottom + box.height - last_baseline_of(item)
                   : box.margin.top + first_baseline_of(item);
    }

    // The baseline of the row that an item aligns to: its first row, or its
    // last one for last baseline.
    [[nodiscard]] float& track_baseline(NodeIndex container, const GridItem& item) const noexcept {
        const std::span<GridTrack> rows =
            tracks_of(grids_->tracks(grid_of(container), GridAxis::rows), item.rows);
        return uses_last_baseline(container, item.node) ? rows.back().last_baseline
                                                        : rows.front().first_baseline;
    }

    // Makes the items that align their baselines larger by the space over or
    // under them, for the sizes of the rows.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void add_baseline_space(NodeIndex container, float gap) noexcept {
        const Grid& grid = grid_of(container);
        for (GridItem& item : grids_->items(grid)) {
            if (boxes_[item.node].displayed && item.aligns_baseline) {
                const float space = track_baseline(container, item) - item.baseline;
                item.min_content += space;
                item.max_content += space;
                item.minimum = row_minimum(
                    item, tracks_of(grids_->tracks(grid, GridAxis::rows), item.rows), gap, space);
            }
        }
    }

    // The baselines of a grid from the top of its border box (CSS Grid 1,
    // section 10.6): the one that the items align to in the first or the last
    // row with items, else the one of the item that starts first or ends last.
    void set_grid_baselines(NodeIndex container, ContentResult& result) const noexcept {
        const Grid& grid = grid_of(container);
        const GridItem* first = nullptr;
        const GridItem* last = nullptr;
        const auto start = [](const GridItem& item) noexcept {
            return std::array{item.rows.first, item.columns.first};
        };
        const auto end = [](const GridItem& item) noexcept {
            return std::array{item.rows.end(), item.columns.end()};
        };
        for (const GridItem& item : grids_->items(grid)) {
            if (!boxes_[item.node].displayed) {
                continue;
            }
            if (first == nullptr || start(item) < start(*first)) {
                first = &item;
            }
            if (last == nullptr || end(item) > end(*last)) {
                last = &item;
            }
        }
        if (first == nullptr) {
            return;
        }
        const std::span<const GridTrack> rows = grids_->tracks(grid, GridAxis::rows);
        const LayoutBox& box = boxes_[container];
        const float top = box.border.top + box.padding.top;
        const auto first_of = [top](const GridTrack& row) noexcept {
            return row.first_baseline != no_track_baseline ? top + row.position + row.first_baseline
                                                           : no_baseline;
        };
        const auto last_of = [top](const GridTrack& row) noexcept {
            return row.last_baseline != no_track_baseline
                       ? top + row.position + row.base - row.last_baseline
                       : no_baseline;
        };
        const auto choose = [](float wanted, float other, float item) noexcept {
            const float second = other != no_baseline ? other : item;
            return wanted != no_baseline ? wanted : second;
        };
        const GridTrack& first_track = rows[first->rows.first];
        const GridTrack& last_track = rows[last->rows.end() - 1];
        result.first_baseline = choose(first_of(first_track), last_of(first_track),
                                       boxes_[first->node].y + first_baseline_of(first->node));
        result.last_baseline = choose(last_of(last_track), first_of(last_track),
                                      boxes_[last->node].y + last_baseline_of(last->node));
    }

    // The alignment of an item in its cell. Text has the values of its parent,
    // where auto is the one of the container.
    [[nodiscard]] Alignment cell_alignment(NodeIndex container, NodeIndex item,
                                           GridAxis axis) const noexcept {
        const bool columns = axis == GridAxis::columns;
        const Alignment self = columns ? styles_[item].justify_self : styles_[item].align_self;
        if (self != Alignment::auto_value && nodes_[item].kind == NodeKind::element) {
            return self;
        }
        return columns ? styles_[container].justify_items : styles_[container].align_items;
    }

    // The place of a box with `free` space around it.
    [[nodiscard]] static float aligned_offset(Alignment alignment, float free) noexcept {
        switch (alignment) {
        case Alignment::center:
            return free * half;
        case Alignment::end:
        case Alignment::flex_end:
        case Alignment::self_end:
        case Alignment::right:
        case Alignment::last_baseline:
            return free;
        default:
            return 0.0F;
        }
    }

    [[nodiscard]] static bool has_auto_margin(const Style& style, GridAxis axis) noexcept {
        return axis == GridAxis::columns
                   ? style.margin[side_left].is_auto() || style.margin[side_right].is_auto()
                   : style.margin[side_top].is_auto() || style.margin[side_bottom].is_auto();
    }

    // What an auto size of an item does in its cell. normal is like stretch,
    // but the ratio of the box comes first (CSS Grid 1, section 6.2).
    [[nodiscard]] AutoWidth cell_behavior(NodeIndex container, NodeIndex item,
                                          GridAxis axis) const noexcept {
        if (has_auto_margin(styles_[item], axis)) {
            return AutoWidth::fit;
        }
        switch (cell_alignment(container, item, axis)) {
        case Alignment::normal:
            return AutoWidth::fill;
        case Alignment::stretch:
            return AutoWidth::stretch_only;
        default:
            return AutoWidth::fit;
        }
    }

    [[nodiscard]] bool has_ratio(NodeIndex index) const noexcept {
        return ratio_of(index, 0.0F, 0.0F).exists();
    }

    // The content height that an item with a ratio takes from its cell and that
    // gives its width, or indefinite. With normal, that is only for an item
    // whose width does not fill the cell (`fits_width`). `edges` are the
    // margins, borders and paddings.
    [[nodiscard]] float filled_height(NodeIndex container, NodeIndex item, float cell_height,
                                      float edges, bool fits_width) const noexcept {
        const AutoWidth behavior = cell_behavior(container, item, GridAxis::rows);
        if (cell_height < 0.0F || !styles_[item].height.is_auto() ||
            (behavior != AutoWidth::stretch_only &&
             (behavior != AutoWidth::fill || !fits_width || is_replaced(item)))) {
            return indefinite;
        }
        return std::max(cell_height - edges, 0.0F);
    }

    // Sets the edges and the width of an item in a cell, and gives its content
    // width. The height of the cell can be indefinite.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float cell_item_width(NodeIndex container, NodeIndex item, float cell_width,
                          float cell_height) noexcept {
        const Style& style = styles_[item];
        LayoutBox& box = boxes_[item];
        box.border = border_of(style);
        box.padding = padding_of(style, cell_width);
        box.margin = margin_of(style, cell_width);
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const AutoWidth behavior = cell_behavior(container, item, GridAxis::columns);
        const float content_width = used_width(
            item,
            WidthSpace{
                .width = cell_width,
                .height = cell_height,
                .available = cell_width - horizontal(box.margin) - edges,
                .auto_width = behavior,
                .horizontal_edges = edges,
                .vertical_edges = vertical_edges,
                .filled_height = filled_height(container, item, cell_height,
                                               vertical_edges + vertical(box.margin),
                                               behavior == AutoWidth::fit),
                .fills_cell = cell_behavior(container, item, GridAxis::rows) == AutoWidth::fill,
            });
        box.width = content_width + edges;
        return content_width;
    }

    // Lays out an item in its cell (CSS Grid 1, section 6.2).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void layout_grid_item(NodeIndex container, const GridItem& item) noexcept {
        const GridCell columns = cell_of(grid_of(container), item, GridAxis::columns);
        const GridCell rows = cell_of(grid_of(container), item, GridAxis::rows);
        const Style& style = styles_[item.node];
        const float content_width = cell_item_width(container, item.node, columns.size, rows.size);
        LayoutBox& box = boxes_[item.node];
        const float edges = vertical(box.border) + vertical(box.padding);
        const AutoWidth behavior = cell_behavior(container, item.node, GridAxis::rows);
        const bool stretches =
            style.height.is_auto() &&
            (behavior == AutoWidth::stretch_only ||
             (behavior == AutoWidth::fill && !is_replaced(item.node) &&
              !ratio_of(item.node, horizontal(box.border) + horizontal(box.padding), edges)
                   .exists()));
        float height = indefinite;
        SizeLimits limits{};
        if (stretches) {
            const float filled = std::max(rows.size - vertical(box.margin) - edges, 0.0F);
            limits = height_limits(item.node, content_width, rows.size, filled);
            height = std::max(limits.clamp(filled), 0.0F);
        } else {
            const HeightSizes sizes = height_sizes(item.node, content_width, rows.size);
            limits = sizes.limits;
            height = sizes.definite;
        }
        const ContentResult content = layout_content(item.node, content_width, height, limits);
        box.height = (height >= 0.0F ? height : limits.clamp(content.content_height)) + edges;
    }

    // Lays out an item in its cell and places it there. Auto margins take the
    // free space (CSS Grid 1, section 10.1).
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void place_grid_item(NodeIndex container, const GridItem& item) noexcept {
        layout_grid_item(container, item);
        const GridCell columns = cell_of(grid_of(container), item, GridAxis::columns);
        const GridCell rows = cell_of(grid_of(container), item, GridAxis::rows);
        const LayoutBox& outer = boxes_[container];
        LayoutBox& box = boxes_[item.node];
        box.x = outer.border.left + outer.padding.left + columns.start +
                offset_in_cell(container, item.node, GridAxis::columns, columns.size);
        box.y = outer.border.top + outer.padding.top + rows.start +
                (item.aligns_baseline
                     ? baseline_offset(container, item, rows.size)
                     : offset_in_cell(container, item.node, GridAxis::rows, rows.size));
    }

    // Finds the baselines of the rows again when an item has a height that is a
    // part of the size of its rows. The rows keep their sizes, as in Chrome.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    void update_baselines(NodeIndex container) noexcept {
        const Grid& grid = grid_of(container);
        const std::span<GridItem> items = grids_->items(grid);
        const auto depends = [this](const GridItem& item) noexcept {
            return item.aligns_baseline && has_percent_height(styles_[item.node]);
        };
        if (std::ranges::none_of(items, depends)) {
            return;
        }
        for (GridTrack& row : grids_->tracks(grid, GridAxis::rows)) {
            row.first_baseline = no_track_baseline;
            row.last_baseline = no_track_baseline;
        }
        for (GridItem& item : items) {
            if (depends(item)) {
                layout_grid_item(container, item);
                item.baseline = item_baseline(container, item.node);
            }
            if (item.aligns_baseline) {
                float& baseline = track_baseline(container, item);
                baseline = std::max(baseline, item.baseline);
            }
        }
    }

    // The place of the border box of an item that aligns its baseline, from the
    // top of its cell.
    [[nodiscard]] float baseline_offset(NodeIndex container, const GridItem& item,
                                        float cell_size) const noexcept {
        const LayoutBox& box = boxes_[item.node];
        const float space = track_baseline(container, item) - item.baseline;
        return uses_last_baseline(container, item.node)
                   ? cell_size - space - box.margin.bottom - box.height
                   : space + box.margin.top;
    }

    // The place of the border box of an item from the start of its cell. Auto
    // margins take the free space first.
    float offset_in_cell(NodeIndex container, NodeIndex item, GridAxis axis,
                         float cell_size) noexcept {
        const bool columns = axis == GridAxis::columns;
        const LayoutBox& box = boxes_[item];
        const AxisMargins margins = axis_margins(item, columns);
        const float free =
            cell_size - (columns ? box.width : box.height) - *margins.start - *margins.end;
        if (margins.start_auto || margins.end_auto) {
            const float share =
                std::max(free, 0.0F) * (margins.start_auto && margins.end_auto ? half : 1.0F);
            *margins.start += margins.start_auto ? share : 0.0F;
            *margins.end += margins.end_auto ? share : 0.0F;
            return *margins.start;
        }
        const Alignment alignment = cell_alignment(container, item, axis);
        // An item that cannot align its last baseline does not go over the start.
        return *margins.start + (alignment == Alignment::last_baseline
                                     ? std::max(free, 0.0F)
                                     : aligned_offset(alignment, free));
    }

    // Places the tracks of one axis in the content box with justify-content or
    // align-content (CSS Grid 1, section 10.5). Gives the end of the last one.
    static float place_tracks(std::span<GridTrack> tracks, Alignment alignment, bool row,
                              float size, float gap) noexcept {
        const float free = size - total_size(tracks, gap);
        const Distribution distribution =
            distribute(main_alignment(fallback(alignment, free), row, false), free,
                       static_cast<std::uint32_t>(tracks.size()));
        float position = distribution.offset;
        float end = 0.0F;
        for (GridTrack& track : tracks) {
            track.position = position;
            end = position + track.base;
            position = end + gap + distribution.between;
        }
        return end;
    }

    // The sizes of a grid on the vertical axis.
    struct GridHeights {
        // The sum of the rows and the gaps before the grid has its height.
        float rows;
        // The content height.
        float content;
    };

    // The size of a track for the number of repeats (CSS Grid 1, section
    // 7.2.3.2): its largest size when that is a length, but not less than its
    // smallest size. Chrome has sizes in parts of 1/64 px, and the rest of each
    // track makes space for the next one.
    [[nodiscard]] static float repeated_size(const TrackSize& size, float basis,
                                             const Style& style) noexcept {
        float result = 0.0F;
        for (const Length& length : {size.min, size.max}) {
            if (is_definite(length, basis)) {
                result = std::max(result, to_layout_units(resolve(length, basis, style)));
            }
        }
        return result;
    }

    [[nodiscard]] static float to_layout_units(float value) noexcept {
        constexpr float units = 64.0F;
        // A value that is a whole number of units stays the same.
        constexpr float rounding = 0.01F;
        return floor_pixels((value * units) + rounding) / units;
    }

    // How many times auto-fill or auto-fit repeats in a content box of `size`,
    // or with an indefinite size, inside its limits (CSS Grid 1, section
    // 7.2.3.2). Then percentages are of the smallest size, as in Chrome.
    [[nodiscard]] static std::int32_t repeats_in(std::span<const TrackListItem> list,
                                                 const Length& gap_size, float size,
                                                 SizeLimits limits, const Style& style) noexcept {
        const std::int32_t most = max_repeats(list);
        if (most <= 1) {
            return 1;
        }
        const float basis = size >= 0.0F ? size : limits.min;
        const float gap = to_layout_units(gap_of(gap_size, basis, style));
        // The sizes of the tracks with their gaps.
        float repeated = 0.0F;
        float others = 0.0F;
        for (std::size_t index = 0; index < list.size();) {
            const std::size_t part = std::max<std::size_t>(list[index].repeat_size, 1);
            const bool fits = list[index].repeats_to_fit();
            float sum = 0.0F;
            for (const TrackListItem& item : list.subspan(index, part)) {
                const float track = repeated_size(item.size, basis, style);
                sum += (fits ? std::max(track, 1.0F) : track) + gap;
            }
            if (fits) {
                repeated = sum;
            } else {
                others += sum * std::max(static_cast<float>(list[index].repeat_count), 1.0F);
            }
            index += part;
        }
        const float largest = size >= 0.0F ? size : std::max(limits.max, limits.min);
        float count = 1.0F;
        if (largest < no_limit) {
            count = floor_pixels((to_layout_units(largest) + gap - others) / repeated);
        } else if (limits.min > 0.0F) {
            count = -floor_pixels(
                -to_layout_units((to_layout_units(limits.min) + gap - others) / repeated));
        }
        return static_cast<std::int32_t>(std::clamp(count, 1.0F, static_cast<float>(most)));
    }

    // The number of columns and rows of a grid with auto-fill or auto-fit whose
    // content box has these sizes, or an indefinite size inside its limits.
    [[nodiscard]] static GridRepeats find_repeats(const Style& style, float width,
                                                  SizeLimits widths, float height,
                                                  SizeLimits heights) noexcept {
        return GridRepeats{
            .columns = repeats_in(track_list(Property::grid_template_columns, style),
                                  style.column_gap, width, widths, style),
            .rows = repeats_in(track_list(Property::grid_template_rows, style), style.row_gap,
                               height, heights, style),
        };
    }

    // Finds the number of columns and rows of a grid with auto-fill or auto-fit
    // when its width comes from its content: its height and its limits can give
    // it. Another number changes the intrinsic widths.
    void set_content_repeats(NodeIndex index, const WidthSpace& space) noexcept {
        if (!is_grid(index) || !grid_of(index).repeats_to_fit) {
            return;
        }
        const Style& style = styles_[index];
        const SizeLimits heights = limits_of(style.min_height, style.max_height, space.height,
                                             space.vertical_edges, style);
        float height = space.filled_height;
        if (is_definite(style.height, space.height)) {
            height = specified_content(style.height, space.height, space.vertical_edges, style);
        }
        const GridRepeats repeats = find_repeats(
            style, indefinite,
            limits_of(style.min_width, style.max_width, space.width, space.horizontal_edges, style),
            height >= 0.0F ? heights.clamp(height) : indefinite, heights);
        Grid& grid = grid_of(index);
        if (repeats != grid.content_repeats) {
            grid.content_repeats = repeats;
            scratch_[index].min_content_width = indefinite;
            scratch_[index].max_content_width = indefinite;
        }
    }

    // Places the items of a grid with auto-fill or auto-fit in a content box of
    // these sizes. The limits are those of an indefinite height. The other
    // grids have their places.
    void place_repeats(NodeIndex index, float content_width, float content_height,
                       SizeLimits limits) noexcept {
        if (!grid_of(index).repeats_to_fit) {
            return;
        }
        const Style& style = styles_[index];
        if (limits.min == limits.max) {
            // Equal limits can be the height that a flex container gives to its
            // item. It does not change the number of rows, as in Chrome.
            const LayoutBox& box = boxes_[index];
            limits = limits_of(style.min_height, style.max_height, indefinite,
                               vertical(box.border) + vertical(box.padding), style);
        }
        // The height of the content does not change its number of rows.
        limits.min = style.min_height.is_content_size() ? 0.0F : limits.min;
        limits.max = style.max_height.is_content_size() ? no_limit : limits.max;
        grids_->place(grid_of(index),
                      find_repeats(style, content_width, SizeLimits{.min = 0.0F, .max = no_limit},
                                   content_height, limits),
                      nodes_, styles_);
    }

    // The min-content or max-content width of a grid.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float grid_intrinsic_width(NodeIndex index, bool max_content) noexcept {
        const Style& style = styles_[index];
        const GridSpace space = max_content ? GridSpace::max_content : GridSpace::min_content;
        if (Grid& grid = grid_of(index); grid.repeats_to_fit) {
            grids_->place(grid, grid.content_repeats, nodes_, styles_);
        }
        const bool passes_twice = can_pass_twice(index);
        double_passes_ += passes_twice ? 1U : 0U;
        float width = size_columns(index, space, indefinite);
        if (passes_twice && needs_second_pass(index)) {
            const Grid& grid = grid_of(index);
            place_tracks(grids_->tracks(grid, GridAxis::columns), Alignment::normal, true, width,
                         gap_of(style.column_gap, indefinite, style));
            const float height =
                size_rows(index, indefinite, SizeLimits{.min = 0.0F, .max = no_limit});
            place_tracks(grids_->tracks(grid, GridAxis::rows), Alignment::normal, false, height,
                         gap_of(style.row_gap, indefinite, style));
            width = size_columns(index, space, indefinite, true);
        }
        double_passes_ -= passes_twice ? 1U : 0U;
        return width;
    }

    // Finds the sizes and the places of the columns and then of the rows of a
    // grid.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    GridHeights size_grid(NodeIndex index, float content_width, float content_height,
                          SizeLimits limits, bool has_rows) noexcept {
        const Style& style = styles_[index];
        Grid& grid = grid_of(index);
        const std::span<GridTrack> columns = grids_->tracks(grid, GridAxis::columns);
        const std::span<GridTrack> rows = grids_->tracks(grid, GridAxis::rows);
        size_columns(index, GridSpace::definite, content_width, has_rows);
        grid.end_x = place_tracks(columns, style.justify_content, true, content_width,
                                  gap_of(style.column_gap, content_width, style));
        const float rows_size = size_rows(index, content_height, limits);
        float height = content_height;
        if (content_height < 0.0F) {
            height = limits.clamp(rows_size);
            // Percentages and fr of the rows get their sizes from the height
            // that the first pass gives, as in Chrome.
            const bool depends = style.row_gap.has_percent() ||
                                 std::ranges::any_of(rows, [](const GridTrack& track) noexcept {
                                     return track.size.min.has_percent() ||
                                            track.size.max.has_percent() || track.is_fraction();
                                 });
            if (depends) {
                size_rows(index, height, limits);
            }
        }
        grid.end_y = place_tracks(rows, style.align_content, false, height,
                                  gap_of(style.row_gap, height, style));
        return GridHeights{.rows = rows_size, .content = height};
    }

    // True when the height of a row can change the width that an item needs,
    // and so the columns: for an item with a ratio (CSS Grid 1, section 12.1,
    // step 3).
    [[nodiscard]] bool needs_second_pass(NodeIndex index) const noexcept {
        const Grid& grid = grid_of(index);
        const std::span<GridTrack> tracks = grids_->tracks(grid, GridAxis::columns);
        return std::ranges::any_of(grids_->items(grid), [&](const GridItem& item) noexcept {
            const NeededSizes needed =
                needed_sizes(tracks_of(tracks, item.columns), GridSpace::definite);
            const Style& style = styles_[item.node];
            const bool height_matters = style.height.has_percent() ||
                                        style.min_height.has_percent() ||
                                        style.max_height.has_percent() ||
                                        filled_height(index, item.node, 0.0F, 0.0F, true) >= 0.0F;
            return (needed.minimum || needed.min_content || needed.max_content) && height_matters &&
                   boxes_[item.node].displayed && has_ratio(item.node);
        });
    }

    // True for a grid that has an item with a ratio, unless too many grids
    // around it have one.
    [[nodiscard]] bool can_pass_twice(NodeIndex index) const noexcept {
        return double_passes_ < max_double_passes && std::ranges::any_of(
                                                         grids_->items(grid_of(index)),
                                                         [this](const GridItem& item) noexcept {
                                                             return boxes_[item.node].displayed &&
                                                                    has_ratio(item.node);
                                                         });
    }

    // Lays out the content of a grid container (CSS Grid 1, section 12.1), and
    // gives its content height. Sets `rows_height` to the height of its rows. A
    // measure does not place the items.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float layout_grid(NodeIndex index, float content_width, float content_height, SizeLimits limits,
                      Pass pass, float& rows_height) noexcept {
        place_repeats(index, content_width, content_height, limits);
        // A flex container can give its item a height that counts as auto for
        // percentages: both limits. The rows still fill it, as in Chrome.
        if (content_height < 0.0F && limits.min == limits.max) {
            content_height = limits.min;
        }
        const bool passes_twice = can_pass_twice(index);
        double_passes_ += passes_twice ? 1U : 0U;
        const GridHeights heights = size_grid(index, content_width, content_height, limits, false);
        if (passes_twice && needs_second_pass(index)) {
            // The height of the grid stays, as in Chrome.
            size_grid(index, content_width, heights.content, limits, true);
        }
        double_passes_ -= passes_twice ? 1U : 0U;
        rows_height = heights.rows;
        if (pass == Pass::final_layout) {
            update_baselines(index);
            for (const GridItem& item : grids_->items(grid_of(index))) {
                if (boxes_[item.node].displayed) {
                    place_grid_item(index, item);
                }
            }
        }
        return content_height < 0.0F ? heights.rows : content_height;
    }

    std::span<const Node> nodes_;
    std::span<const Style> styles_;
    const InlineContent* content_;
    Viewport viewport_;
    std::span<LayoutBox> boxes_;
    std::span<LayoutScratch> scratch_;
    std::span<GlyphPlace> places_;
    std::span<const ReplacedSize> replaced_;
    // The grids of the document, or null when it has none.
    GridPlan* grids_;
    // How many grids around the current box can size their tracks twice (see
    // needs_second_pass()). In a tree of such grids, each level lays out its
    // items twice, so only a few levels can.
    std::uint32_t double_passes_ = 0;
    static constexpr std::uint32_t max_double_passes = 4;
    // The first absolute box that the viewport holds.
    NodeIndex viewport_absolute_ = no_node;
};

} // namespace

void compute_layout(std::span<const Node> nodes, std::span<const Style> styles,
                    const InlineContent* content, const Viewport& viewport,
                    std::span<LayoutBox> boxes, std::span<LayoutScratch> scratch,
                    std::span<GlyphPlace> places, std::span<const ReplacedSize> replaced,
                    GridPlan* grids) noexcept {
    LayoutEngine(nodes, styles, content, viewport, boxes, scratch, places, replaced, grids).run();
}

bool relayout_lines(std::span<const Node> nodes, std::span<const Style> styles,
                    const InlineContent& content, const Viewport& viewport,
                    std::span<LayoutBox> boxes, std::span<LayoutScratch> scratch,
                    std::span<GlyphPlace> places, std::span<const ReplacedSize> replaced,
                    std::span<const NodeIndex> containers) noexcept {
    // The containers are blocks with only text in them, so they need no grid.
    return LayoutEngine(nodes, styles, &content, viewport, boxes, scratch, places, replaced,
                        nullptr)
        .relayout(containers);
}

} // namespace rakit::ui
