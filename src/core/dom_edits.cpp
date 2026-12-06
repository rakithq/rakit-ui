#include "core/dom_edits.hpp"

#include "core/array.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/source_cursor.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

namespace {

// Compact the text of the edits when at least this many bytes are not used,
// and more than half of the text.
constexpr std::size_t min_unused_text = 4096;

} // namespace

DomEdits::DomEdits(const HostAllocator& allocator) noexcept
    : allocator_(allocator), edits_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
      text_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

std::expected<bool, Error> DomEdits::add_class(NodeIndex node, std::string_view name) noexcept {
    for (const DomEdit& old : of(node)) {
        if (is_class_edit(old.kind) && this->name(old) == name) {
            // A class that code removed goes to the end when code adds it
            // again. A class that code added keeps its place.
            if (old.kind != DomEditKind::class_removed) {
                return false;
            }
            return add(node, DomEditKind::class_added_last, name, {});
        }
    }
    return add(node, DomEditKind::class_added, name, {});
}

std::expected<bool, Error> DomEdits::remove_class(NodeIndex node, std::string_view name) noexcept {
    return add(node, DomEditKind::class_removed, name, {});
}

std::expected<bool, Error> DomEdits::set_attribute(NodeIndex node, std::string_view name,
                                                   std::string_view value) noexcept {
    return add(node, DomEditKind::attribute, name, value);
}

std::expected<bool, Error> DomEdits::remove_attribute(NodeIndex node,
                                                      std::string_view name) noexcept {
    return add(node, DomEditKind::attribute_removed, name, {});
}

std::expected<bool, Error> DomEdits::set_text(NodeIndex node, std::string_view text) noexcept {
    return add(node, DomEditKind::text, {}, text);
}

const DomEdit* DomEdits::find_text(std::span<const DomEdit> edits) noexcept {
    const auto found = std::ranges::find(edits, DomEditKind::text, &DomEdit::kind);
    return found == edits.end() ? nullptr : &*found;
}

const DomEdit* DomEdits::find_attribute(std::span<const DomEdit> edits,
                                        std::string_view name) const noexcept {
    for (const DomEdit& edit : edits) {
        if (is_attribute_edit(edit.kind) && this->name(edit) == name) {
            return &edit;
        }
    }
    return nullptr;
}

std::span<const DomEdit> DomEdits::of(NodeIndex node) const noexcept {
    const std::span<const DomEdit> all = edits_.span();
    const auto first = std::ranges::lower_bound(all, node, {}, &DomEdit::node);
    const auto last = std::ranges::upper_bound(first, all.end(), node, {}, &DomEdit::node);
    return {first, last};
}

template <class Drop> void DomEdits::remove_edits(NodeIndex node, Drop drop) noexcept {
    const std::span<DomEdit> all = edits_.span();
    const auto first = std::ranges::lower_bound(all, node, {}, &DomEdit::node);
    const auto last = std::ranges::upper_bound(first, all.end(), node, {}, &DomEdit::node);
    auto kept = first;
    for (auto edit = first; edit != last; ++edit) {
        if (drop(*edit)) {
            unused_text_ += edit->name_size + edit->value_size;
        } else {
            *kept++ = *edit;
        }
    }
    const auto end = std::ranges::copy(last, all.end(), kept).out;
    edits_.truncate(static_cast<std::size_t>(end - all.begin()));
}

bool DomEdits::replaces(DomEditKind kind, std::string_view name,
                        const DomEdit& old) const noexcept {
    if (is_class_edit(kind)) {
        return is_class_edit(old.kind) && this->name(old) == name;
    }
    if (is_attribute_edit(kind)) {
        // The new name is not in lower case yet.
        const bool same_name = equals_ignoring_ascii_case(name, this->name(old));
        return (is_attribute_edit(old.kind) && same_name) ||
               (is_class_edit(old.kind) && equals_ignoring_ascii_case(name, "class"));
    }
    return old.kind == DomEditKind::text;
}

std::expected<bool, Error> DomEdits::add(NodeIndex node, DomEditKind kind, std::string_view name,
                                         std::string_view value) noexcept {
    // The same change again changes nothing, as in a browser: a class or
    // an attribute keeps its place, and the next update does not bind the
    // document again.
    // It is the same only when no later edit changed the same thing: for
    // example, class edits after an edit of the class attribute.
    const std::span<const DomEdit> edits = of(node);
    for (std::size_t index = 0; index < edits.size(); ++index) {
        const DomEdit& old = edits[index];
        if (old.kind == kind && replaces(kind, name, old) && value == this->value(old) &&
            std::ranges::none_of(edits.subspan(index + 1), [&](const DomEdit& later) noexcept {
                return replaces(kind, name, later);
            })) {
            return false;
        }
    }
    compact();
    // Get all memory first, so that a failure changes nothing.
    if (const std::expected<void, Error> reserved = edits_.reserve_one_more(); !reserved) {
        return std::unexpected(reserved.error());
    }
    if (const std::expected<void, Error> reserved =
            text_.reserve(text_.size() + name.size() + value.size());
        !reserved) {
        return std::unexpected(reserved.error());
    }
    // A newer change of the same thing replaces the older one.
    remove_edits(node, [&](const DomEdit& edit) noexcept { return replaces(kind, name, edit); });
    const DomEdit edit{
        .node = node,
        .kind = kind,
        .name_offset = static_cast<std::uint32_t>(text_.size()),
        .name_size = static_cast<std::uint32_t>(name.size()),
        .value_offset = static_cast<std::uint32_t>(text_.size() + name.size()),
        .value_size = static_cast<std::uint32_t>(value.size()),
    };
    text_.append_within_capacity(std::span<const char>(name.data(), name.size()));
    if (kind == DomEditKind::attribute || kind == DomEditKind::attribute_removed) {
        for (char& character : text_.span().subspan(edit.name_offset, edit.name_size)) {
            character = to_ascii_lower(character);
        }
    }
    text_.append_within_capacity(std::span<const char>(value.data(), value.size()));
    // After the last edit of the node, so that its edits keep the order of
    // the calls.
    const std::span<DomEdit> before = edits_.span();
    const auto place = std::ranges::upper_bound(before, node, {}, &DomEdit::node);
    const auto index = static_cast<std::size_t>(place - before.begin());
    edits_.push_back_within_capacity(edit);
    // The middle iterator must come from the rotated span itself: MSVC
    // checks that the iterators belong to one span.
    const std::span<DomEdit> tail = edits_.span().subspan(index);
    std::ranges::rotate(tail, tail.end() - 1);
    return true;
}

void DomEdits::compact() noexcept {
    if (unused_text_ < min_unused_text || unused_text_ * 2 < text_.size()) {
        return;
    }
    Array<char> text(allocator_, RKUI_MEMORY_TAG_DOCUMENT);
    // When the host has no memory, the edits keep the old text.
    if (!text.reserve(text_.size() - unused_text_)) {
        return;
    }
    for (DomEdit& edit : edits_.span()) {
        const std::string_view name = this->name(edit);
        const std::string_view value = this->value(edit);
        edit.name_offset = static_cast<std::uint32_t>(text.size());
        text.append_within_capacity(std::span<const char>(name.data(), name.size()));
        edit.value_offset = static_cast<std::uint32_t>(text.size());
        text.append_within_capacity(std::span<const char>(value.data(), value.size()));
    }
    text_ = std::move(text);
    unused_text_ = 0;
}

} // namespace rakit::ui
