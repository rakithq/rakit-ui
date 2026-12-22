#pragma once

#include "core/box_transform.hpp"
#include "core/dom.hpp"
#include "core/form_controls.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/math.hpp"
#include "core/style.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace rakit::ui {

// The box that holds `node` in the flow, its containing block: the box that
// holds absolute boxes around an absolute box, else the parent. Scrolls and
// clips follow this chain, not the chain of parents.
[[nodiscard]] inline NodeIndex containing_parent(std::span<const Node> nodes,
                                                 std::span<const Style> styles,
                                                 NodeIndex node) noexcept {
    NodeIndex parent = nodes[node].parent;
    if (nodes[node].kind != NodeKind::element || styles[node].position != Positioning::absolute) {
        return parent;
    }
    while (parent != no_node && !holds_absolute_boxes(nodes[parent], styles[parent])) {
        parent = nodes[parent].parent;
    }
    return parent;
}

// The boxes that hold a node: the box that holds it in the flow (its
// containing block), and the box that holds the absolute boxes in it (itself
// or a parent).
struct Holders {
    NodeIndex holder = no_node;
    NodeIndex holder_self = no_node;
};

// The holders of `index` from the holder_self of its parent. A pass in node
// order finds them for all nodes, as containing_parent() does for one.
[[nodiscard]] inline Holders holders_of(const Node& node, const Style& style, NodeIndex index,
                                        NodeIndex parent_holder_self) noexcept {
    const bool element = node.kind == NodeKind::element;
    return Holders{
        .holder =
            element && style.position == Positioning::absolute ? parent_holder_self : node.parent,
        .holder_self = element && holds_absolute_boxes(node, style) ? index : parent_holder_self,
    };
}

// The state of one node for a hit test: the point in the space of its box,
// and whether the point is in the clips of its content.
struct HitPoint {
    Point local{};
    // False under a transform with no inverse.
    bool valid = false;
    // True when the point is in the clips of the content of the node, on the
    // chain of containing blocks.
    bool content_inside = false;
    // The box that holds the node in the flow (its containing block), and
    // the box that holds the absolute boxes in it (itself or a parent).
    NodeIndex holder = no_node;
    NodeIndex holder_self = no_node;
};

// A box that paints out of the order of the flow, with the z-index that
// sorts it in its stacking context.
struct PaintLayer {
    std::int32_t z_index;
    NodeIndex node;
};

// The z-index of a box that it applies to: a positioned box, or a flex or
// grid item (CSS 2, section 9.9.1, CSS Flexbox 1, section 4.3, and CSS Grid 1,
// section 6.4). 0 for auto and for another box.
[[nodiscard]] inline std::int32_t used_z_index(const Style& style, const Style* parent) noexcept {
    const bool is_item = parent != nullptr && is_item_container(parent->display);
    return !style.z_index_auto && (style.position != Positioning::static_value || is_item)
               ? style.z_index
               : 0;
}

// True when a box with this style makes a stacking context: a positioned box
// or a flex or grid item with a z-index, a box with opacity under 1 or with a
// transform (CSS 2, Appendix E, and the specs of those properties).
[[nodiscard]] inline bool makes_stacking_context(const Node& node, const Style& style,
                                                 const Style* parent) noexcept {
    const bool is_item = parent != nullptr && is_item_container(parent->display);
    return (!style.z_index_auto && (style.position != Positioning::static_value || is_item)) ||
           style.opacity < 1.0F || takes_transform(node, style);
}

// The axes on which a box clips its content: a text input clips its text on
// both.
struct ClipAxes {
    bool x;
    bool y;
};

[[nodiscard]] inline ClipAxes clip_axes(const Dom& dom, NodeIndex node,
                                        const Style& style) noexcept {
    if (control_type(dom, dom.nodes()[node]) == ControlType::text) {
        return ClipAxes{.x = true, .y = true};
    }
    if (!takes_overflow(dom.nodes()[node], style)) {
        return ClipAxes{.x = false, .y = false};
    }
    const OverflowAxes overflow = computed_overflow(style);
    return ClipAxes{.x = overflow.x != Overflow::visible, .y = overflow.y != Overflow::visible};
}

// Walks the boxes of a document in the order that paint draws them (CSS 2,
// Appendix E): in each stacking context, its own box, its layers with a
// negative z-index, the boxes in its flow, its positioned layers with
// z-index auto or 0 in tree order, then its layers with a positive z-index.
// A layer is a positioned box, or a box that makes a stacking context. An
// inline box that is not atomic is never a layer: it paints in its line.
//
// The visitor gets the steps:
//   box(node)                  the decorations of the box itself
//   run(run)                   the inline boxes and text of a run, but not its
//                              atomic boxes, which come as their own steps
//   end_box(node)              after the flow of the box, in its clip
//   enter_clip(node) -> Saved  the content of the box is in its clip
//   enter_layer(node) -> Saved the state of a layer, from its parents
//   enter_atomic(node) -> Saved the state of an atomic box on a line, which can be in
//                        inline elements with their own opacity
//   enter_context(node) -> Saved the transform and opacity of a context
//   leave(Saved)               ends any of the four above
//
// Paint and hit tests use the same walk, so that the pointer hits the box
// that paint draws on top.
template <class Visitor> class PaintWalk {
  public:
    // `layers` has room for one item for each node.
    PaintWalk(const Dom& dom, std::span<const Style> styles, std::span<const LayoutBox> boxes,
              const InlineContent& content, std::span<PaintLayer> layers, Visitor& visitor) noexcept
        : dom_(&dom), nodes_(dom.nodes()), styles_(styles), boxes_(boxes), content_(&content),
          layers_(layers), visitor_(&visitor) {}

    void run() noexcept { walk_context(no_node); }

    // True for a box that paints as a layer of a stacking context.
    [[nodiscard]] bool is_layer(NodeIndex node) const noexcept {
        const Style& style = styles_[node];
        if (nodes_[node].kind != NodeKind::element || !boxes_[node].displayed ||
            (style.display == Display::inline_level && !is_replaced(nodes_[node]))) {
            return false;
        }
        return style.position != Positioning::static_value || makes_context(node);
    }

    [[nodiscard]] bool makes_context(NodeIndex node) const noexcept {
        const NodeIndex parent = nodes_[node].parent;
        return makes_stacking_context(nodes_[node], styles_[node],
                                      parent != no_node ? &styles_[parent] : nullptr);
    }

  private:
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void walk_context(NodeIndex root) noexcept {
        const auto context =
            root != no_node ? visitor_->enter_context(root) : typename Visitor::Saved{};
        const std::size_t first = count_;
        if (root != no_node) {
            collect(nodes_[root].first_child);
        } else {
            for (NodeIndex node = 0; node < nodes_.size(); ++node) {
                if (nodes_[node].parent == no_node) {
                    collect_one(node);
                }
            }
        }
        const std::size_t end = count_;
        std::sort(layers_.begin() + static_cast<std::ptrdiff_t>(first),
                  layers_.begin() + static_cast<std::ptrdiff_t>(end),
                  [](const PaintLayer& left, const PaintLayer& right) noexcept {
                      return left.z_index != right.z_index ? left.z_index < right.z_index
                                                           : left.node < right.node;
                  });
        std::size_t index = first;
        if (root != no_node) {
            visitor_->box(root);
        }
        for (; index < end && layers_[index].z_index < 0; ++index) {
            walk_layer(layers_[index].node);
        }
        if (root != no_node) {
            walk_content(root);
        } else {
            for (NodeIndex node = 0; node < nodes_.size(); ++node) {
                if (nodes_[node].parent == no_node && boxes_[node].displayed && !is_layer(node)) {
                    walk_box(node);
                }
            }
        }
        for (; index < end; ++index) {
            walk_layer(layers_[index].node);
        }
        count_ = first;
        if (root != no_node) {
            visitor_->leave(context);
        }
    }

    // Adds the layers of a stacking context from `child` and its siblings: a
    // layer that makes its own context keeps the layers in it, and the
    // layers in a positioned box with z-index auto belong to the outer
    // context.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void collect(NodeIndex child) noexcept {
        for (; child != no_node; child = nodes_[child].next_sibling) {
            collect_one(child);
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void collect_one(NodeIndex node) noexcept {
        if (nodes_[node].kind != NodeKind::element || !boxes_[node].displayed) {
            return;
        }
        if (is_layer(node) && count_ < layers_.size()) {
            const NodeIndex parent = nodes_[node].parent;
            layers_[count_++] = PaintLayer{
                .z_index =
                    used_z_index(styles_[node], parent != no_node ? &styles_[parent] : nullptr),
                .node = node,
            };
            if (makes_context(node)) {
                return;
            }
        }
        // The content of a template has no box.
        if (nodes_[node].name_or_text != "template") {
            collect(nodes_[node].first_child);
        }
    }

    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void walk_layer(NodeIndex node) noexcept {
        const auto layer = visitor_->enter_layer(node);
        if (makes_context(node)) {
            walk_context(node);
        } else {
            walk_box(node);
        }
        visitor_->leave(layer);
    }

    // A box in the flow with the boxes in its flow.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void walk_box(NodeIndex node) noexcept {
        visitor_->box(node);
        walk_content(node);
    }

    // The flow of a box, in its clip, then its end step.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void walk_content(NodeIndex node) noexcept {
        const ClipAxes axes = nodes_[node].kind == NodeKind::element
                                  ? clip_axes(*dom_, node, styles_[node])
                                  : ClipAxes{.x = false, .y = false};
        const bool clips = axes.x || axes.y;
        const auto clip = clips ? visitor_->enter_clip(node) : typename Visitor::Saved{};
        walk_flow(node);
        visitor_->end_box(node);
        if (clips) {
            visitor_->leave(clip);
        }
    }

    // The children of a box that paint in its flow: its runs, the atomic
    // boxes on their lines, and its block children, but no layer.
    // NOLINTNEXTLINE(misc-no-recursion): max_layout_depth limits the depth of boxes.
    void walk_flow(NodeIndex node) noexcept {
        for (NodeIndex child = nodes_[node].first_child; child != no_node;
             child = nodes_[child].next_sibling) {
            if (const std::uint32_t run = content_->run_at(child);
                run != no_run && content_->runs()[run].container == node) {
                visitor_->run(run);
                for (const InlineItem& item : content_->items(content_->runs()[run])) {
                    if (item.kind == InlineItemKind::atomic && !is_layer(item.node)) {
                        const auto atomic = visitor_->enter_atomic(item.node);
                        walk_box(item.node);
                        visitor_->leave(atomic);
                    }
                }
                child = content_->runs()[run].last_node;
                continue;
            }
            const Display display = styles_[child].display;
            if (!boxes_[child].displayed || display == Display::inline_level ||
                is_atomic_inline(display) || is_layer(child)) {
                continue;
            }
            walk_box(child);
        }
    }

    const Dom* dom_;
    std::span<const Node> nodes_;
    std::span<const Style> styles_;
    std::span<const LayoutBox> boxes_;
    const InlineContent* content_;
    std::span<PaintLayer> layers_;
    std::size_t count_ = 0;
    Visitor* visitor_;
};

} // namespace rakit::ui
