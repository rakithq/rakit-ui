#include "core/document.hpp"

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/font_face.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"
#include "core/text_writer.hpp"
#include "rakit_ui.h"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

// Reports the first element that is nested deeper than the layout allows.
void report_deep_element(const Dom& dom, const DiagnosticSink& diagnostics,
                         std::span<LayoutScratch> depths) noexcept {
    const std::span<const Node> nodes = dom.nodes();
    for (NodeIndex index = 0; index < nodes.size(); ++index) {
        const Node& node = nodes[index];
        const std::uint32_t depth = node.parent == no_node ? 1 : depths[node.parent].depth + 1;
        depths[index].depth = depth;
        if (depth > max_layout_depth && node.kind == NodeKind::element) {
            MessageBuilder message;
            message.append("the element is nested more than ");
            write_decimal(message, max_layout_depth, 0, 0);
            message.append(" levels deep: it and its children have no box");
            diagnostics.report(Severity::warning, node.position, message.view());
            return;
        }
    }
}

// An array with a place for each glyph of `content`.
std::expected<Array<GlyphPlace>, Error> make_places(const InlineContent& content,
                                                    const HostAllocator& allocator) noexcept {
    Array<GlyphPlace> places(allocator, RKUI_MEMORY_TAG_TEXT);
    if (const std::expected<void, Error> reserved = places.reserve(content.glyphs().size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < content.glyphs().size(); ++index) {
        places.push_back_within_capacity(GlyphPlace{.x = 0.0F, .y = 0.0F});
    }
    return places;
}

} // namespace

std::expected<Document*, Error>
Document::create(Dom dom, StyleSheetList sheet_list, std::span<const StyleSheetInput> sheets,
                 std::span<const FontFace> faces, const Viewport& viewport,
                 const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept {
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
    Array<StyleSheetInput> quiet_sheets(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = quiet_sheets.reserve(sheets.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (const StyleSheetInput& input : sheets) {
        quiet_sheets.push_back_within_capacity(StyleSheetInput{
            .sheet = input.sheet,
            .diagnostics = DiagnosticSink::none(),
            .user_agent = input.user_agent,
        });
    }
    const std::size_t count = dom.nodes().size();
    Array<LayoutBox> boxes(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = boxes.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    Array<LayoutScratch> scratch(allocator, RKUI_MEMORY_TAG_DOCUMENT);
    if (const std::expected<void, Error> reserved = scratch.reserve(count); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < count; ++index) {
        boxes.push_back_within_capacity(LayoutBox{});
        scratch.push_back_within_capacity(LayoutScratch{});
    }
    report_deep_element(dom, diagnostics, scratch.span());
    std::expected<InlineContent, Error> content =
        InlineContent::build(dom, computed->styles(), faces, allocator, diagnostics);
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator);
    if (!places) {
        return std::unexpected(places.error());
    }
    return allocator.create<Document>(
        RKUI_MEMORY_TAG_DOCUMENT, std::move(dom), std::move(sheet_list), std::move(quiet_sheets),
        std::move(*inline_styles), std::move(*computed), std::move(*content), std::move(*places),
        std::move(boxes), std::move(scratch), allocator);
}

std::expected<void, Error> Document::restyle(const Viewport& viewport) noexcept {
    std::expected<ComputedStyles, Error> computed = compute_styles(
        dom_, inline_styles_, sheets_.span(), DiagnosticSink::none(), viewport, allocator_);
    if (!computed) {
        return std::unexpected(computed.error());
    }
    // The text depends on the styles, so it gets its fonts and its shape
    // again.
    std::expected<InlineContent, Error> content = InlineContent::build(
        dom_, computed->styles(), font_faces_.span(), allocator_, DiagnosticSink::none());
    if (!content) {
        return std::unexpected(content.error());
    }
    std::expected<Array<GlyphPlace>, Error> places = make_places(*content, allocator_);
    if (!places) {
        return std::unexpected(places.error());
    }
    computed_ = std::move(*computed);
    inline_content_ = std::move(*content);
    places_ = std::move(*places);
    needs_layout_ = true;
    return {};
}

void Document::layout(const Viewport& viewport) noexcept {
    compute_layout(dom_.nodes(), computed_.styles(), &inline_content_, viewport, boxes_.span(),
                   scratch_.span(), places_.span());
    needs_layout_ = false;
}

} // namespace rakit::ui
