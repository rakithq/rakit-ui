#pragma once

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

enum class DomEditKind : std::uint8_t {
    // The attribute `name` has the value `value`.
    attribute,
    // The element does not have the attribute `name`.
    attribute_removed,
    // The class `name` is in the class attribute.
    class_added,
    // The class `name` is not in the class attribute.
    class_removed,
    // The class `name` is at the end of the class attribute: code removed it
    // and then added it again, as classList does.
    class_added_last,
    // The element has one text `value` in place of its children.
    text,
};

// True for an edit of the attribute `name`.
inline bool is_attribute_edit(DomEditKind kind) noexcept {
    return kind == DomEditKind::attribute || kind == DomEditKind::attribute_removed;
}

// True for an edit of the class `name` in the class attribute.
inline bool is_class_edit(DomEditKind kind) noexcept {
    return kind == DomEditKind::class_added || kind == DomEditKind::class_removed ||
           kind == DomEditKind::class_added_last;
}

// One change of native code to an element of the source tree.
struct DomEdit {
    NodeIndex node;
    DomEditKind kind;
    // The attribute name (in ASCII lower case) or the class name, in the
    // text of the edits.
    std::uint32_t name_offset;
    std::uint32_t name_size;
    // The attribute value or the text, in the text of the edits.
    std::uint32_t value_offset;
    std::uint32_t value_size;
};

// The changes of native code to the elements of the source tree of a
// document: rkui_element_add_class and the other change functions. Each
// bind of the document makes its bound tree with them. A newer change of the
// same thing replaces an older one, so the edits do not grow when the host
// changes the same thing again and again.
class DomEdits {
  public:
    explicit DomEdits(const HostAllocator& allocator) noexcept;

    // Each function gives true when the edits changed, and false when the
    // node has the same change already. It gives
    // Error::out_of_memory, and changes nothing, when the host has no
    // memory.
    std::expected<bool, Error> add_class(NodeIndex node, std::string_view name) noexcept;
    std::expected<bool, Error> remove_class(NodeIndex node, std::string_view name) noexcept;
    // `name` changes to ASCII lower case. A change of the class attribute
    // drops the class edits before it.
    std::expected<bool, Error> set_attribute(NodeIndex node, std::string_view name,
                                             std::string_view value) noexcept;

    std::expected<bool, Error> remove_attribute(NodeIndex node, std::string_view name) noexcept;
    std::expected<bool, Error> set_text(NodeIndex node, std::string_view text) noexcept;

    // The text edit in `edits`, or null.
    [[nodiscard]] static const DomEdit* find_text(std::span<const DomEdit> edits) noexcept;

    // The attribute edit of `name` (in lower case) in `edits`, or null.
    [[nodiscard]] const DomEdit* find_attribute(std::span<const DomEdit> edits,
                                                std::string_view name) const noexcept;

    // The edits of `node`, in the order of the calls.
    [[nodiscard]] std::span<const DomEdit> of(NodeIndex node) const noexcept;
    [[nodiscard]] std::string_view name(const DomEdit& edit) const noexcept {
        return {text_.data() + edit.name_offset, edit.name_size};
    }
    [[nodiscard]] std::string_view value(const DomEdit& edit) const noexcept {
        return {text_.data() + edit.value_offset, edit.value_size};
    }

  private:
    // True when a new edit of `kind` and `name` replaces the edit `old` of
    // the same node.
    [[nodiscard]] bool replaces(DomEditKind kind, std::string_view name,
                                const DomEdit& old) const noexcept;
    // Removes the edits of `node` for which `drop` gives true.
    template <class Drop> void remove_edits(NodeIndex node, Drop drop) noexcept;
    // Adds an edit after the other edits of its node, with copies of its
    // texts.
    std::expected<bool, Error> add(NodeIndex node, DomEditKind kind, std::string_view name,
                                   std::string_view value) noexcept;
    // Copies the texts of the edits into a new text array when most of the
    // text is not used any more.
    void compact() noexcept;

    HostAllocator allocator_;
    // Sorted by node; the edits of one node are in the order of the calls.
    Array<DomEdit> edits_;
    Array<char> text_;
    // The bytes of text_ that no edit uses.
    std::size_t unused_text_ = 0;
};

} // namespace rakit::ui
