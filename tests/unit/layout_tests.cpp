// Unit tests of the layout module: a tree of nodes with computed styles in,
// boxes out.
#include "core/dom.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"
#include "rakit_test.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using rakit::ui::Display;
using rakit::ui::FlexDirection;
using rakit::ui::LayoutBox;
using rakit::ui::LayoutScratch;
using rakit::ui::Length;
using rakit::ui::LengthType;
using rakit::ui::no_node;
using rakit::ui::Node;
using rakit::ui::NodeIndex;
using rakit::ui::NodeKind;
using rakit::ui::pixels;
using rakit::ui::Style;
using rakit::ui::Viewport;

namespace {

// A tree of nodes in document order, built one node at a time.
class Tree {
  public:
    // Adds an element as the last child of `parent`, or at the top level
    // for no_node.
    NodeIndex add(NodeIndex parent, const Style& style) {
        return add_node(parent, NodeKind::element, style);
    }

    NodeIndex add_text(NodeIndex parent) { return add_node(parent, NodeKind::text, Style{}); }

    // Gives an element another tag name than "div".
    void set_name(NodeIndex index, std::string_view name) { nodes_.at(index).name_or_text = name; }

    void layout(float width = 800.0F, float height = 600.0F) {
        boxes_.assign(nodes_.size(), LayoutBox{});
        scratch_.assign(nodes_.size(), LayoutScratch{});
        rakit::ui::compute_layout(nodes_, styles_, nullptr,
                                  Viewport{.width = width, .height = height, .pixel_ratio = 1.0F},
                                  boxes_, scratch_, {});
    }

    // The border box of a node as "x y width height", or "no box".
    [[nodiscard]] std::string box(NodeIndex index) const {
        const LayoutBox& found = boxes_.at(index);
        if (!found.displayed) {
            return "no box";
        }
        std::array<char, 128> text{};
        std::snprintf(text.data(), text.size(), "%g %g %g %g", static_cast<double>(found.x),
                      static_cast<double>(found.y), static_cast<double>(found.width),
                      static_cast<double>(found.height));
        return text.data();
    }

  private:
    NodeIndex add_node(NodeIndex parent, NodeKind kind, const Style& style) {
        const auto index = static_cast<NodeIndex>(nodes_.size());
        nodes_.push_back(Node{
            .kind = kind,
            .name_or_text = kind == NodeKind::element ? "div" : "text",
            .parent = parent,
            .first_child = no_node,
            .next_sibling = no_node,
            .first_attribute = 0,
            .attribute_count = 0,
            .position = {.line = 1, .column = 1},
        });
        styles_.push_back(style);
        last_children_.push_back(no_node);
        NodeIndex& last = parent == no_node ? last_root_ : last_children_.at(parent);
        if (last != no_node) {
            nodes_.at(last).next_sibling = index;
        } else if (parent != no_node) {
            nodes_.at(parent).first_child = index;
        }
        last = index;
        return index;
    }

    std::vector<Node> nodes_;
    std::vector<Style> styles_;
    std::vector<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
    std::vector<LayoutBox> boxes_;
    std::vector<LayoutScratch> scratch_;
};

Style sized(float width, float height) {
    Style style;
    style.width = pixels(width);
    style.height = pixels(height);
    return style;
}

} // namespace

TEST_CASE("layout stacks blocks in the viewport and gives an auto width the full width") {
    Tree tree;
    Style tall;
    tall.height = pixels(30.0F);
    const NodeIndex first = tree.add(no_node, tall);
    const NodeIndex child = tree.add(first, sized(10.0F, 5.0F));
    const NodeIndex second = tree.add(no_node, sized(100.0F, 20.0F));
    tree.layout(640.0F, 480.0F);

    CHECK(tree.box(first) == "0 0 640 30");
    CHECK(tree.box(child) == "0 0 10 5");
    CHECK(tree.box(second) == "0 30 100 20");
}

TEST_CASE("layout gives no box to text, to display none and to its children") {
    Tree tree;
    const NodeIndex root = tree.add(no_node, Style{});
    const NodeIndex text = tree.add_text(root);
    Style hidden = sized(5.0F, 5.0F);
    hidden.display = Display::none;
    const NodeIndex none = tree.add(root, hidden);
    const NodeIndex inside = tree.add(none, sized(5.0F, 5.0F));
    const NodeIndex after = tree.add(root, sized(5.0F, 5.0F));
    tree.layout();

    CHECK(tree.box(text) == "no box");
    CHECK(tree.box(none) == "no box");
    CHECK(tree.box(inside) == "no box");
    CHECK(tree.box(after) == "0 0 5 5");
}

TEST_CASE("layout gives no box to an element that is nested deeper than the limit") {
    Tree tree;
    NodeIndex parent = no_node;
    std::vector<NodeIndex> chain;
    for (std::size_t depth = 1; depth <= rakit::ui::max_layout_depth + 1; ++depth) {
        parent = tree.add(parent, sized(10.0F, 1.0F));
        chain.push_back(parent);
    }
    tree.layout();

    CHECK(tree.box(chain.at(rakit::ui::max_layout_depth - 1)) == "0 0 10 1");
    CHECK(tree.box(chain.at(rakit::ui::max_layout_depth)) == "no box");
}

TEST_CASE("layout gives the edges and the percentages of the box model to a block") {
    Tree tree;
    Style outer;
    outer.width = Length{.value = 50.0F, .type = LengthType::percent};
    outer.padding = {pixels(1.0F), pixels(2.0F), pixels(3.0F), pixels(4.0F)};
    const NodeIndex box = tree.add(no_node, outer);
    Style inner;
    inner.margin[rakit::ui::side_left] = Length{.value = 10.0F, .type = LengthType::percent};
    inner.height = pixels(6.0F);
    const NodeIndex child = tree.add(box, inner);
    tree.layout();

    CHECK(tree.box(box) == "0 0 406 10");
    CHECK(tree.box(child) == "44 1 360 6");
}

namespace {

Style flex_row(float width, float height) {
    Style style = sized(width, height);
    style.display = Display::flex;
    return style;
}

Style flex_column(float width, float height) {
    Style style = flex_row(width, height);
    style.flex_direction = FlexDirection::column;
    return style;
}

Style flexible(float grow, float shrink, Length basis) {
    Style style;
    style.flex_grow = grow;
    style.flex_shrink = shrink;
    style.flex_basis = basis;
    return style;
}

Length percent(float value) {
    return Length{.value = value, .type = LengthType::percent};
}

} // namespace

TEST_CASE("flex layout shares the free space by the grow factors and stretches the height") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(300.0F, 50.0F));
    const NodeIndex first = tree.add(box, flexible(1.0F, 1.0F, pixels(0.0F)));
    const NodeIndex second = tree.add(box, flexible(2.0F, 1.0F, pixels(0.0F)));
    tree.layout();

    CHECK(tree.box(first) == "0 0 100 50");
    CHECK(tree.box(second) == "100 0 200 50");
}

TEST_CASE("flex layout shrinks items by their shrink factor times their base size") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(100.0F, 10.0F));
    const NodeIndex first = tree.add(box, sized(80.0F, 10.0F));
    const NodeIndex second = tree.add(box, sized(40.0F, 10.0F));
    tree.layout();

    CHECK(tree.box(first) == "0 0 66.6667 10");
    CHECK(tree.box(second) == "66.6667 0 33.3333 10");
}

TEST_CASE("flex layout stops an item at its min size and gives the rest to the other items") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(100.0F, 10.0F));
    Style limited = sized(80.0F, 10.0F);
    limited.min_width = pixels(70.0F);
    const NodeIndex first = tree.add(box, limited);
    const NodeIndex second = tree.add(box, sized(40.0F, 10.0F));
    Style growing = flexible(1.0F, 1.0F, pixels(0.0F));
    growing.max_width = pixels(5.0F);
    const NodeIndex third = tree.add(box, growing);
    tree.layout();

    CHECK(tree.box(first) == "0 0 70 10");
    CHECK(tree.box(second) == "70 0 30 10");
    CHECK(tree.box(third) == "100 0 0 10");
}

TEST_CASE("flex layout gives an auto basis the max-content width of the content") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(300.0F, 10.0F));
    Style item;
    item.padding = {pixels(0.0F), pixels(5.0F), pixels(0.0F), pixels(5.0F)};
    const NodeIndex first = tree.add(box, item);
    tree.add(first, sized(70.0F, 4.0F));
    tree.add(first, sized(30.0F, 4.0F));
    Style basis = flexible(0.0F, 1.0F, percent(10.0F));
    const NodeIndex second = tree.add(box, basis);
    tree.layout();

    CHECK(tree.box(first) == "0 0 80 10");
    CHECK(tree.box(second) == "80 0 30 10");
}

TEST_CASE("flex layout wraps items into lines, with gaps between items and between lines") {
    Tree tree;
    Style container = flex_row(100.0F, 0.0F);
    container.height = rakit::ui::keyword_length(LengthType::auto_value);
    container.flex_wrap = rakit::ui::FlexWrap::wrap;
    container.align_items = rakit::ui::Alignment::flex_start;
    container.column_gap = pixels(10.0F);
    container.row_gap = pixels(4.0F);
    const NodeIndex box = tree.add(no_node, container);
    const NodeIndex first = tree.add(box, sized(60.0F, 10.0F));
    const NodeIndex second = tree.add(box, sized(60.0F, 20.0F));
    const NodeIndex third = tree.add(box, sized(30.0F, 5.0F));
    tree.layout();

    CHECK(tree.box(first) == "0 0 60 10");
    CHECK(tree.box(second) == "0 14 60 20");
    CHECK(tree.box(third) == "70 14 30 5");
    CHECK(tree.box(box) == "0 0 100 34");
}

TEST_CASE("flex layout places items on the main axis with justify-content") {
    using rakit::ui::Alignment;
    const auto first_two = [](Alignment justify) {
        Tree tree;
        Style container = flex_row(300.0F, 10.0F);
        container.justify_content = justify;
        const NodeIndex box = tree.add(no_node, container);
        const NodeIndex first = tree.add(box, sized(50.0F, 10.0F));
        const NodeIndex second = tree.add(box, sized(50.0F, 10.0F));
        tree.layout();
        return tree.box(first) + ", " + tree.box(second);
    };

    CHECK(first_two(Alignment::normal) == "0 0 50 10, 50 0 50 10");
    CHECK(first_two(Alignment::flex_end) == "200 0 50 10, 250 0 50 10");
    CHECK(first_two(Alignment::end) == "200 0 50 10, 250 0 50 10");
    CHECK(first_two(Alignment::center) == "100 0 50 10, 150 0 50 10");
    CHECK(first_two(Alignment::space_between) == "0 0 50 10, 250 0 50 10");
    CHECK(first_two(Alignment::space_around) == "50 0 50 10, 200 0 50 10");
    CHECK(first_two(Alignment::space_evenly) == "66.6667 0 50 10, 183.333 0 50 10");
}

TEST_CASE("flex layout places items on the cross axis with align-items and align-self") {
    using rakit::ui::Alignment;
    Tree tree;
    Style container = flex_row(300.0F, 100.0F);
    container.align_items = Alignment::center;
    const NodeIndex box = tree.add(no_node, container);
    const NodeIndex center = tree.add(box, sized(10.0F, 20.0F));
    Style end = sized(10.0F, 20.0F);
    end.align_self = Alignment::flex_end;
    const NodeIndex bottom = tree.add(box, end);
    Style stretch;
    stretch.width = pixels(10.0F);
    stretch.align_self = Alignment::stretch;
    stretch.margin[rakit::ui::side_top] = pixels(5.0F);
    const NodeIndex stretched = tree.add(box, stretch);
    Style start = sized(10.0F, 20.0F);
    start.align_self = Alignment::flex_start;
    const NodeIndex top = tree.add(box, start);
    tree.layout();

    CHECK(tree.box(center) == "0 40 10 20");
    CHECK(tree.box(bottom) == "10 80 10 20");
    CHECK(tree.box(stretched) == "20 5 10 95");
    CHECK(tree.box(top) == "30 0 10 20");
}

TEST_CASE("flex layout in a column grows the heights and stretches the widths") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_column(120.0F, 200.0F));
    Style fixed;
    fixed.height = pixels(50.0F);
    const NodeIndex first = tree.add(box, fixed);
    const NodeIndex second =
        tree.add(box, flexible(1.0F, 1.0F, rakit::ui::keyword_length(LengthType::auto_value)));
    tree.layout();

    CHECK(tree.box(first) == "0 0 120 50");
    CHECK(tree.box(second) == "0 50 120 150");
}

TEST_CASE("flex layout gives an auto height column the sum of its items, and a row the "
          "tallest item") {
    Tree tree;
    Style column = flex_column(100.0F, 0.0F);
    column.height = rakit::ui::keyword_length(LengthType::auto_value);
    column.row_gap = pixels(3.0F);
    const NodeIndex box = tree.add(no_node, column);
    tree.add(box, sized(10.0F, 20.0F));
    tree.add(box, sized(10.0F, 30.0F));
    Style row = flex_row(100.0F, 0.0F);
    row.height = rakit::ui::keyword_length(LengthType::auto_value);
    const NodeIndex line = tree.add(no_node, row);
    tree.add(line, sized(10.0F, 20.0F));
    tree.add(line, sized(10.0F, 30.0F));
    tree.layout();

    CHECK(tree.box(box) == "0 0 100 53");
    CHECK(tree.box(line) == "0 53 100 30");
}

TEST_CASE("flex layout places items from the end in row-reverse and column-reverse") {
    Tree tree;
    Style row = flex_row(100.0F, 10.0F);
    row.flex_direction = FlexDirection::row_reverse;
    const NodeIndex box = tree.add(no_node, row);
    const NodeIndex first = tree.add(box, sized(20.0F, 10.0F));
    const NodeIndex second = tree.add(box, sized(30.0F, 10.0F));
    Style column = flex_column(100.0F, 100.0F);
    column.flex_direction = FlexDirection::column_reverse;
    const NodeIndex stack = tree.add(no_node, column);
    const NodeIndex top = tree.add(stack, sized(10.0F, 20.0F));
    const NodeIndex below = tree.add(stack, sized(10.0F, 30.0F));
    tree.layout();

    CHECK(tree.box(first) == "80 0 20 10");
    CHECK(tree.box(second) == "50 0 30 10");
    CHECK(tree.box(top) == "0 90 10 20");
    CHECK(tree.box(below) == "0 60 10 30");
}

TEST_CASE("flex layout gives free space to auto margins before justify-content") {
    Tree tree;
    Style container = flex_row(300.0F, 100.0F);
    container.justify_content = rakit::ui::Alignment::center;
    const NodeIndex box = tree.add(no_node, container);
    Style pushed = sized(50.0F, 20.0F);
    pushed.margin[rakit::ui::side_left] = rakit::ui::keyword_length(LengthType::auto_value);
    const NodeIndex right = tree.add(box, pushed);
    Style centered = sized(50.0F, 20.0F);
    centered.margin = {
        rakit::ui::keyword_length(LengthType::auto_value),
        pixels(0.0F),
        rakit::ui::keyword_length(LengthType::auto_value),
        pixels(0.0F),
    };
    const NodeIndex middle = tree.add(box, centered);
    tree.layout();

    CHECK(tree.box(right) == "200 0 50 20");
    CHECK(tree.box(middle) == "250 40 50 20");
}

TEST_CASE("flex layout places lines with align-content, and wrap-reverse starts at the end") {
    using rakit::ui::Alignment;
    Tree tree;
    Style container = flex_row(100.0F, 100.0F);
    container.flex_wrap = rakit::ui::FlexWrap::wrap;
    container.align_content = Alignment::space_between;
    container.align_items = Alignment::flex_start;
    const NodeIndex box = tree.add(no_node, container);
    const NodeIndex first = tree.add(box, sized(60.0F, 10.0F));
    const NodeIndex second = tree.add(box, sized(60.0F, 20.0F));
    Style reverse = container;
    reverse.flex_wrap = rakit::ui::FlexWrap::wrap_reverse;
    reverse.align_content = Alignment::flex_start;
    const NodeIndex other = tree.add(no_node, reverse);
    const NodeIndex low = tree.add(other, sized(60.0F, 10.0F));
    const NodeIndex high = tree.add(other, sized(60.0F, 20.0F));
    tree.layout();

    CHECK(tree.box(first) == "0 0 60 10");
    CHECK(tree.box(second) == "0 80 60 20");
    CHECK(tree.box(low) == "0 190 60 10");
    CHECK(tree.box(high) == "0 170 60 20");
}

TEST_CASE("flex layout stretches lines to fill the container when align-content is normal") {
    Tree tree;
    Style container = flex_row(100.0F, 100.0F);
    container.flex_wrap = rakit::ui::FlexWrap::wrap;
    const NodeIndex box = tree.add(no_node, container);
    Style auto_height;
    auto_height.width = pixels(60.0F);
    const NodeIndex first = tree.add(box, auto_height);
    const NodeIndex second = tree.add(box, sized(60.0F, 20.0F));
    tree.layout();

    CHECK(tree.box(first) == "0 0 60 40");
    CHECK(tree.box(second) == "0 40 60 20");
}

TEST_CASE("flex layout does not shrink an item below its min-content width") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(50.0F, 10.0F));
    const NodeIndex item = tree.add(box, Style{});
    tree.add(item, sized(80.0F, 10.0F));
    const NodeIndex other = tree.add(box, sized(40.0F, 10.0F));
    tree.layout();

    CHECK(tree.box(item) == "0 0 80 10");
    CHECK(tree.box(other) == "80 0 0 10");
}

TEST_CASE("flex layout of deeply nested flex containers does each measure once") {
    // Each level measures its child and then lays it out. Without the
    // layout cache, the work doubles at each level, and this test does not
    // end.
    Tree tree;
    NodeIndex parent = tree.add(no_node, flex_column(400.0F, 300.0F));
    for (int depth = 0; depth < 100; ++depth) {
        Style level = flexible(1.0F, 1.0F, rakit::ui::keyword_length(LengthType::auto_value));
        level.display = Display::flex;
        level.flex_direction = depth % 2 == 0 ? FlexDirection::row : FlexDirection::column;
        parent = tree.add(parent, level);
    }
    const NodeIndex leaf = tree.add(parent, sized(10.0F, 10.0F));
    tree.layout();

    CHECK(tree.box(leaf) == "0 0 10 10");
}

TEST_CASE("flex layout adds the column gap to the max-content width of a nested row") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(300.0F, 10.0F));
    Style inner;
    inner.display = Display::flex;
    inner.column_gap = pixels(10.0F);
    const NodeIndex item = tree.add(box, inner);
    tree.add(item, sized(20.0F, 5.0F));
    tree.add(item, sized(20.0F, 5.0F));
    tree.layout();

    CHECK(tree.box(item) == "0 0 50 10");
}

TEST_CASE("flex layout gives a column item that does not stretch its fit-content width") {
    Tree tree;
    Style column = flex_column(300.0F, 100.0F);
    column.align_items = rakit::ui::Alignment::flex_start;
    const NodeIndex box = tree.add(no_node, column);
    const NodeIndex item = tree.add(box, Style{});
    tree.add(item, sized(50.0F, 5.0F));
    tree.layout();

    CHECK(tree.box(item) == "0 0 50 5");
}

TEST_CASE("flex layout counts the gaps when it breaks lines and when it grows or shrinks") {
    Tree tree;
    Style wrapping = flex_row(100.0F, 40.0F);
    wrapping.flex_wrap = rakit::ui::FlexWrap::wrap;
    wrapping.align_items = rakit::ui::Alignment::flex_start;
    wrapping.column_gap = pixels(10.0F);
    const NodeIndex box = tree.add(no_node, wrapping);
    tree.add(box, sized(50.0F, 10.0F));
    const NodeIndex second = tree.add(box, sized(50.0F, 10.0F));
    Style shrinking = flex_row(100.0F, 10.0F);
    shrinking.column_gap = pixels(20.0F);
    const NodeIndex line = tree.add(no_node, shrinking);
    const NodeIndex left = tree.add(line, sized(45.0F, 10.0F));
    const NodeIndex right = tree.add(line, sized(45.0F, 10.0F));
    tree.layout();

    CHECK(tree.box(second) == "0 20 50 10");
    CHECK(tree.box(left) == "0 40 40 10");
    CHECK(tree.box(right) == "60 40 40 10");
}

TEST_CASE("flex layout gives a grow factor below 1 only that part of the free space") {
    Tree tree;
    const NodeIndex box = tree.add(no_node, flex_row(300.0F, 10.0F));
    const NodeIndex item = tree.add(box, flexible(0.5F, 1.0F, pixels(100.0F)));
    tree.layout();

    CHECK(tree.box(item) == "0 0 200 10");
}

TEST_CASE("flex layout makes a line tall enough for the bottom margins of baseline items") {
    Tree tree;
    Style row = flex_row(300.0F, 0.0F);
    row.height = rakit::ui::keyword_length(LengthType::auto_value);
    row.align_items = rakit::ui::Alignment::baseline;
    const NodeIndex box = tree.add(no_node, row);
    Style item = sized(10.0F, 20.0F);
    item.margin[rakit::ui::side_bottom] = pixels(10.0F);
    tree.add(box, item);
    tree.layout();

    CHECK(tree.box(box) == "0 0 300 30");
}

TEST_CASE("flex layout puts the end margin first in a reverse row") {
    Tree tree;
    Style row = flex_row(100.0F, 10.0F);
    row.flex_direction = FlexDirection::row_reverse;
    const NodeIndex box = tree.add(no_node, row);
    Style item = sized(20.0F, 10.0F);
    item.margin[rakit::ui::side_right] = pixels(5.0F);
    const NodeIndex first = tree.add(box, item);
    tree.layout();

    CHECK(tree.box(first) == "75 0 20 10");
}

TEST_CASE("flex layout of nested wrapping flex containers ends in a short time") {
    // Each level of wrapping containers that grow gets a few different
    // sizes from the layouts of its parent, so the work grows by about 1.4
    // for each level. This depth keeps the test short and finds a change
    // that makes the growth larger.
    Tree tree;
    NodeIndex parent = tree.add(no_node, flex_row(400.0F, 300.0F));
    for (int depth = 0; depth < 14; ++depth) {
        Style level = flexible(1.0F, 1.0F, rakit::ui::keyword_length(LengthType::auto_value));
        level.display = Display::flex;
        level.flex_wrap = rakit::ui::FlexWrap::wrap;
        level.flex_direction = depth % 2 == 0 ? FlexDirection::column : FlexDirection::row;
        Style sibling = flexible(1.0F, 1.0F, pixels(5.0F));
        sibling.width = pixels(3.0F);
        sibling.height = pixels(3.0F);
        tree.add(parent, sibling);
        parent = tree.add(parent, level);
    }
    const NodeIndex leaf = tree.add(parent, sized(10.0F, 10.0F));
    tree.layout();

    CHECK(tree.box(leaf) != "no box");
}

TEST_CASE("flex layout keeps the place of a line when its first item is an empty flex "
          "container") {
    Tree tree;
    Style container = flex_row(100.0F, 0.0F);
    container.height = rakit::ui::keyword_length(LengthType::auto_value);
    container.flex_wrap = rakit::ui::FlexWrap::wrap;
    const NodeIndex box = tree.add(no_node, container);
    Style empty;
    empty.display = Display::flex;
    empty.width = pixels(60.0F);
    empty.padding[rakit::ui::side_top] = pixels(10.0F);
    tree.add(box, empty);
    const NodeIndex second = tree.add(box, empty);
    tree.layout();

    CHECK(tree.box(second) == "0 10 60 10");
}

TEST_CASE("layout gives no box to the content of a template, also when the template has one") {
    Tree tree;
    const NodeIndex root = tree.add(no_node, Style{});
    const NodeIndex inside_template = tree.add(root, Style{});
    const NodeIndex content = tree.add(inside_template, sized(10.0F, 5.0F));
    const NodeIndex after = tree.add(root, sized(10.0F, 5.0F));
    tree.set_name(inside_template, "template");
    tree.layout();

    CHECK(tree.box(inside_template) == "0 0 800 0");
    CHECK(tree.box(content) == "no box");
    CHECK(tree.box(after) == "0 0 10 5");
}

TEST_CASE("layout limits a used size to the largest length") {
    Tree tree;
    Style huge;
    huge.width = Length{.value = rakit::ui::max_length, .type = LengthType::percent};
    huge.height = pixels(1.0F);
    const NodeIndex outer = tree.add(no_node, huge);
    const NodeIndex inner = tree.add(outer, huge);
    tree.layout();

    CHECK(tree.box(outer) == "0 0 1.67772e+07 1");
    CHECK(tree.box(inner) == "0 0 1.67772e+07 1");
}
