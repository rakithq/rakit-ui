// The debug overlay: draw commands that show the boxes of the elements, on
// top of all documents (docs/adr/0012-debug-overlay-and-memory-report.md).

#include "core/color.hpp"
#include "core/context.hpp"
#include "core/document.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/layout.hpp"
#include "core/math.hpp"
#include "rakit_ui.h"
#include "rakit_ui_debug.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

namespace {

// The look of the overlay. All colors and sizes are here, so that a new look
// is a change of this one place.
struct OverlayLook {
    Color outline;
    float outline_width = 0.0F;
    Color margin;
    Color border;
    Color padding;
    Color content;
    Color focus;
    float focus_width = 0.0F;
    // The space between the border box and the focus outline.
    float focus_offset = 0.0F;
};

constexpr OverlayLook look{
    .outline =
        Color{
            .red = 0xFF,
            .green = 0xFF,
            .blue = 0xFF,
            .alpha = 0x59,
        },
    .outline_width = 1.0F,
    .margin =
        Color{
            .red = 0xF2,
            .green = 0x6B,
            .blue = 0x1D,
            .alpha = 0x73,
        },
    .border =
        Color{
            .red = 0xFF,
            .green = 0xC2,
            .blue = 0x4B,
            .alpha = 0x99,
        },
    .padding =
        Color{
            .red = 0x2E,
            .green = 0xC4,
            .blue = 0xB6,
            .alpha = 0x73,
        },
    .content =
        Color{
            .red = 0x4C,
            .green = 0x6E,
            .blue = 0xF5,
            .alpha = 0x66,
        },
    .focus =
        Color{
            .red = 0xFF,
            .green = 0xFF,
            .blue = 0xFF,
            .alpha = 0xFF,
        },
    .focus_width = 2.0F,
    .focus_offset = 2.0F,
};

// A rectangle by its edges, in px.
struct Bounds {
    float left;
    float top;
    float right;
    float bottom;
};

Bounds border_box_of(const LayoutBox& box) noexcept {
    return Bounds{
        .left = box.x,
        .top = box.y,
        .right = box.x + box.width,
        .bottom = box.y + box.height,
    };
}

// `rect` with each side `width` px in. The inside does not go past the
// opposite side, so a box thinner than two lines gets one strip that fills
// it, inside its edges.
Bounds inset(const Bounds& rect, float width) noexcept {
    const float left = std::min(rect.left + width, rect.right);
    const float top = std::min(rect.top + width, rect.bottom);
    return Bounds{
        .left = left,
        .top = top,
        .right = std::max(rect.right - width, left),
        .bottom = std::max(rect.bottom - width, top),
    };
}

// `rect` with each side moved in by its width in `edges`.
Bounds inset(const Bounds& rect, const Edges& edges) noexcept {
    return Bounds{
        .left = rect.left + edges.left,
        .top = rect.top + edges.top,
        .right = rect.right - edges.right,
        .bottom = rect.bottom - edges.bottom,
    };
}

// `rect` with each side moved out by its margin. A negative margin shows
// as none.
Bounds outset(const Bounds& rect, const Edges& margin) noexcept {
    return Bounds{
        .left = rect.left - std::max(margin.left, 0.0F),
        .top = rect.top - std::max(margin.top, 0.0F),
        .right = rect.right + std::max(margin.right, 0.0F),
        .bottom = rect.bottom + std::max(margin.bottom, 0.0F),
    };
}

// The four strips between `outer` and `inner`: top and bottom over the full
// width, left and right between them.
std::array<Bounds, 4> ring(const Bounds& outer, const Bounds& inner) noexcept {
    return {
        Bounds{
            .left = outer.left,
            .top = outer.top,
            .right = outer.right,
            .bottom = inner.top,
        },
        Bounds{
            .left = outer.left,
            .top = inner.bottom,
            .right = outer.right,
            .bottom = outer.bottom,
        },
        Bounds{
            .left = outer.left,
            .top = inner.top,
            .right = inner.left,
            .bottom = inner.bottom,
        },
        Bounds{
            .left = inner.right,
            .top = inner.top,
            .right = outer.right,
            .bottom = inner.bottom,
        },
    };
}

} // namespace

// Paints the parts of the debug overlay into the draw list of a context.
class DebugOverlay {
  public:
    explicit DebugOverlay(Context& context) noexcept : context_(&context) {}

    std::expected<void, Error> paint() noexcept {
        const std::expected<void, Error> painted = paint_parts();
        // The next draw list paints the canvas with the transform of the
        // paint before the walk of a document sets it, so it must be the
        // identity, as a walk leaves it. A walk and the overlay both leave
        // the clip off.
        context_->transform_ = Affine{};
        return painted;
    }

  private:
    std::expected<void, Error> paint_parts() noexcept {
        const std::uint32_t parts = context_->debug_overlay_;
        if ((parts & RKUI_DEBUG_OVERLAY_OUTLINES) != 0) {
            if (const std::expected<void, Error> painted = paint_outlines(); !painted) {
                return painted;
            }
        }
        // The target is the element under the pointer, else the focused
        // element.
        const Context::PointerTarget target = context_->hover_target_.node != no_node
                                                  ? context_->hover_target_
                                                  : context_->focus_target_;
        if ((parts & RKUI_DEBUG_OVERLAY_TARGET) != 0 && target.node != no_node) {
            if (const std::expected<void, Error> painted = paint_target(target); !painted) {
                return painted;
            }
        }
        const Context::PointerTarget focus = context_->focus_target_;
        if ((parts & RKUI_DEBUG_OVERLAY_FOCUS) != 0 && focus.node != no_node) {
            return paint_focus(focus);
        }
        return {};
    }

    // A thin outline on the border box of each element of each document.
    std::expected<void, Error> paint_outlines() noexcept {
        for (const std::uint32_t index : context_->draw_order_.span()) {
            const Document& document = *context_->documents_[index].document;
            if (const std::expected<void, Error> prepared = prepare(document); !prepared) {
                return prepared;
            }
            for (NodeIndex node = 0; node < document.boxes().size(); ++node) {
                // Only the boxes that rkui_element_get_layout gives: a text node
                // that is a flex item has a size but is not displayed.
                const LayoutBox& box = document.boxes()[node];
                if (!box.displayed) {
                    continue;
                }
                use_transform(node);
                const Bounds border_box = border_box_of(box);
                if (const std::expected<void, Error> added =
                        add_ring(border_box, inset(border_box, look.outline_width), look.outline);
                    !added) {
                    return added;
                }
            }
        }
        return {};
    }

    // The margin, the border, the padding and the content of the target.
    std::expected<void, Error> paint_target(const Context::PointerTarget& target) noexcept {
        const std::expected<const LayoutBox*, Error> placed = place(target);
        if (!placed) {
            return std::unexpected(placed.error());
        }
        const LayoutBox& box = **placed;
        const Bounds border_box = border_box_of(box);
        const Bounds padding_box = inset(border_box, box.border);
        const Bounds content_box = inset(padding_box, box.padding);
        // The content is a ring with an empty inside: it fills all.
        const Bounds no_inside{
            .left = content_box.left,
            .top = content_box.bottom,
            .right = content_box.left,
            .bottom = content_box.bottom,
        };
        return add_ring(outset(border_box, box.margin), border_box, look.margin)
            .and_then([&] noexcept { return add_ring(border_box, padding_box, look.border); })
            .and_then([&] noexcept { return add_ring(padding_box, content_box, look.padding); })
            .and_then([&] noexcept { return add_ring(content_box, no_inside, look.content); });
    }

    // An outline around the focused element, out of its border box.
    std::expected<void, Error> paint_focus(const Context::PointerTarget& focus) noexcept {
        const std::expected<const LayoutBox*, Error> placed = place(focus);
        if (!placed) {
            return std::unexpected(placed.error());
        }
        const Bounds inner = inset(border_box_of(**placed), -look.focus_offset);
        return add_ring(inset(inner, -look.focus_width), inner, look.focus);
    }

    // Finds the transforms of the nodes of `document`. The overlay shows each
    // box where the element shows on the screen, but with no clip, so the
    // clip that the search leaves goes away.
    std::expected<void, Error> prepare(const Document& document) noexcept {
        if (const std::expected<void, Error> prepared = context_->prepare_layer_states(document);
            !prepared) {
            return prepared;
        }
        context_->clipped_ = false;
        context_->shape_clip_ = rkui_command_clip{};
        return {};
    }

    // Sets the transform of the paint to the transform of `node`, after
    // prepare() for its document.
    void use_transform(NodeIndex node) noexcept {
        context_->transform_ = context_->transforms_[context_->node_transforms_[node]];
    }

    // Gives the box of the element of `target`, with its transform set. The
    // element under the pointer and the focused element always have a box.
    std::expected<const LayoutBox*, Error> place(const Context::PointerTarget& target) noexcept {
        const Document& document = *context_->documents_[target.slot].document;
        if (const std::expected<void, Error> prepared = prepare(document); !prepared) {
            return std::unexpected(prepared.error());
        }
        use_transform(target.node);
        return &document.boxes()[target.node];
    }

    // Adds the area between `outer` and `inner`. A strip with no area adds
    // no quad.
    std::expected<void, Error> add_ring(const Bounds& outer, const Bounds& inner,
                                        Color color) noexcept {
        for (const Bounds& strip : ring(outer, inner)) {
            if (strip.right <= strip.left || strip.bottom <= strip.top) {
                continue;
            }
            // A solid quad also under a rotation, as the header promises:
            // add_solid() would give a rounded box there.
            if (const std::expected<void, Error> added =
                    context_->add_quad(RKUI_MATERIAL_SOLID, 0,
                                       Context::Quad{
                                           .left = strip.left,
                                           .top = strip.top,
                                           .right = strip.right,
                                           .bottom = strip.bottom,
                                           .u0 = 0.0F,
                                           .v0 = 0.0F,
                                           .u1 = 0.0F,
                                           .v1 = 0.0F,
                                       },
                                       color);
                !added) {
                return added;
            }
        }
        return {};
    }

    Context* context_;
};

void Context::set_debug_overlay(std::uint32_t flags) noexcept {
    if (flags != debug_overlay_) {
        debug_overlay_ = flags;
        dirty_ = true;
        full_paint_ = true;
    }
}

std::expected<void, Error> Context::paint_debug_overlay() noexcept {
    return DebugOverlay(*this).paint();
}

} // namespace rakit::ui
