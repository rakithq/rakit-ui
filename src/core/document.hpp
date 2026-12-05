#pragma once

#include "core/array.hpp"
#include "core/cascade.hpp"
#include "core/css_parser.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <expected>
#include <span>
#include <utility>

namespace rakit::ui {

// The place and size of the box of an element, in pixels.
struct Box {
    // False for an element with no box (for example in the head) and for text.
    bool displayed;
    float x;
    float y;
    float width;
    float height;
};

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
    // style attributes, computes the style of each element and reports its
    // warnings. `sheets` has the diagnostic sink of each sheet in
    // `sheet_list`. Gives Error::out_of_memory when the host has no memory.
    static std::expected<Document*, Error> create(Dom dom, StyleSheetList sheet_list,
                                                  std::span<const StyleSheetInput> sheets,
                                                  const Viewport& viewport,
                                                  const HostAllocator& allocator,
                                                  const DiagnosticSink& diagnostics) noexcept;

    Document(Dom dom, StyleSheetList sheet_list, InlineStyles inline_styles,
             ComputedStyles computed, Array<Box> boxes, Array<float> next_child_y) noexcept
        : dom_(std::move(dom)), sheet_list_(std::move(sheet_list)),
          inline_styles_(std::move(inline_styles)), computed_(std::move(computed)),
          boxes_(std::move(boxes)), next_child_y_(std::move(next_child_y)) {}

    [[nodiscard]] const Dom& dom() const noexcept { return dom_; }
    [[nodiscard]] const ComputedStyles& computed() const noexcept { return computed_; }
    [[nodiscard]] std::span<const Style> styles() const noexcept { return computed_.styles(); }
    [[nodiscard]] std::span<const Box> boxes() const noexcept { return boxes_.span(); }

    // Computes the box of each element. Needs no memory.
    void layout() noexcept;

  private:
    Dom dom_;
    // The computed styles refer to the text of the sheets and of the DOM, so
    // these stay as long as the document.
    StyleSheetList sheet_list_;
    InlineStyles inline_styles_;
    ComputedStyles computed_;
    Array<Box> boxes_;
    // For each element during layout: the top of its next child box.
    Array<float> next_child_y_;
};

} // namespace rakit::ui
