#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {

using NodeIndex = std::uint32_t;
constexpr NodeIndex no_node = std::numeric_limits<NodeIndex>::max();

enum class NodeKind : std::uint8_t {
    element,
    text,
};

struct Attribute {
    // In ASCII lower case.
    std::string_view name;
    // With character references changed to their characters.
    std::string_view value;
    // The place of the first character of the value in the source file.
    SourcePosition value_position;
    // True when the value is the same text as the source: it had no
    // character references. Only then is each place in the value at the same
    // offset as in the source.
    bool value_is_source_text;
};

struct Node {
    NodeKind kind;
    // For an element: the tag name in ASCII lower case. For text: the text,
    // with character references changed to their characters.
    std::string_view name_or_text;
    NodeIndex parent;
    NodeIndex first_child;
    NodeIndex next_sibling;
    NodeIndex previous_sibling;
    std::uint32_t first_attribute;
    std::uint32_t attribute_count;
    // The place of the start tag or of the first character of the text.
    SourcePosition position;
};

// Links the new node `index`, which has its parent, after `last`: the last
// child of the parent until now, or no_node. `last` becomes `index`.
inline void link_after(std::span<Node> nodes, NodeIndex index, NodeIndex& last) noexcept {
    if (last != no_node) {
        nodes[last].next_sibling = index;
        nodes[index].previous_sibling = last;
    } else if (nodes[index].parent != no_node) {
        nodes[nodes[index].parent].first_child = index;
    }
    last = index;
}

// The tab index of an element with no valid tabindex attribute.
constexpr std::int64_t no_tab_index = std::numeric_limits<std::int64_t>::min();

// The tree of a parsed HTML document. Nodes are in document order, so the
// parent of a node always comes before it. The top-level nodes have no parent.
class Dom {
  public:
    Dom(Array<Node> nodes, Array<Attribute> attributes, Array<char> text) noexcept
        : nodes_(std::move(nodes)), attributes_(std::move(attributes)), text_(std::move(text)) {}

    [[nodiscard]] std::span<const Node> nodes() const noexcept { return nodes_.span(); }

    [[nodiscard]] std::span<const Attribute> attributes(const Node& node) const noexcept {
        return attributes_.span().subspan(node.first_attribute, node.attribute_count);
    }

    // Points the text node `node` at other text, which must live as long as
    // the tree or until the next change of the node.
    void set_text(NodeIndex node, std::string_view text) noexcept {
        nodes_[node].name_or_text = text;
    }

    // The attribute of `node` with the name `name` (in lower case), or null.
    [[nodiscard]] const Attribute* find_attribute(const Node& node,
                                                  std::string_view name) const noexcept {
        for (const Attribute& attribute : attributes(node)) {
            if (attribute.name == name) {
                return &attribute;
            }
        }
        return nullptr;
    }

    // True for a form control that is disabled: a button or an input with
    // the disabled attribute.
    [[nodiscard]] bool is_disabled(const Node& node) const noexcept {
        return is_form_control(node) && find_attribute(node, "disabled") != nullptr;
    }

    // True for a form control that is not disabled.
    [[nodiscard]] bool is_enabled(const Node& node) const noexcept {
        return is_form_control(node) && find_attribute(node, "disabled") == nullptr;
    }

    // The first element in document order with the id `element_id`, or
    // no_node. An empty id is not an id, so no element has it, as in a
    // browser.
    [[nodiscard]] NodeIndex find_by_id(std::string_view element_id) const noexcept {
        if (element_id.empty()) {
            return no_node;
        }
        // Only elements have attributes.
        const std::span<const Node> all = nodes();
        for (NodeIndex index = 0; index < all.size(); ++index) {
            if (const Attribute* attribute = find_attribute(all[index], "id");
                attribute != nullptr && attribute->value == element_id) {
                return index;
            }
        }
        return no_node;
    }

    // The value of the tabindex attribute of `node`, or no_tab_index when it
    // has none or the value is not an integer, with the HTML rules for
    // integers: spaces first, a sign, then digits; the text after them does
    // not count.
    [[nodiscard]] std::int64_t tab_index(const Node& node) const noexcept {
        const Attribute* attribute = find_attribute(node, "tabindex");
        if (attribute == nullptr) {
            return no_tab_index;
        }
        const std::string_view text = attribute->value;
        std::size_t index = 0;
        while (index < text.size() &&
               (text[index] == ' ' || text[index] == '\t' || text[index] == '\n' ||
                text[index] == '\f' || text[index] == '\r')) {
            ++index;
        }
        bool negative = false;
        if (index < text.size() && (text[index] == '-' || text[index] == '+')) {
            negative = text[index] == '-';
            ++index;
        }
        const std::size_t first_digit = index;
        std::int64_t value = 0;
        // A value outside the 32-bit range is not valid, as in Chrome.
        constexpr std::int64_t limit = 2147483648;
        constexpr std::int64_t decimal = 10;
        while (index < text.size() && text[index] >= '0' && text[index] <= '9') {
            value = (value * decimal) + (text[index] - '0');
            if (value > limit) {
                return no_tab_index;
            }
            ++index;
        }
        if (index == first_digit || (!negative && value == limit)) {
            return no_tab_index;
        }
        return negative ? -value : value;
    }

    // True for an element that can get the focus: a form control that is
    // not disabled, or an element with a valid tabindex attribute that is
    // not a disabled form control.
    [[nodiscard]] bool is_focusable(const Node& node) const noexcept {
        if (node.kind != NodeKind::element || is_disabled(node)) {
            return false;
        }
        return is_form_control(node) || tab_index(node) != no_tab_index;
    }

    // True for the html or the body element. The UI does not use a pointer
    // over them, so that a document over the game does not take all of its
    // input.
    [[nodiscard]] static bool is_html_or_body(const Node& node) noexcept {
        return node.kind == NodeKind::element &&
               (node.name_or_text == "html" || node.name_or_text == "body");
    }

    // True when `text` points into the text of this tree.
    [[nodiscard]] bool owns(const char* text) const noexcept {
        const auto address = reinterpret_cast<std::uintptr_t>(text);
        const auto start = reinterpret_cast<std::uintptr_t>(text_.data());
        return text != nullptr && address >= start && address < start + text_.size();
    }

    // True for an element that can be disabled: a button or an input.
    [[nodiscard]] static bool is_form_control(const Node& node) noexcept {
        return node.kind == NodeKind::element &&
               (node.name_or_text == "button" || node.name_or_text == "input");
    }

  private:
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    // Holds the characters of all names, values and text. Its capacity never
    // changes after the parse, so the string views stay valid.
    Array<char> text_;
};

} // namespace rakit::ui
