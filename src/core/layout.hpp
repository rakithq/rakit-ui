#pragma once

#include "core/dom.hpp"
#include "core/grid.hpp"
#include "core/inline_content.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>

namespace rakit::ui {

// The widths of the four sides of a box, in px.
struct Edges {
    float top;
    float right;
    float bottom;
    float left;
};

// The scroll offset and the scroll size of a box, in px.
struct ScrollArea {
    // How far the content moved to the left and up. The layout keeps the
    // value of the box from the last layout, between 0 and the scroll size
    // less the size of the padding box.
    float x = 0.0F;
    float y = 0.0F;
    // The size of the scrollable overflow: at least the padding box.
    float width = 0.0F;
    float height = 0.0F;
    // An offset that the next layout takes in place of x and y, when
    // has_target is true. Reads before that layout still give x and y.
    float target_x = 0.0F;
    float target_y = 0.0F;
    bool has_target = false;

    // The offset that the next layout takes.
    [[nodiscard]] float next_x() const noexcept { return has_target ? target_x : x; }
    [[nodiscard]] float next_y() const noexcept { return has_target ? target_y : y; }
};

// The box of a node after layout.
struct LayoutBox {
    // False for a node with no box: text, an element with display: none or
    // in such an element, and an element that is nested too deep.
    bool displayed = false;
    // The border box in viewport coordinates.
    float x = 0.0F;
    float y = 0.0F;
    float width = 0.0F;
    float height = 0.0F;
    Edges margin{};
    Edges border{};
    Edges padding{};
    ScrollArea scroll;
};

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

// The place of a glyph after layout: its origin on the baseline, relative
// to the border box of the container of its run.
struct GlyphPlace {
    float x;
    float y;
};

// The baseline of content with no line. A baseline can be negative: it can be
// over the top of the box.
constexpr float no_baseline = std::numeric_limits<float>::lowest();

// The result of the layout of the content of a box.
struct ContentResult {
    float content_height = 0.0F;
    // For a row of flex items with a single line, the content height with
    // stretched items that have no content. For a grid, the height of its rows.
    // Else 0.
    float fixed_height = 0.0F;
    // The first and the last baseline of the content, from the top of the
    // border box, or no_baseline when the content has no line.
    float first_baseline = no_baseline;
    float last_baseline = no_baseline;
    // The top margin of the box, with the margins at the top of its first
    // children that collapse with it in a block container; and the bottom
    // margins of the last children of a block container.
    MarginStrut top;
    MarginStrut bottom;
    // True when a child that does not collapse through came in the flow.
    bool has_content = false;
};

// The input of the layout of the content of a box, which gives the same
// result each time.
struct ContentInput {
    float content_width;
    // A negative value when the height depends on the content.
    float content_height;
    // The limits of an auto content height.
    float min_height;
    float max_height;
    float margin_top;
    Edges border;
    Edges padding;
};

// The natural size of a replaced element, such as an img element with its
// image, in px. 0 x 0 for another node.
struct ReplacedSize {
    float width = 0.0F;
    float height = 0.0F;
};

// The value of LayoutScratch::grid for a node that is not a grid.
constexpr std::uint32_t no_grid = std::numeric_limits<std::uint32_t>::max();

// The working state of the layout for one node. Only compute_layout() uses
// it; the caller gives the memory, so that the layout needs no allocation.
struct LayoutScratch {
    std::uint32_t depth = 0;
    // The node whose border box the box of this node is relative to: the
    // container of its run for a box on a line, else no_node for the parent.
    NodeIndex offset_node = no_node;
    // The nearest parent that holds the absolute boxes in it (a positioned
    // or transformed box), or no_node for the viewport.
    NodeIndex positioned_parent = no_node;
    // The first absolute box that this box holds, and the next absolute box
    // that the same box holds: a list for each holder.
    NodeIndex first_absolute = no_node;
    NodeIndex next_absolute = no_node;
    // True for an absolute box in the viewport: its place is in viewport
    // coordinates already.
    bool viewport_offset = false;
    // The static place of an absolute box: where its top left margin corner
    // would be in the flow, in the border box of its parent.
    float static_x = 0.0F;
    float static_y = 0.0F;
    // The offset of a relative box.
    float relative_x = 0.0F;
    float relative_y = 0.0F;
    // The nearest scroll container that moves this box when it scrolls, or
    // no_node. `in_overflow` is false when a box between them clips it.
    NodeIndex scroll_owner = no_node;
    bool in_overflow = false;
    // How far the scroll containers around the box move it.
    float scroll_shift_x = 0.0F;
    float scroll_shift_y = 0.0F;
    // The max-content and min-content widths of the content box, or a
    // negative value before this layout needs them.
    float max_content_width = -1.0F;
    float min_content_width = -1.0F;
    // True for an inline box whose only part is on a line with only a
    // forced break: a part on a later line with content replaces it, as in
    // Chrome.
    bool break_line_part = false;
    // The last layout of the content, which the boxes of the children show
    // now: the same input again does no work.
    bool has_layout = false;
    ContentInput layout_input{};
    ContentResult layout_result{};
    // The results of earlier layouts with other inputs. A measure, which
    // needs only the size, can use them (a flex container measures an item
    // with a few inputs before its final layout).
    std::array<ContentInput, 3> measure_inputs{};
    std::array<ContentResult, 3> measure_results{};
    std::uint8_t measure_count = 0;
    std::uint8_t next_measure = 0;
    // The grid of a grid container in the GridPlan, or no_grid.
    std::uint32_t grid = no_grid;
    // The state of a flex item during the layout of its container, in px of
    // the content box.
    float flex_base = 0.0F;
    float hypothetical_main = 0.0F;
    float target_main = 0.0F;
    float min_main = 0.0F;
    float max_main = 0.0F;
    // The margins, borders and paddings of the item on the main axis.
    float main_extra = 0.0F;
    // The content size on the cross axis.
    float cross = 0.0F;
    bool frozen = false;
    // How much the min and max main sizes changed the target size in the
    // last round of flexible length resolution.
    float violation = 0.0F;
    // On the first item of a line: the first item after the line, and the
    // cross size and the place of the line.
    NodeIndex line_end = no_node;
    float line_cross = 0.0F;
    float line_position = 0.0F;
    // The distance from the top of the line to the baseline of its items
    // with align-self: baseline.
    float line_baseline = 0.0F;
    // The cross size of the line with stretched items that have no content.
    float fixed_cross = 0.0F;
};

// The deepest element that gets a box. The layout calls itself for each
// level of the tree, so this limit keeps it inside a small stack. A deeper
// element and its children get no box.
constexpr std::uint32_t max_layout_depth = 256;

// Computes the box of each node of a DOM from the computed styles, as block,
// inline, flex and grid layout of CSS, and the place of each glyph of the inline
// content. The top-level elements are in a block of the size of the
// viewport. `styles`, `boxes` and `scratch` have one item for each node, and
// `places` one item for each glyph of `content`. With no inline content
// (null), inline-level elements act as blocks. `replaced` has one item for
// each node, or none: a replaced element gets its natural size, or keeps its
// aspect ratio when its style gives one size. `grids` is from
// GridPlan::build() with the same nodes, styles and content; without it, a grid
// container is a block.
void compute_layout(std::span<const Node> nodes, std::span<const Style> styles,
                    const InlineContent* content, const Viewport& viewport,
                    std::span<LayoutBox> boxes, std::span<LayoutScratch> scratch,
                    std::span<GlyphPlace> places, std::span<const ReplacedSize> replaced = {},
                    GridPlan* grids = nullptr) noexcept;

// After a change of only the text in the runs of `containers`, with the
// same nodes and styles, and boxes, scratch and places from compute_layout()
// (the places of the other runs kept): lays out again only the lines of the
// containers, when that cannot move another box. Each container must be a
// block in block flow up to the top, with no scroll container around or in
// it, and only text and plain inline elements as children; its content must
// keep its size. Gives false when this does not hold: then the boxes can be
// changed, and the caller runs compute_layout().
bool relayout_lines(std::span<const Node> nodes, std::span<const Style> styles,
                    const InlineContent& content, const Viewport& viewport,
                    std::span<LayoutBox> boxes, std::span<LayoutScratch> scratch,
                    std::span<GlyphPlace> places, std::span<const ReplacedSize> replaced,
                    std::span<const NodeIndex> containers) noexcept;

} // namespace rakit::ui
