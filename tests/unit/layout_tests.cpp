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
#include <vector>

using rakit::ui::Display;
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

    void layout(float width = 800.0F, float height = 600.0F) {
        boxes_.assign(nodes_.size(), LayoutBox{});
        scratch_.assign(nodes_.size(), LayoutScratch{});
        rakit::ui::compute_layout(nodes_, styles_,
                                  Viewport{.width = width, .height = height, .pixel_ratio = 1.0F},
                                  boxes_, scratch_);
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
