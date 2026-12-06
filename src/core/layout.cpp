#include "core/layout.hpp"

#include "core/dom.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <cstdint>
#include <span>

namespace rakit::ui {
namespace {

// A size that layout does not know yet, such as the height of a block with
// height: auto before its content.
constexpr float indefinite = -1.0F;
constexpr float hundred = 100.0F;
constexpr float half = 0.5F;

// Margins that collapse: the largest positive one and the most negative one
// (CSS 2, section 8.3.1).
struct MarginStrut {
    float positive = 0.0F;
    float negative = 0.0F;

    void add(float margin) noexcept {
        positive = std::max(positive, margin);
        negative = std::min(negative, margin);
    }
    void add(const MarginStrut& other) noexcept {
        positive = std::max(positive, other.positive);
        negative = std::min(negative, other.negative);
    }
    [[nodiscard]] float size() const noexcept { return positive + negative; }
};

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

// The result of the layout of the children of a block container.
struct ChildrenResult {
    float content_height;
    MarginStrut top;
    MarginStrut bottom;
    // True when a child that does not collapse through came in the flow.
    bool has_content;
};

// The value of a length in px: a percentage of `basis`, or 0 for a keyword
// and for a percentage of an indefinite basis.
float resolve(Length length, float basis) noexcept {
    if (length.type == LengthType::pixels) {
        return length.value;
    }
    if (length.type == LengthType::percent && basis >= 0.0F) {
        return basis * length.value / hundred;
    }
    return 0.0F;
}

// True when a size has a value in px: a length, or a percentage of a
// definite basis.
bool is_definite(Length length, float basis) noexcept {
    return length.type == LengthType::pixels ||
           (length.type == LengthType::percent && basis >= 0.0F);
}

float horizontal(const Edges& edges) noexcept {
    return edges.left + edges.right;
}
float vertical(const Edges& edges) noexcept {
    return edges.top + edges.bottom;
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
            scratch_[index] = LayoutScratch{.depth = depth};
            boxes_[index] = LayoutBox{};
            boxes_[index].displayed =
                node.kind == NodeKind::element && styles_[index].display != Display::none &&
                depth <= max_layout_depth && (top_level || boxes_[node.parent].displayed);
        }
    }

    // The first child of `parent` with a box, from `child` on.
    [[nodiscard]] NodeIndex next_box(NodeIndex child) const noexcept {
        while (child != no_node && !boxes_[child].displayed) {
            child = nodes_[child].next_sibling;
        }
        return child;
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

    // Limits a content size with min and max sizes, which give a border box
    // size for box-sizing: border-box. The min size wins over the max size.
    [[nodiscard]] static float clamp_content(float content, Length min_size, Length max_size,
                                             float basis, float edges,
                                             const Style& style) noexcept {
        const float to_content = style.box_sizing == BoxSizing::border_box ? edges : 0.0F;
        if (is_definite(max_size, basis)) {
            content = std::min(content, resolve(max_size, basis) - to_content);
        }
        if (is_definite(min_size, basis)) {
            content = std::max(content, resolve(min_size, basis) - to_content);
        }
        return std::max(content, 0.0F);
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
        const float limited = clamp_content(content, style.min_width, style.max_width,
                                            containing_width, edges, style);
        // A min or max size that changes an auto width acts as a width.
        has_width = has_width || limited != std::max(content, 0.0F);
        content = limited;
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
        const bool has_height = is_definite(style.height, containing_height);
        const float definite_height =
            has_height
                ? clamp_content(
                      specified_content(style.height, containing_height, vertical_edges, style),
                      style.min_height, style.max_height, containing_height, vertical_edges, style)
                : indefinite;

        const MarginStrut own_top = strut_of(box.margin.top);
        const MarginStrut own_bottom = strut_of(box.margin.bottom);
        const bool root = is_formatting_root(index);
        const bool collapse_top = !root && box.border.top == 0.0F && box.padding.top == 0.0F;
        const bool collapse_bottom =
            !root && !has_height && box.border.bottom == 0.0F && box.padding.bottom == 0.0F;
        const ChildrenResult children =
            layout_block_children(index, content_width, definite_height, collapse_top, own_top);

        float content_height = definite_height;
        bool bottom_collapses = false;
        if (!has_height) {
            // The margins of the last children stay inside the box when they
            // do not collapse with its bottom margin.
            const auto auto_height = [&](bool with_margins) noexcept {
                return clamp_content(
                    children.content_height + (with_margins ? children.bottom.size() : 0.0F),
                    style.min_height, style.max_height, containing_height, vertical_edges, style);
            };
            bottom_collapses = collapse_bottom;
            content_height = auto_height(!bottom_collapses);
            // A min height that makes the box taller keeps them inside too.
            if (bottom_collapses && content_height > children.content_height) {
                bottom_collapses = false;
                content_height = auto_height(true);
            }
        }
        box.height = content_height + vertical_edges;

        BlockResult result{
            .border_height = box.height,
            .top = collapse_top ? children.top : own_top,
            .bottom = own_bottom,
            .through = false,
        };
        if (bottom_collapses) {
            result.bottom.add(children.bottom);
        }
        result.through =
            collapse_top && bottom_collapses && !children.has_content && content_height == 0.0F;
        return result;
    }

    [[nodiscard]] static MarginStrut strut_of(float margin) noexcept {
        MarginStrut strut;
        strut.add(margin);
        return strut;
    }

    // Lays out the children of a block container in block flow, and
    // collapses their margins. `content_height` is the definite content
    // height of the container, or indefinite. When `collapse_top` is true,
    // the margins at the top of the children collapse with `own_top`, the
    // top margin of the container. The bottom margins of the last children
    // are in the result; the caller adds them to the content height when
    // they do not collapse with the bottom margin of the container.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth.
    ChildrenResult layout_block_children(NodeIndex index, float content_width, float content_height,
                                         bool collapse_top, const MarginStrut& own_top) noexcept {
        const LayoutBox& container = boxes_[index];
        const float offset_x = container.border.left + container.padding.left;
        const float offset_y = container.border.top + container.padding.top;
        ChildrenResult result{
            .content_height = 0.0F,
            .top = own_top,
            .bottom = MarginStrut(),
            .has_content = false,
        };
        float cursor = 0.0F;
        MarginStrut pending;
        for (NodeIndex child = next_box(nodes_[index].first_child); child != no_node;
             child = next_box(nodes_[child].next_sibling)) {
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
