#include "core/document.hpp"

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// Elements that a browser does not show: the head and its content, and the
// content of a template.
bool has_no_box(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 5> hidden = {
        "head", "title", "meta", "link", "template",
    };
    return std::ranges::find(hidden, name) != hidden.end();
}

} // namespace

std::expected<Document*, Error> Document::create(Dom dom, StyleSheetList sheet_list,
                                                 std::span<const StyleSheetInput> sheets,
                                                 const Viewport& viewport,
                                                 const HostAllocator& allocator,
                                                 const DiagnosticSink& diagnostics) noexcept {
    std::expected<InlineStyles, Error> inline_styles =
        InlineStyles::create(dom, allocator, diagnostics);
    if (!inline_styles) {
        return std::unexpected(inline_styles.error());
    }
    std::expected<ComputedStyles, Error> computed =
        compute_styles(dom, *inline_styles, sheets, diagnostics, viewport, allocator);
    if (!computed) {
        return std::unexpected(computed.error());
    }
    const std::size_t count = dom.nodes().size();
    Array<Box> boxes(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = boxes.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    Array<float> next_child_y(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = next_child_y.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < count; ++index) {
        boxes.push_back_within_capacity(Box{});
        next_child_y.push_back_within_capacity(0.0F);
    }
    return allocator.create<Document>(
        RKUI_MEMORY_TAG_DOCUMENT, std::move(dom), std::move(sheet_list), std::move(*inline_styles),
        std::move(*computed), std::move(boxes), std::move(next_child_y));
}

void Document::layout() noexcept {
    // Block flow: each element box starts below the box of the element
    // before it in the same parent. There are no margins and no padding yet,
    // so each box starts at x 0, the left edge of all its parents. The
    // nodes are in document order, so a parent always has its box before its
    // children.
    float next_top_level_y = 0.0F;
    const std::span<const Node> nodes = dom_.nodes();
    for (std::size_t index = 0; index < nodes.size(); ++index) {
        const Node& node = nodes[index];
        Box& box = boxes_[index];
        box = Box{.displayed = false, .x = 0.0F, .y = 0.0F, .width = 0.0F, .height = 0.0F};
        const bool top_level = node.parent == no_node;
        if (node.kind != NodeKind::element || has_no_box(node.name_or_text) ||
            (!top_level && !boxes_[node.parent].displayed)) {
            continue;
        }
        float& flow_y = top_level ? next_top_level_y : next_child_y_[node.parent];
        box.displayed = true;
        box.y = flow_y;
        const Style& style = computed_.styles()[index];
        box.width = style.width.type == LengthType::pixels ? style.width.value : 0.0F;
        box.height = style.height.type == LengthType::pixels ? style.height.value : 0.0F;
        flow_y += box.height;
        next_child_y_[index] = box.y;
    }
}

} // namespace rakit::ui
