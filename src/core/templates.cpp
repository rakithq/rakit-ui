#include "core/templates.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "core/repeat_filter.hpp"
#include "core/source_cursor.hpp"
#include "core/text_writer.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

constexpr std::uint32_t no_use = 0xFFFFFFFFU;

// The most nodes that all checks for content of slots look at, so that the
// checks take a short time also in a file with many slots and children.
constexpr std::uint32_t max_content_steps = std::uint32_t{1} << 22U;

// The most slots that the check for content of one slot looks into.
constexpr std::uint32_t max_content_checks = 256;

// The most nodes that the expansion adds to the nodes of the file. Each
// level of templates can double the nodes, so a few levels could make more
// nodes than the memory holds, and later steps (such as the layout of text)
// take long for many nodes.
constexpr std::size_t max_added_nodes = 65535;

// The most uses of templates in each other. A deep tree costs a lot in each
// later step, and so many levels are a mistake.
constexpr std::uint32_t max_nesting = 32;

bool is_ascii_lower(char character) noexcept {
    return character >= 'a' && character <= 'z';
}

// True for a name with a hyphen that HTML keeps for SVG and MathML elements,
// so that it is not a custom tag name.
bool is_reserved_name(std::string_view name) noexcept {
    constexpr std::array<std::string_view, 8> reserved = {
        "annotation-xml", "color-profile",    "font-face",      "font-face-src",
        "font-face-uri",  "font-face-format", "font-face-name", "missing-glyph",
    };
    return std::ranges::find(reserved, name) != reserved.end();
}

bool is_template(const Node& node) noexcept {
    return node.kind == NodeKind::element && node.name_or_text == "template";
}

bool is_link(const Node& node) noexcept {
    return node.kind == NodeKind::element && node.name_or_text == "link";
}

bool is_slot(const Node& node) noexcept {
    return node.kind == NodeKind::element && node.name_or_text == "slot";
}

// A template that a custom tag can use.
struct TemplateDefinition {
    std::string_view name;
    NodeIndex node;
};

// One expanded custom tag.
struct Use {
    NodeIndex host;
    NodeIndex definition;
    // The use whose template holds the host, or no_use.
    std::uint32_t outer;
    // The number of uses that hold the content of this use, this use
    // included.
    std::uint32_t depth;
    // The first of the slots that got the content of the use, or no_slot.
    std::uint32_t first_filled;
};

constexpr std::uint32_t no_slot = 0xFFFFFFFFU;

// A slot that got the content of its use. As in a browser, only the first
// slot with a name gets it.
struct FilledSlot {
    std::string_view name;
    // The next slot of the same use, or no_slot.
    std::uint32_t next;
};

// A list of sibling nodes of the source that the expansion copies.
struct Frame {
    // The next node of the list to copy, or no_node.
    NodeIndex next;
    // The parent of the copies in the new tree, or no_node.
    NodeIndex parent;
    // The use whose template holds the nodes, or no_use.
    std::uint32_t use;
    // For the children of a use in a slot: true, and the name of the slot.
    // The frame then copies only the nodes that go to the slot.
    bool assigned;
    std::string_view slot;
};

class Expander {
  public:
    Expander(std::span<const Node> nodes, std::span<const Attribute> attributes,
             const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept
        : source_(nodes), source_attributes_(attributes), diagnostics_(diagnostics),
          definitions_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          uses_(allocator, RKUI_MEMORY_TAG_DOCUMENT), filled_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          frames_(allocator, RKUI_MEMORY_TAG_DOCUMENT), nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          attributes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          last_children_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<Dom, Error> run(Array<char> text) noexcept {
        if (const std::expected<void, Error> found = find_definitions(); !found) {
            return std::unexpected(found.error());
        }
        if (const std::expected<void, Error> walked = walk(); !walked) {
            return std::unexpected(walked.error());
        }
        return Dom(std::move(nodes_), std::move(attributes_), std::move(text));
    }

  private:
    std::expected<void, Error> find_definitions() noexcept {
        for (NodeIndex index = 0; index < source_.size(); ++index) {
            const Node& node = source_[index];
            if (is_link(node) && is_in_template(index)) {
                // A copy of the link for each use would load the sheet
                // again for each use.
                diagnostics_.report(Severity::warning, node.position,
                                    "a link in a template is not used: put it in the head of the "
                                    "document");
                continue;
            }
            if (!is_template(node)) {
                continue;
            }
            if (is_in_template(index)) {
                diagnostics_.report(Severity::warning, node.position,
                                    "a template in a template is not used");
                continue;
            }
            const Attribute* template_id = find_attribute(node, "id");
            if (template_id == nullptr) {
                diagnostics_.report(Severity::warning, node.position,
                                    "the template has no id, so no custom tag can use it");
                continue;
            }
            if (is_reserved_name(template_id->value)) {
                diagnostics_.report(Severity::warning, node.position,
                                    MessageBuilder()
                                        .append("the template id '")
                                        .append(template_id->value)
                                        .append("' is a name that HTML keeps for other elements")
                                        .view());
                continue;
            }
            if (!is_custom_element_name(template_id->value)) {
                diagnostics_.report(Severity::warning, node.position,
                                    MessageBuilder()
                                        .append("the template id '")
                                        .append(template_id->value)
                                        .append("' is not a custom tag name: it must start with "
                                                "a lower case letter, have a hyphen, and have "
                                                "only lower case letters, digits, '-', '.' and "
                                                "'_'")
                                        .view());
                continue;
            }
            if (find_definition(template_id->value) != nullptr) {
                diagnostics_.report(Severity::warning, node.position,
                                    MessageBuilder()
                                        .append("a template with the id '")
                                        .append(template_id->value)
                                        .append("' is already set; the first one is used")
                                        .view());
                continue;
            }
            if (const std::expected<void, Error> added = definitions_.push_back(
                    TemplateDefinition{.name = template_id->value, .node = index});
                !added) {
                return added;
            }
            // Keep the definitions in the order of their names, for
            // find_definition().
            const std::span<TemplateDefinition> all = definitions_.span();
            const auto place = std::ranges::lower_bound(
                all.first(all.size() - 1), template_id->value, {}, &TemplateDefinition::name);
            std::rotate(place, all.end() - 1, all.end());
        }
        return {};
    }

    // Copies the top-level nodes and all nodes in them, in document order,
    // with no recursion.
    std::expected<void, Error> walk() noexcept {
        if (const std::expected<void, Error> pushed = push_frame(first_root(), no_node, no_use);
            !pushed) {
            return pushed;
        }
        while (!frames_.empty()) {
            Frame& frame = frames_[frames_.size() - 1];
            if (frame.next == no_node) {
                frames_.truncate(frames_.size() - 1);
                continue;
            }
            const NodeIndex index = frame.next;
            const NodeIndex parent = frame.parent;
            const std::uint32_t use = frame.use;
            frame.next = source_[index].next_sibling;
            if (frame.assigned && slot_name(source_[index]) != frame.slot) {
                continue;
            }
            if (const std::expected<void, Error> copied = copy(index, parent, use); !copied) {
                return copied;
            }
        }
        return {};
    }

    // Copies one node of the source. For an element, adds a frame for the
    // nodes in it.
    std::expected<void, Error> copy(NodeIndex index, NodeIndex parent, std::uint32_t use) noexcept {
        const Node& node = source_[index];
        if (is_template(node) || (use != no_use && is_link(node))) {
            return {};
        }
        if (is_slot(node)) {
            warn_slot_attributes(node);
        }
        if (use == no_use && is_slot(node)) {
            diagnostics_.report(Severity::warning, node.position,
                                "a slot is used only in a template: its content shows in its "
                                "place");
            return push_frame(node.first_child, parent, use);
        }
        if (is_slot(node)) {
            // The slot itself is not in the tree, as in a browser, which draws
            // it as display: contents.
            Use& owner = uses_[use];
            const Attribute* name = find_attribute(node, "name");
            const std::string_view slot = name != nullptr ? name->value : std::string_view();
            if (is_filled(owner, slot) || !has_content(owner.host, slot, owner.outer)) {
                return push_frame(node.first_child, parent, use);
            }
            if (const std::expected<void, Error> added =
                    filled_.push_back(FilledSlot{.name = slot, .next = owner.first_filled});
                !added) {
                return added;
            }
            owner.first_filled = static_cast<std::uint32_t>(filled_.size() - 1);
            return frames_.push_back(Frame{
                .next = source_[owner.host].first_child,
                .parent = parent,
                .use = owner.outer,
                .assigned = true,
                .slot = slot,
            });
        }
        if (nodes_.size() == source_.size() + max_added_nodes) {
            MessageBuilder message;
            message.append("the templates add more than ");
            write_decimal(message, max_added_nodes, 0, 0);
            message.append(" nodes: the rest do not show");
            diagnostics_.report(Severity::warning, node.position, message.view());
            frames_.clear();
            return {};
        }
        const std::expected<NodeIndex, Error> added = add_node(node, parent);
        if (!added) {
            return std::unexpected(added.error());
        }
        if (node.kind != NodeKind::element) {
            return {};
        }
        const TemplateDefinition* definition = find_definition(node.name_or_text);
        if (definition != nullptr && is_active(definition->node, use)) {
            diagnostics_.report(Severity::warning, node.position,
                                MessageBuilder()
                                    .append("the template '")
                                    .append(node.name_or_text)
                                    .append("' uses itself, so this use shows as a plain element")
                                    .view());
            return push_frame(node.first_child, *added, use);
        }
        if (definition != nullptr && nesting(use) >= max_nesting) {
            MessageBuilder message;
            message.append("templates nest more than ");
            write_decimal(message, max_nesting, 0, 0);
            message.append(" levels deep, so this use shows as a plain element");
            diagnostics_.report(Severity::warning, node.position, message.view());
            return push_frame(node.first_child, *added, use);
        }
        if (definition != nullptr) {
            const auto inner = static_cast<std::uint32_t>(uses_.size());
            if (const std::expected<void, Error> pushed = uses_.push_back(Use{
                    .host = index,
                    .definition = definition->node,
                    .outer = use,
                    .depth = nesting(use) + 1,
                    .first_filled = no_slot,
                });
                !pushed) {
                return pushed;
            }
            return push_frame(source_[definition->node].first_child, *added, inner);
        }
        if (is_custom_element_name(node.name_or_text)) {
            diagnostics_.report(Severity::warning, node.position,
                                MessageBuilder()
                                    .append("no template has the id '")
                                    .append(node.name_or_text)
                                    .append("', so the custom tag shows as a plain element")
                                    .view());
        }
        return push_frame(node.first_child, *added, use);
    }

    std::expected<void, Error> push_frame(NodeIndex first, NodeIndex parent,
                                          std::uint32_t use) noexcept {
        if (first == no_node) {
            return {};
        }
        return frames_.push_back(
            Frame{.next = first, .parent = parent, .use = use, .assigned = false, .slot = {}});
    }

    std::expected<NodeIndex, Error> add_node(const Node& node, NodeIndex parent) noexcept {
        const auto index = static_cast<NodeIndex>(nodes_.size());
        const auto first_attribute = static_cast<std::uint32_t>(attributes_.size());
        if (const std::expected<void, Error> copied = attributes_.append(
                source_attributes_.subspan(node.first_attribute, node.attribute_count));
            !copied) {
            return std::unexpected(copied.error());
        }
        if (const std::expected<void, Error> added = nodes_.push_back(Node{
                .kind = node.kind,
                .name_or_text = node.name_or_text,
                .parent = parent,
                .first_child = no_node,
                .next_sibling = no_node,
                .first_attribute = first_attribute,
                .attribute_count = node.attribute_count,
                .position = node.position,
            });
            !added) {
            return std::unexpected(added.error());
        }
        if (const std::expected<void, Error> tracked = last_children_.push_back(no_node);
            !tracked) {
            return std::unexpected(tracked.error());
        }
        NodeIndex& last = parent == no_node ? last_root_ : last_children_[parent];
        if (last != no_node) {
            nodes_[last].next_sibling = index;
        } else if (parent != no_node) {
            nodes_[parent].first_child = index;
        }
        last = index;
        return index;
    }

    // Warns for each attribute of a slot but its name: the slot is not in
    // the tree, so they do nothing.
    void warn_slot_attributes(const Node& slot) const noexcept {
        for (const Attribute& attribute :
             source_attributes_.subspan(slot.first_attribute, slot.attribute_count)) {
            if (attribute.name != "name") {
                diagnostics_.report(Severity::warning, slot.position,
                                    MessageBuilder()
                                        .append("the attribute '")
                                        .append(attribute.name)
                                        .append("' of a slot does nothing: the slot is not in "
                                                "the tree")
                                        .view());
            }
        }
    }

    [[nodiscard]] bool is_filled(const Use& use, std::string_view slot) const noexcept {
        for (std::uint32_t filled = use.first_filled; filled != no_slot;
             filled = filled_[filled].next) {
            if (filled_[filled].name == slot) {
                return true;
            }
        }
        return false;
    }

    // The name of the slot that a child of a use goes to: the value of its
    // slot attribute. Text and elements with no slot attribute go to the
    // slot with no name.
    [[nodiscard]] std::string_view slot_name(const Node& node) const noexcept {
        const Attribute* slot =
            node.kind == NodeKind::element ? find_attribute(node, "slot") : nullptr;
        return slot != nullptr ? slot->value : std::string_view();
    }

    // True when the use `host` has content for the slot `slot`. `use` is the
    // use whose template holds the host.
    [[nodiscard]] bool has_content(NodeIndex host, std::string_view slot,
                                   std::uint32_t use) noexcept {
        std::uint32_t budget = max_content_checks;
        return shows_content(source_[host].first_child, &slot, use, budget);
    }

    // True when the siblings from `first` show something: an element, or
    // text that is not only white space. With `slot`, only the nodes that
    // go to that slot count. White space alone does not hide the content of
    // a slot, so that a use on more lines works as one on one line. A slot
    // shows something only when its content or its own children do, so
    // that a slot that passes on an empty slot shows its own children. Each
    // such slot takes one of `budget`; after the last one, a slot counts as
    // content, so that slots that pass on many slots do not take a long
    // time. All checks of the expansion together take at most
    // max_content_steps nodes; after them, all counts as content, so that
    // many slots with many children do not take a long time.
    // NOLINTNEXTLINE(misc-no-recursion): `budget` limits the depth.
    [[nodiscard]] bool shows_content(NodeIndex first, const std::string_view* slot,
                                     std::uint32_t use, std::uint32_t& budget) noexcept {
        for (NodeIndex child = first; child != no_node; child = source_[child].next_sibling) {
            const Node& node = source_[child];
            if (steps_left_ == 0) {
                if (!reported_steps_) {
                    reported_steps_ = true;
                    diagnostics_.report(Severity::warning, node.position,
                                        "the slots of the templates need too many steps to "
                                        "check for content: the rest count as content");
                }
                return true;
            }
            --steps_left_;
            if (slot != nullptr && slot_name(node) != *slot) {
                continue;
            }
            if (node.kind == NodeKind::text) {
                if (node.name_or_text.find_first_not_of(" \t\n\f\r") != std::string_view::npos) {
                    return true;
                }
                continue;
            }
            if (!is_slot(node) || use == no_use || budget == 0) {
                return true;
            }
            --budget;
            const Use& owner = uses_[use];
            const Attribute* name = find_attribute(node, "name");
            const std::string_view inner = name != nullptr ? name->value : std::string_view();
            // A slot that an earlier slot of its use took the content from
            // shows only its own children.
            if ((!is_filled(owner, inner) &&
                 shows_content(source_[owner.host].first_child, &inner, owner.outer, budget)) ||
                shows_content(node.first_child, nullptr, use, budget)) {
                return true;
            }
        }
        return false;
    }

    // The number of uses that hold the nodes of `use`, `use` included.
    [[nodiscard]] std::uint32_t nesting(std::uint32_t use) const noexcept {
        return use == no_use ? 0 : uses_[use].depth;
    }

    // True when the template `definition` makes `use` or a use around it.
    [[nodiscard]] bool is_active(NodeIndex definition, std::uint32_t use) const noexcept {
        for (std::uint32_t outer = use; outer != no_use; outer = uses_[outer].outer) {
            if (uses_[outer].definition == definition) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool is_in_template(NodeIndex index) const noexcept {
        for (NodeIndex parent = source_[index].parent; parent != no_node;
             parent = source_[parent].parent) {
            if (is_template(source_[parent])) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] NodeIndex first_root() const noexcept { return source_.empty() ? no_node : 0; }

    [[nodiscard]] const Attribute* find_attribute(const Node& node,
                                                  std::string_view name) const noexcept {
        for (const Attribute& attribute :
             source_attributes_.subspan(node.first_attribute, node.attribute_count)) {
            if (attribute.name == name) {
                return &attribute;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const TemplateDefinition* find_definition(std::string_view name) const noexcept {
        const std::span<const TemplateDefinition> all = definitions_.span();
        const auto found = std::ranges::lower_bound(all, name, {}, &TemplateDefinition::name);
        return found != all.end() && found->name == name ? &*found : nullptr;
    }

    std::span<const Node> source_;
    std::span<const Attribute> source_attributes_;
    DiagnosticSink diagnostics_;
    Array<TemplateDefinition> definitions_;
    Array<Use> uses_;
    Array<FilledSlot> filled_;
    Array<Frame> frames_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    // The last child of each new node so far, at the index of the node.
    Array<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
    // The nodes that the checks for content of slots can still look at.
    std::uint32_t steps_left_ = max_content_steps;
    bool reported_steps_ = false;
};

} // namespace

bool is_custom_element_name(std::string_view name) noexcept {
    if (name.empty() || !is_ascii_lower(name.front()) || !name.contains('-') ||
        is_reserved_name(name)) {
        return false;
    }
    // HTML also allows code points above ASCII, but the parser reads no
    // such tag name, so no tag could use the template.
    return std::ranges::all_of(name, [](char character) noexcept {
        return is_ascii_lower(character) || is_ascii_digit(character) || character == '-' ||
               character == '.' || character == '_';
    });
}

bool needs_template_expansion(std::span<const Node> nodes) noexcept {
    return std::ranges::any_of(nodes, [](const Node& node) noexcept {
        return node.kind == NodeKind::element &&
               (node.name_or_text == "template" || node.name_or_text == "slot" ||
                node.name_or_text.contains('-'));
    });
}

std::expected<Dom, Error> expand_templates(std::span<const Node> nodes,
                                           std::span<const Attribute> attributes, Array<char> text,
                                           const HostAllocator& allocator,
                                           const DiagnosticSink& diagnostics) noexcept {
    // The copies of a template have its places, so a warning in a template
    // would come once for each use.
    RepeatFilter filter(diagnostics, allocator);
    Expander expander(nodes, attributes, allocator, filter.sink());
    return expander.run(std::move(text));
}

} // namespace rakit::ui
