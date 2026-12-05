#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/style.hpp"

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

// A loaded HTML document with the style and the box of each node. The style,
// box and node of an element have the same index.
class Document {
  public:
    // Makes a document from a parsed tree. Reads the style of each element
    // and reports its warnings. Gives Error::out_of_memory when the host has
    // no memory.
    static std::expected<Document*, Error> create(Dom dom, const HostAllocator& allocator,
                                                  const DiagnosticSink& diagnostics) noexcept;

    Document(Dom dom, Array<Style> styles, Array<Box> boxes, Array<float> next_child_y) noexcept
        : dom_(std::move(dom)), styles_(std::move(styles)), boxes_(std::move(boxes)),
          next_child_y_(std::move(next_child_y)) {}

    [[nodiscard]] const Dom& dom() const noexcept { return dom_; }
    [[nodiscard]] std::span<const Style> styles() const noexcept { return styles_.span(); }
    [[nodiscard]] std::span<const Box> boxes() const noexcept { return boxes_.span(); }

    // Computes the box of each element. Needs no memory.
    void layout() noexcept;

  private:
    Dom dom_;
    Array<Style> styles_;
    Array<Box> boxes_;
    // For each element during layout: the top of its next child box.
    Array<float> next_child_y_;
};

} // namespace rakit::ui
