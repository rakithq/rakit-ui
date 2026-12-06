#pragma once

#include "core/dom.hpp"
#include "core/style.hpp"

#include <cstdint>
#include <span>

namespace rakit::ui {

// The widths of the four sides of a box, in px.
struct Edges {
    float top;
    float right;
    float bottom;
    float left;
};

// The box of a node after layout.
struct LayoutBox {
    // False for a node with no box: text, an element with display: none or
    // in such an element, and an element that is nested too deep.
    bool displayed;
    // The border box in viewport coordinates.
    float x;
    float y;
    float width;
    float height;
    Edges margin;
    Edges border;
    Edges padding;
};

// The working state of the layout for one node. Only compute_layout() uses
// it; the caller gives the memory, so that the layout needs no allocation.
struct LayoutScratch {
    std::uint32_t depth;
};

// The deepest element that gets a box. The layout calls itself for each
// level of the tree, so this limit keeps it inside a small stack. A deeper
// element and its children get no box.
constexpr std::uint32_t max_layout_depth = 256;

// Computes the box of each node of a DOM from the computed styles, as block
// and flex layout of CSS. The top-level elements are in a block of the size
// of the viewport. `styles`, `boxes` and `scratch` have one item for each
// node.
void compute_layout(std::span<const Node> nodes, std::span<const Style> styles,
                    const Viewport& viewport, std::span<LayoutBox> boxes,
                    std::span<LayoutScratch> scratch) noexcept;

} // namespace rakit::ui
