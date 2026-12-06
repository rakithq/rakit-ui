#include "core/layout.hpp"

#include "core/dom.hpp"
#include "core/style.hpp"

#include <algorithm>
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
float resolve(Length length, float basis) noexcept {
    if (length.type == LengthType::pixels) {
        return length.value;
    }
    if (length.type == LengthType::percent && basis >= 0.0F) {
        return std::clamp(basis * length.value / hundred, -max_length, max_length);
    }
    return 0.0F;
}

// True when a size has a value in px: a length, or a percentage of a
// definite basis.
bool is_definite(Length length, float basis) noexcept {
    return length.type == LengthType::pixels ||
           (length.type == LengthType::percent && basis >= 0.0F);
}

// The size of a number with no sign. <cmath> is not one of the headers of
// the core.
float magnitude(float value) noexcept {
    return std::max(value, -value);
}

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
                 const Viewport& viewport, std::span<LayoutBox> boxes,
                 std::span<LayoutScratch> scratch) noexcept
        : nodes_(nodes), styles_(styles), viewport_(viewport), boxes_(boxes), scratch_(scratch) {}

    void run() noexcept {
        mark_boxes();
        layout_top_level();
        to_viewport_coordinates();
    }

  private:
    // Gives each element with a box `displayed`, and zero values to the
    // other nodes. A parent comes before its children in the nodes.
    void mark_boxes() noexcept {
        for (NodeIndex index = 0; index < nodes_.size(); ++index) {
            const Node& node = nodes_[index];
            const bool top_level = node.parent == no_node;
            const std::uint32_t depth = top_level ? 1 : scratch_[node.parent].depth + 1;
            scratch_[index] = LayoutScratch{};
            scratch_[index].depth = depth;
            boxes_[index] = LayoutBox{};
            // The content of a template has no box, as in a browser, also
            // when the template itself has one.
            boxes_[index].displayed =
                node.kind == NodeKind::element && styles_[index].display != Display::none &&
                depth <= max_layout_depth &&
                (top_level ||
                 (boxes_[node.parent].displayed && nodes_[node.parent].name_or_text != "template"));
        }
    }

    // The first node with a box, from `child` on in its parent.
    [[nodiscard]] NodeIndex next_box(NodeIndex child) const noexcept {
        while (child != no_node && !boxes_[child].displayed) {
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
            const NodeIndex parent = nodes_[index].parent;
            if (!boxes_[index].displayed || parent == no_node) {
                continue;
            }
            boxes_[index].x += boxes_[parent].x;
            boxes_[index].y += boxes_[parent].y;
        }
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
    [[nodiscard]] static Edges padding_of(const Style& style, float containing_width) noexcept {
        return Edges{
            .top = resolve(style.padding[side_top], containing_width),
            .right = resolve(style.padding[side_right], containing_width),
            .bottom = resolve(style.padding[side_bottom], containing_width),
            .left = resolve(style.padding[side_left], containing_width),
        };
    }

    // An auto margin is 0 here.
    [[nodiscard]] static Edges margin_of(const Style& style, float containing_width) noexcept {
        return Edges{
            .top = resolve(style.margin[side_top], containing_width),
            .right = resolve(style.margin[side_right], containing_width),
            .bottom = resolve(style.margin[side_bottom], containing_width),
            .left = resolve(style.margin[side_left], containing_width),
        };
    }

    // The limits of a content size from min and max sizes, which give a
    // border box size for box-sizing: border-box. A min size of auto is 0
    // here.
    [[nodiscard]] static SizeLimits limits_of(Length min_size, Length max_size, float basis,
                                              float edges, const Style& style) noexcept {
        const float to_content = style.box_sizing == BoxSizing::border_box ? edges : 0.0F;
        SizeLimits limits{.min = 0.0F, .max = no_limit};
        if (is_definite(max_size, basis)) {
            limits.max = std::max(resolve(max_size, basis) - to_content, 0.0F);
        }
        if (is_definite(min_size, basis)) {
            limits.min = std::max(resolve(min_size, basis) - to_content, 0.0F);
        }
        return limits;
    }

    // The content size from a width or height that has a value.
    [[nodiscard]] static float specified_content(Length size, float basis, float edges,
                                                 const Style& style) noexcept {
        const float value = resolve(size, basis);
        return std::max(style.box_sizing == BoxSizing::border_box ? value - edges : value, 0.0F);
    }

    // True when the box is the root of a block formatting context, so that
    // its margins do not collapse with the margins of its children.
    [[nodiscard]] bool is_formatting_root(NodeIndex index) const noexcept {
        const NodeIndex parent = nodes_[index].parent;
        return parent == no_node || styles_[parent].display == Display::flex ||
               styles_[index].display == Display::flex;
    }

    // Sets the width and the horizontal margins of a block in block flow
    // (CSS 2, section 10.3.3). Gives the content width.
    float block_width(NodeIndex index, float containing_width) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const bool auto_left = style.margin[side_left].is_auto();
        const bool auto_right = style.margin[side_right].is_auto();
        bool has_width = is_definite(style.width, containing_width);
        float content = has_width ? specified_content(style.width, containing_width, edges, style)
                                  : containing_width - horizontal(box.margin) - edges;
        const float limited =
            limits_of(style.min_width, style.max_width, containing_width, edges, style)
                .clamp(content);
        // A min or max size that changes an auto width acts as a width.
        has_width = has_width || limited != std::max(content, 0.0F);
        content = std::max(limited, 0.0F);
        if (has_width && (auto_left || auto_right)) {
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

    // Lays out a block-level box in block flow: its size, its edges and its
    // content. The parent gives it its place.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    BlockResult layout_block_level(NodeIndex index, float containing_width,
                                   float containing_height) noexcept {
        const Style& style = styles_[index];
        LayoutBox& box = boxes_[index];
        box.border = border_of(style);
        box.padding = padding_of(style, containing_width);
        box.margin = margin_of(style, containing_width);
        const float content_width = block_width(index, containing_width);
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const SizeLimits limits =
            limits_of(style.min_height, style.max_height, containing_height, vertical_edges, style);
        const bool has_height = is_definite(style.height, containing_height);
        const float definite_height =
            has_height ? limits.clamp(specified_content(style.height, containing_height,
                                                        vertical_edges, style))
                       : indefinite;

        const ContentResult content = layout_content(index, content_width, definite_height, limits);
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
        if (styles_[index].display == Display::flex) {
            result.content_height = layout_flex(index, content_width, content_height, limits);
            result.top = strut_of(box.margin.top);
            result.has_content = true;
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
        // The layout of the children changes only their own entries, so the
        // reference is still valid.
        LayoutScratch& saved = scratch_[index];
        saved.has_layout = true;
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
            .top = strut_of(container.margin.top),
            .bottom = MarginStrut(),
            .has_content = false,
        };
        float cursor = 0.0F;
        MarginStrut pending;
        for (NodeIndex child = first_box(index); child != no_node; child = following_box(child)) {
            const BlockResult block = layout_block_level(child, content_width, content_height);
            LayoutBox& box = boxes_[child];
            box.x = offset_x + box.margin.left;
            float top = 0.0F;
            if (!result.has_content && collapse_top) {
                // The margins go through the top of the container.
                result.top.add(block.top);
                if (block.through) {
                    result.top.add(block.bottom);
                } else {
                    result.has_content = true;
                    cursor = block.border_height;
                    pending = block.bottom;
                }
            } else {
                MarginStrut before = pending;
                before.add(block.top);
                top = cursor + before.size();
                if (block.through) {
                    pending = before;
                    pending.add(block.bottom);
                } else {
                    result.has_content = true;
                    cursor = top + block.border_height;
                    pending = block.bottom;
                }
            }
            box.y = offset_y + top;
        }
        result.content_height = cursor;
        result.bottom = pending;
        return result;
    }

    // The max-content or min-content width of the content box of a box with
    // no text: the widths of its children, side by side in a flex row, else
    // one over the other. Percentages of the width of the container count as
    // auto here, because the container width depends on this width.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float intrinsic_width(NodeIndex index, bool max_content) noexcept {
        const float cached =
            max_content ? scratch_[index].max_content_width : scratch_[index].min_content_width;
        if (cached >= 0.0F) {
            return cached;
        }
        const Style& style = styles_[index];
        const bool row = style.display == Display::flex && is_row(style.flex_direction);
        const bool side_by_side = row && (max_content || style.flex_wrap == FlexWrap::nowrap);
        float result = 0.0F;
        std::uint32_t count = 0;
        for (NodeIndex child = first_box(index); child != no_node; child = following_box(child)) {
            const float width = outer_intrinsic_width(child, max_content);
            result = side_by_side ? result + width : std::max(result, width);
            ++count;
        }
        if (side_by_side && count > 1 && style.column_gap.type == LengthType::pixels) {
            result += style.column_gap.value * static_cast<float>(count - 1);
        }
        (max_content ? scratch_[index].max_content_width : scratch_[index].min_content_width) =
            result;
        return result;
    }

    // The width that a child adds to the intrinsic width of its parent:
    // its border box and its margins. Percentages count as 0 or auto.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float outer_intrinsic_width(NodeIndex index, bool max_content) noexcept {
        const Style& style = styles_[index];
        const Edges border = border_of(style);
        const Edges padding = padding_of(style, indefinite);
        const Edges margin = margin_of(style, indefinite);
        const float edges = horizontal(border) + horizontal(padding);
        const float content = style.width.type == LengthType::pixels
                                  ? specified_content(style.width, indefinite, edges, style)
                                  : intrinsic_width(index, max_content);
        return limits_of(style.min_width, style.max_width, indefinite, edges, style)
                   .clamp(content) +
               edges + horizontal(margin);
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

    [[nodiscard]] Alignment item_alignment(const FlexContext& flex, NodeIndex item) const noexcept {
        const Alignment self = styles_[item].align_self;
        return self == Alignment::auto_value ? styles_[flex.container].align_items : self;
    }

    // True when an item takes the cross size of its line (CSS Flexbox 1,
    // section 9.4, step 11).
    [[nodiscard]] bool stretches(const FlexContext& flex, NodeIndex item) const noexcept {
        const Style& style = styles_[item];
        const Alignment alignment = item_alignment(flex, item);
        if (alignment != Alignment::normal && alignment != Alignment::stretch) {
            return false;
        }
        const Length cross = flex.row ? style.height : style.width;
        const float basis = flex.row ? flex.content_height : flex.content_width;
        const std::size_t start = flex.row ? side_top : side_left;
        const std::size_t end = flex.row ? side_bottom : side_right;
        return !is_definite(cross, basis) && !style.margin.at(start).is_auto() &&
               !style.margin.at(end).is_auto();
    }

    // True when an item aligns its baseline with the other items of its line
    // that have `alignment`. An item with no text has no baseline, so it
    // gets one at the bottom of its border box (CSS Flexbox 1, section 8.5).
    // Only a row aligns baselines; in a column, they act as flex-start.
    [[nodiscard]] bool aligns_baseline(const FlexContext& flex, NodeIndex item,
                                       Alignment alignment) const noexcept {
        const Style& style = styles_[item];
        return flex.row && item_alignment(flex, item) == alignment &&
               !style.margin[side_top].is_auto() && !style.margin[side_bottom].is_auto();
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
        const Style& style = styles_[item];
        const LayoutBox& box = boxes_[item];
        const float edges = horizontal(box.border) + horizontal(box.padding);
        const SizeLimits limits =
            limits_of(style.min_width, style.max_width, flex.content_width, edges, style);
        const float available = flex.content_width - horizontal(box.margin) - edges;
        if (is_definite(style.width, flex.content_width)) {
            return limits.clamp(specified_content(style.width, flex.content_width, edges, style));
        }
        if (flex.single_line && stretches(flex, item)) {
            return limits.clamp(std::max(available, 0.0F));
        }
        const float fit = std::min(intrinsic_width(item, true),
                                   std::max(intrinsic_width(item, false), available));
        return limits.clamp(fit);
    }

    // The content height of an item at its content width, with no definite
    // height.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float content_height_at(NodeIndex item, float width) noexcept {
        return layout_content(item, width, indefinite, SizeLimits{.min = 0.0F, .max = no_limit},
                              Pass::measure)
            .content_height;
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
        const float basis_reference = flex.row ? flex.content_width : flex.content_height;
        float base = 0.0F;
        if (is_definite(basis, basis_reference)) {
            base = specified_content(basis, basis_reference, edges, style);
        } else {
            base = flex.row ? intrinsic_width(item, true) : content_height_at(item, scratch.cross);
        }
        SizeLimits limits =
            flex.row ? limits_of(style.min_width, style.max_width, basis_reference, edges, style)
                     : limits_of(style.min_height, style.max_height, basis_reference, edges, style);
        const Length min_property = flex.row ? style.min_width : style.min_height;
        if (min_property.is_auto()) {
            // The automatic minimum size: the min-content size, but not more
            // than a main size that the item has (CSS Flexbox 1, section 4.5).
            float minimum =
                flex.row ? intrinsic_width(item, false) : content_height_at(item, scratch.cross);
            if (is_definite(main_property, basis_reference)) {
                minimum = std::min(minimum,
                                   specified_content(main_property, basis_reference, edges, style));
            }
            limits.min = std::min(minimum, limits.max);
        }
        scratch.flex_base = base;
        scratch.min_main = limits.min;
        scratch.max_main = limits.max;
        scratch.hypothetical_main = limits.clamp(base);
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
    [[nodiscard]] static float gap_of(Length gap, float basis) noexcept {
        return gap.type == LengthType::normal ? 0.0F : resolve(gap, basis);
    }

    // Lays out the content of a flex container (CSS Flexbox 1, section 9).
    // Gives the content height of the container.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    float layout_flex(NodeIndex index, float content_width, float content_height,
                      SizeLimits limits) noexcept {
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
                               row ? content_width : content_height),
            .cross_gap = gap_of(row ? style.row_gap : style.column_gap,
                                row ? content_height : content_width),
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
        const Style& style = styles_[item];
        LayoutBox& box = boxes_[item];
        LayoutScratch& scratch = scratch_[item];
        const float vertical_edges = vertical(box.border) + vertical(box.padding);
        const float horizontal_edges = horizontal(box.border) + horizontal(box.padding);
        const float target = scratch.target_main;
        if (flex.row) {
            const SizeLimits limits = limits_of(style.min_height, style.max_height,
                                                flex.content_height, vertical_edges, style);
            const float height =
                is_definite(style.height, flex.content_height)
                    ? limits.clamp(specified_content(style.height, flex.content_height,
                                                     vertical_edges, style))
                    : indefinite;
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
        // The largest distances from the baseline to the top and to the
        // bottom of the items that align their baselines.
        float ascent = 0.0F;
        float descent = 0.0F;
        for (NodeIndex item = line; item != scratch_[line].line_end; item = following_box(item)) {
            const LayoutBox& box = boxes_[item];
            if (aligns_baseline(flex, item, Alignment::baseline)) {
                ascent = std::max(ascent, box.margin.top + box.height);
                descent = std::max(descent, box.margin.bottom);
                continue;
            }
            cross = std::max(cross, scratch_[item].cross + cross_edges(flex, box) +
                                        cross_margins(flex, box));
        }
        scratch_[line].line_baseline = ascent;
        cross = std::max(cross, ascent + descent);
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
        const Style& style = styles_[item];
        LayoutBox& box = boxes_[item];
        LayoutScratch& scratch = scratch_[item];
        const float edges = cross_edges(flex, box);
        const SizeLimits limits =
            flex.row
                ? limits_of(style.min_height, style.max_height, flex.content_height, edges, style)
                : limits_of(style.min_width, style.max_width, flex.content_width, edges, style);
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
        if (aligns_baseline(flex, item, Alignment::baseline)) {
            return scratch_[line].line_baseline - box.margin.top - size;
        }
        if (aligns_baseline(flex, item, Alignment::last_baseline)) {
            return line_cross - last_descent - box.margin.top - size;
        }
        // start, end, self-start and self-end follow the writing mode, so
        // wrap-reverse does not change their side.
        switch (item_alignment(flex, item)) {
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
            if (aligns_baseline(flex, item, Alignment::last_baseline)) {
                last_descent = std::max(last_descent, boxes_[item].margin.bottom);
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

    std::span<const Node> nodes_;
    std::span<const Style> styles_;
    Viewport viewport_;
    std::span<LayoutBox> boxes_;
    std::span<LayoutScratch> scratch_;
};

} // namespace

void compute_layout(std::span<const Node> nodes, std::span<const Style> styles,
                    const Viewport& viewport, std::span<LayoutBox> boxes,
                    std::span<LayoutScratch> scratch) noexcept {
    LayoutEngine(nodes, styles, viewport, boxes, scratch).run();
}

} // namespace rakit::ui
