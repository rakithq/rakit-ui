#include "core/templates.hpp"

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <utility>

namespace rakit::ui {
namespace {

constexpr std::uint32_t no_use = 0xFFFFFFFFU;

bool is_template(const Node& node) noexcept {
    return node.kind == NodeKind::element && node.name_or_text == "template";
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
};

// A list of sibling nodes of the source that the expansion copies.
struct Frame {
    // The next node of the list to copy, or no_node.
    NodeIndex next;
    // The parent of the copies in the new tree, or no_node.
    NodeIndex parent;
    // The use whose template holds the nodes, or no_use.
    std::uint32_t use;
};

class Expander {
  public:
    Expander(std::span<const Node> nodes, std::span<const Attribute> attributes,
             const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept
        : source_(nodes), source_attributes_(attributes), diagnostics_(diagnostics),
          definitions_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          uses_(allocator, RKUI_MEMORY_TAG_DOCUMENT), frames_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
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
            if (!is_template(node)) {
                continue;
            }
            const Attribute* id = find_attribute(node, "id");
            if (id == nullptr) {
                continue;
            }
            if (const std::expected<void, Error> added =
                    definitions_.push_back(TemplateDefinition{.name = id->value, .node = index});
                !added) {
                return added;
            }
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
        if (is_template(node)) {
            return {};
        }
        const std::expected<NodeIndex, Error> added = add_node(node, parent);
        if (!added) {
            return std::unexpected(added.error());
        }
        if (node.kind != NodeKind::element) {
            return {};
        }
        if (const TemplateDefinition* definition = find_definition(node.name_or_text);
            definition != nullptr) {
            const auto inner = static_cast<std::uint32_t>(uses_.size());
            if (const std::expected<void, Error> pushed = uses_.push_back(
                    Use{.host = index, .definition = definition->node, .outer = use});
                !pushed) {
                return pushed;
            }
            return push_frame(source_[definition->node].first_child, *added, inner);
        }
        return push_frame(node.first_child, *added, use);
    }

    std::expected<void, Error> push_frame(NodeIndex first, NodeIndex parent,
                                          std::uint32_t use) noexcept {
        if (first == no_node) {
            return {};
        }
        return frames_.push_back(Frame{.next = first, .parent = parent, .use = use});
    }

    std::expected<NodeIndex, Error> add_node(const Node& node, NodeIndex parent) noexcept {
        const auto index = static_cast<NodeIndex>(nodes_.size());
        const auto first_attribute = static_cast<std::uint32_t>(attributes_.size());
        if (const std::expected<void, Error> copied =
                attributes_.append(source_attributes_.subspan(node.first_attribute,
                                                              node.attribute_count));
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
        for (const TemplateDefinition& definition : definitions_.span()) {
            if (definition.name == name) {
                return &definition;
            }
        }
        return nullptr;
    }

    std::span<const Node> source_;
    std::span<const Attribute> source_attributes_;
    DiagnosticSink diagnostics_;
    Array<TemplateDefinition> definitions_;
    Array<Use> uses_;
    Array<Frame> frames_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    // The last child of each new node so far, at the index of the node.
    Array<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
};

} // namespace

bool is_custom_element_name(std::string_view name) noexcept {
    return !name.empty() && name.front() >= 'a' && name.front() <= 'z' && name.contains('-');
}

bool needs_template_expansion(std::span<const Node> nodes) noexcept {
    for (const Node& node : nodes) {
        if (node.kind == NodeKind::element &&
            (node.name_or_text == "template" || node.name_or_text == "slot" ||
             node.name_or_text.contains('-'))) {
            return true;
        }
    }
    return false;
}

std::expected<Dom, Error> expand_templates(std::span<const Node> nodes,
                                           std::span<const Attribute> attributes, Array<char> text,
                                           const HostAllocator& allocator,
                                           const DiagnosticSink& diagnostics) noexcept {
    Expander expander(nodes, attributes, allocator, diagnostics);
    return expander.run(std::move(text));
}

} // namespace rakit::ui
