#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/font_face.hpp"
#include "core/host_allocator.hpp"
#include "core/shape_cache.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <expected>
#include <limits>
#include <span>

namespace rakit::ui {

// True for a replaced element, an img: on a line, it is one box, as an
// inline-block.
[[nodiscard]] inline bool is_replaced(const Node& node) noexcept {
    return node.kind == NodeKind::element && node.name_or_text == "img";
}

// The inline content of a document: the text, the inline elements and the
// atomic boxes of each block container, with whitespace processed and text
// shaped, ready for line layout. It depends only on the styles, not on the
// viewport size, so a new layout does not shape the text again.

// The vertical metrics in px of the first available font of a style, rounded
// to whole px as a browser rounds them. All zero when the style has no font.
struct FontBoxMetrics {
    float ascent;
    float descent;
    float line_gap;
    // The widths that give the width of a text input, as in Chrome: the
    // average width of a character, and the width of the widest one, or 0
    // when the font has no valid average width.
    float character_width;
    float max_character_width;
};

// The size of the content box of a form control that its children do not
// give, as in Chrome, and its baseline from the top of the content box. A
// negative width means that the element has none.
struct IntrinsicSize {
    float width = -1.0F;
    float height = -1.0F;
    float baseline = -1.0F;
};

enum class InlineItemKind : std::uint8_t {
    // Glyphs of one text node, or of a part of it between forced breaks.
    text,
    // The start of an inline element: its left margin, border and padding.
    open,
    // The end of an inline element: its right margin, border and padding.
    close,
    // An inline-block, inline-flex or inline-grid, which a line holds as one
    // box.
    atomic,
    // A forced line break: a br element or a newline that white-space keeps.
    line_break,
};

struct InlineItem {
    InlineItemKind kind;
    // True when white-space lets the text of the item wrap.
    bool wraps;
    // The text node of a text item or of a newline, else the element.
    NodeIndex node;
    // The element whose style the item uses: the parent of a text node, else
    // the element itself.
    NodeIndex style_node;
    // The glyphs of a text item.
    std::uint32_t first_glyph;
    std::uint32_t glyph_count;
    // The largest ascent and descent in px of the fonts of a text item, for
    // line-height: normal.
    float ascent;
    float descent;
};

// A soft wrap opportunity after the glyph.
constexpr std::uint8_t glyph_break_after = 1U;
// A space: it hangs at the end of a line that wraps, and justify stretches it.
constexpr std::uint8_t glyph_space = 2U;
// A space that white-space collapses: it goes away at the start of a line.
constexpr std::uint8_t glyph_collapsible = 4U;
// A tab that white-space keeps: it goes to the next tab stop, and its
// advance is the distance between two tab stops.
constexpr std::uint8_t glyph_tab = 8U;
// The distance between two tab stops in spaces: the initial tab-size.
constexpr float tab_size_spaces = 8.0F;

struct InlineGlyph {
    std::uint32_t glyph;
    // The index of the font face in the font faces of the document.
    std::uint16_t face;
    std::uint8_t flags;
    // In px. The advance has the letter-spacing.
    float advance;
    float x_offset;
    // Up from the baseline.
    float y_offset;
    // The font size in px.
    float size;
    // The byte offset of the first character of the cluster of the glyph in
    // the text of its item, after white-space.
    std::uint32_t cluster;
};

// A run of inline content: the lines of a block container, or of an
// anonymous block between the block-level children of a container.
struct InlineRun {
    // The node whose box holds the lines: the block container, or a text
    // node that is a flex item.
    NodeIndex container;
    // The first and the last child of the container in the run. For a text
    // node that is a flex item, both are the text node.
    NodeIndex first_node;
    NodeIndex last_node;
    std::uint32_t first_item;
    std::uint32_t item_count;
    // The glyphs of the ellipsis for text-overflow, or a count of 0.
    std::uint32_t first_ellipsis_glyph;
    std::uint32_t ellipsis_glyph_count;
};

constexpr std::uint32_t no_run = std::numeric_limits<std::uint32_t>::max();

// The node whose run holds the text node `text`: its nearest block or
// inline-block parent, or the text itself when it is a flex item. no_node
// when there is none.
[[nodiscard]] NodeIndex run_container(const Dom& dom, std::span<const Style> styles,
                                      NodeIndex text) noexcept;

class InlineContent {
  public:
    // Builds the inline content of a document. Reports a warning when text
    // has no font. With a cache, it shapes only text that the cache does not
    // have, and starts a new build of the cache. With `previous`, the content
    // of the same nodes and styles before a change of text, and `changed`,
    // one byte for each node that is 1 for a text node whose text changed, it
    // copies the runs of the containers with no changed text. Gives
    // Error::out_of_memory when the host has no memory.
    static std::expected<InlineContent, Error>
    build(const Dom& dom, std::span<const Style> styles, std::span<const FontFace> faces,
          const HostAllocator& allocator, const DiagnosticSink& diagnostics,
          ShapeCache* cache = nullptr, const InlineContent* previous = nullptr,
          std::span<const std::uint8_t> changed = {}) noexcept;

    explicit InlineContent(const HostAllocator& allocator) noexcept
        : runs_(allocator, RKUI_MEMORY_TAG_TEXT), items_(allocator, RKUI_MEMORY_TAG_TEXT),
          glyphs_(allocator, RKUI_MEMORY_TAG_TEXT), run_starts_(allocator, RKUI_MEMORY_TAG_TEXT),
          metrics_(allocator, RKUI_MEMORY_TAG_TEXT), intrinsic_(allocator, RKUI_MEMORY_TAG_TEXT) {}

    [[nodiscard]] std::span<const InlineRun> runs() const noexcept { return runs_.span(); }
    [[nodiscard]] std::span<const InlineItem> items() const noexcept { return items_.span(); }
    [[nodiscard]] std::span<const InlineGlyph> glyphs() const noexcept { return glyphs_.span(); }
    [[nodiscard]] std::span<const InlineItem> items(const InlineRun& run) const noexcept {
        return items_.span().subspan(run.first_item, run.item_count);
    }
    [[nodiscard]] std::span<const InlineGlyph> glyphs(const InlineItem& item) const noexcept {
        return glyphs_.span().subspan(item.first_glyph, item.glyph_count);
    }
    [[nodiscard]] std::span<const InlineGlyph> ellipsis(const InlineRun& run) const noexcept {
        return glyphs_.span().subspan(run.first_ellipsis_glyph, run.ellipsis_glyph_count);
    }

    // The run that starts at `node`, or no_run. With no content, there are
    // no runs.
    [[nodiscard]] std::uint32_t run_at(NodeIndex node) const noexcept {
        return node < run_starts_.size() ? run_starts_[node] : no_run;
    }

    // The metrics of the first available font of the style of an element.
    // A text node has the metrics of its parent.
    [[nodiscard]] FontBoxMetrics metrics(NodeIndex node) const noexcept {
        return node < metrics_.size() ? metrics_[node] : FontBoxMetrics{};
    }
    // The intrinsic size of a form control.
    [[nodiscard]] IntrinsicSize intrinsic(NodeIndex node) const noexcept {
        return node < intrinsic_.size() ? intrinsic_[node] : IntrinsicSize{};
    }

  private:
    friend class InlineBuilder;

    Array<InlineRun> runs_;
    Array<InlineItem> items_;
    Array<InlineGlyph> glyphs_;
    // For each node, the run that starts at it, or no_run.
    Array<std::uint32_t> run_starts_;
    Array<FontBoxMetrics> metrics_;
    Array<IntrinsicSize> intrinsic_;
};

} // namespace rakit::ui
