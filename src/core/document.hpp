#pragma once

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/event_handlers.hpp"
#include "core/font_face.hpp"
#include "core/host_allocator.hpp"
#include "core/inline_content.hpp"
#include "core/layout.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

// The style sheets of a document, in cascade order. Destroys each sheet.
class StyleSheetList {
  public:
    explicit StyleSheetList(const HostAllocator& allocator) noexcept
        : allocator_(allocator), sheets_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}
    ~StyleSheetList() {
        for (const Entry& entry : sheets_.span()) {
            allocator_.destroy(entry.sheet, RKUI_MEMORY_TAG_DOCUMENT);
        }
    }
    StyleSheetList(const StyleSheetList&) = delete;
    StyleSheetList& operator=(const StyleSheetList&) = delete;
    StyleSheetList(StyleSheetList&& other) noexcept = default;
    StyleSheetList& operator=(StyleSheetList&&) = delete;

    // Gets room for one more sheet, so that add() cannot fail.
    std::expected<void, Error> reserve_one_more() noexcept { return sheets_.reserve_one_more(); }
    // Takes ownership of `sheet`. Call reserve_one_more() first.
    void add(StyleSheet* sheet) noexcept {
        sheets_.push_back_within_capacity(Entry{.sheet = sheet});
    }

  private:
    // A struct, so that the array copies a plain object and not a pointer to
    // a pointer.
    struct Entry {
        StyleSheet* sheet;
    };

    HostAllocator allocator_;
    Array<Entry> sheets_;
};

// A loaded HTML document with its style sheets, and the style and the box of
// each node. The style, box and node of an element have the same index.
class Document {
  public:
    // Makes a document from a parsed tree and its style sheets. Reads the
    // style attributes, computes the style of each element for `viewport`
    // and reports its warnings. `sheets` has the diagnostic sink of each
    // sheet in `sheet_list`, and the user agent sheet, which must live as
    // long as the document. Gives Error::out_of_memory when the host has no
    // memory.
    // `faces` are the font faces that the document gets with
    // set_font_faces() after it is made.
    static std::expected<Document*, Error>
    create(Dom dom, StyleSheetList sheet_list, std::span<const StyleSheetInput> sheets,
           std::span<const FontFace> faces, const Viewport& viewport,
           const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept;

    Document(Dom dom, StyleSheetList sheet_list, Array<StyleSheetInput> sheets,
             InlineStyles inline_styles, ComputedStyles computed, InlineContent inline_content,
             Array<GlyphPlace> places, Array<LayoutBox> boxes, Array<LayoutScratch> scratch,
             Array<std::uint8_t> states, EventHandlers handlers,
             const HostAllocator& allocator) noexcept
        : dom_(std::move(dom)), sheet_list_(std::move(sheet_list)), sheets_(std::move(sheets)),
          inline_styles_(std::move(inline_styles)), computed_(std::move(computed)),
          inline_content_(std::move(inline_content)), places_(std::move(places)),
          boxes_(std::move(boxes)), scratch_(std::move(scratch)), states_(std::move(states)),
          handlers_(std::move(handlers)), path_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          font_faces_(allocator, RKUI_MEMORY_TAG_DOCUMENT), allocator_(allocator) {}

    [[nodiscard]] const Dom& dom() const noexcept { return dom_; }
    [[nodiscard]] const EventHandlers& handlers() const noexcept { return handlers_; }
    // The path of the HTML file, as the host gave it to the load.
    [[nodiscard]] std::string_view path() const noexcept { return {path_.data(), path_.size()}; }
    // Keeps a copy of the path of the HTML file. Gives Error::out_of_memory
    // when the host has no memory.
    std::expected<void, Error> set_path(std::string_view path) noexcept;
    // The font faces of the @font-face rules of the style sheets, in cascade
    // order.
    [[nodiscard]] std::span<const FontFace> font_faces() const noexcept {
        return font_faces_.span();
    }
    void set_font_faces(Array<FontFace> faces) noexcept { font_faces_ = std::move(faces); }
    [[nodiscard]] const ComputedStyles& computed() const noexcept { return computed_; }
    [[nodiscard]] std::span<const Style> styles() const noexcept { return computed_.styles(); }
    [[nodiscard]] std::span<const LayoutBox> boxes() const noexcept { return boxes_.span(); }
    [[nodiscard]] const InlineContent& inline_content() const noexcept { return inline_content_; }
    // The place of each glyph of the inline content after the last layout.
    [[nodiscard]] std::span<const GlyphPlace> glyph_places() const noexcept {
        return places_.span();
    }
    // True when the node is an element with a box in a flex container.
    [[nodiscard]] bool is_flex_item(NodeIndex node) const noexcept {
        const NodeIndex parent = dom_.nodes()[node].parent;
        return parent != no_node && styles()[parent].display == Display::flex &&
               styles()[node].display != Display::none;
    }

    // True when the styles changed after the last layout.
    [[nodiscard]] bool needs_layout() const noexcept { return needs_layout_; }
    // True when the state of an element changed after the last restyle.
    [[nodiscard]] bool needs_restyle() const noexcept { return needs_restyle_; }

    // The element under a point in viewport coordinates, from the
    // boxes of the last layout: the last element in document order whose
    // border box holds the point, because it is drawn last, and that does
    // not have pointer-events: none. In the viewport
    // but outside all boxes, it is the html element, as in a browser. Gives
    // no_node when no element is there.
    [[nodiscard]] NodeIndex hit_test(float x_position, float y_position,
                                     const Viewport& viewport) const noexcept;

    // Gives :hover to `node` and its parents, and takes it from all other
    // elements. no_node takes it from all elements. Gives true when an
    // element changed: then the document needs a restyle.
    bool set_hover(NodeIndex node) noexcept;
    // Gives :active to `node` and its parents, as set_hover() gives :hover.
    bool set_active(NodeIndex node) noexcept;
    // Gives :focus to `node` only, and takes it from the element before.
    // no_node takes it away. Gives true when an element changed.
    bool set_focus(NodeIndex node) noexcept;
    // Gives :active to `node` only, for a press of the accept key, as a
    // browser does for Space. It stays with the :active of the pointer.
    bool set_key_active(NodeIndex node) noexcept;

    // Computes the styles again for a new viewport, with no diagnostics:
    // the load gave them. Gives Error::out_of_memory, and keeps the old
    // styles, when the host has no memory.
    std::expected<void, Error> restyle(const Viewport& viewport) noexcept;

    // Computes the box of each element. Needs no memory.
    void layout(const Viewport& viewport) noexcept;

  private:
    // Sets or clears the bit `state` of `node` and its parents. no_node does
    // nothing.
    void set_state(NodeIndex node, std::uint8_t state, bool set) noexcept;
    // Sets or clears the bit `state` of `node` only. no_node does nothing.
    void set_own_state(NodeIndex node, std::uint8_t state, bool set) noexcept;
    // Sets the :active bits of the pointer and of the accept key again,
    // after one of them was cleared.
    void restore_active() noexcept;
    // Moves the bit `state` from `current` and its parents to `node` and its
    // parents, and sets `current` to `node`. Gives true when it changed.
    bool move_state(NodeIndex& current, NodeIndex node, std::uint8_t state) noexcept;

    Dom dom_;
    // The computed styles refer to the text of the sheets and of the DOM, so
    // these stay as long as the document.
    StyleSheetList sheet_list_;
    // The sheets for the cascade, with sinks that drop all diagnostics.
    Array<StyleSheetInput> sheets_;
    InlineStyles inline_styles_;
    ComputedStyles computed_;
    InlineContent inline_content_;
    Array<GlyphPlace> places_;
    Array<LayoutBox> boxes_;
    Array<LayoutScratch> scratch_;
    // The state bits of each node, for the pseudo-classes.
    Array<std::uint8_t> states_;
    EventHandlers handlers_;
    Array<char> path_;
    Array<FontFace> font_faces_;
    HostAllocator allocator_;
    bool needs_layout_ = true;
    bool needs_restyle_ = false;
    // The element with :hover that the pointer is over, or no_node.
    NodeIndex hover_node_ = no_node;
    // The element with :active that a press started on, or no_node.
    NodeIndex active_node_ = no_node;
    // The element with :focus, or no_node.
    NodeIndex focus_node_ = no_node;
    // The element with :active from the accept key, or no_node.
    NodeIndex key_active_node_ = no_node;
};

} // namespace rakit::ui
