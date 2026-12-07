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

// The most slots and children that all checks for content of slots look at,
// so that the checks take a short time also in a file with many slots that
// templates pass on.
constexpr std::uint32_t max_content_steps = std::uint32_t{1} << 22U;

// The most slots that the check for content of one slot looks into.
constexpr std::uint32_t max_content_checks = 256;

// The most bytes that the copies of the expansion take more than the nodes of
// the file (see copy_size()). Each level of templates can double the nodes,
// so a few levels could make more nodes, attributes and text than the memory
// holds, and later steps (such as the bindings and the layout of text) take
// long for many of them.
constexpr std::size_t max_added_copy_size = std::size_t{1} << 18U;

// The size that each node and attribute counts in copy_size(), in addition
// to its text.
constexpr std::size_t node_copy_size = 16;
constexpr std::size_t attribute_copy_size = 8;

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
};

constexpr std::uint32_t no_group = 0xFFFFFFFFU;

// The children of a custom tag that go to the slot with one name.
struct SlotGroup {
    std::string_view name;
    // The children, in their order, at Expander::entries_[first_entry...].
    std::uint32_t first_entry;
    std::uint32_t entry_count;
    // The children that are slots, which a template passes on, at
    // Expander::slot_entries_[first_slot...].
    std::uint32_t first_slot;
    std::uint32_t slot_count;
    // A child is an element that is not a slot, or text that is not only
    // white space.
    bool has_plain_content;
};

// The slot groups of one custom tag of the source, in the order of their
// names. All uses of the tag share them.
struct HostGroups {
    std::uint32_t first_group;
    std::uint32_t group_count;
};

// A list of nodes of the source that the expansion copies.
struct Frame {
    // The next node of the list to copy, or no_node. For the children of a
    // use in a slot: the index of the next entry of their group.
    std::uint32_t next;
    // The parent of the copies in the new tree, or no_node.
    NodeIndex parent;
    // The use whose template holds the nodes, or no_use.
    std::uint32_t use;
    // True for the children of a use in a slot. The frame then copies the
    // entries up to `end`.
    bool assigned;
    std::uint32_t end;
};

class Expander {
  public:
    Expander(std::span<const Node> nodes, std::span<const Attribute> attributes,
             const HostAllocator& allocator, const DiagnosticSink& diagnostics) noexcept
        : source_(nodes), source_attributes_(attributes), diagnostics_(diagnostics),
          definitions_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          uses_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          host_groups_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          hosts_(allocator, RKUI_MEMORY_TAG_DOCUMENT), groups_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          entries_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          slot_entries_(allocator, RKUI_MEMORY_TAG_DOCUMENT), filled_(allocator),
          frames_(allocator, RKUI_MEMORY_TAG_DOCUMENT), nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          attributes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          last_children_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          in_template_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<Dom, Error> run(Array<char> text) noexcept {
        if (const std::expected<void, Error> found = find_definitions(); !found) {
            return std::unexpected(found.error());
        }
        if (!definitions_.empty()) {
            if (const std::expected<void, Error> reserved = host_groups_.reserve(source_.size());
                !reserved) {
                return std::unexpected(reserved.error());
            }
            for (std::size_t index = 0; index < source_.size(); ++index) {
                host_groups_.push_back_within_capacity(no_group);
            }
        }
        if (const std::expected<void, Error> walked = walk(); !walked) {
            return std::unexpected(walked.error());
        }
        return Dom(std::move(nodes_), std::move(attributes_), std::move(text));
    }

  private:
    std::expected<void, Error> find_definitions() noexcept {
        // Parents come before their children, so one pass finds the nodes in
        // templates.
        if (const std::expected<void, Error> reserved = in_template_.reserve(source_.size());
            !reserved) {
            return reserved;
        }
        for (const Node& node : source_) {
            const NodeIndex parent = node.parent;
            in_template_.push_back_within_capacity(
                parent != no_node && (is_template(source_[parent]) || in_template_[parent] != 0)
                    ? 1
                    : 0);
            max_copy_size_ += copy_size(node);
        }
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
            // All iterators come from `all`: MSVC checks that they belong to
            // one span.
            const auto place = std::ranges::lower_bound(
                all.begin(), all.end() - 1, template_id->value, {}, &TemplateDefinition::name);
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
            if (frame.next == (frame.assigned ? frame.end : no_node)) {
                frames_.truncate(frames_.size() - 1);
                continue;
            }
            const NodeIndex index = frame.assigned ? entries_[frame.next] : frame.next;
            const NodeIndex parent = frame.parent;
            const std::uint32_t use = frame.use;
            frame.next = frame.assigned ? frame.next + 1 : source_[index].next_sibling;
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
        // A slot adds no node, but it can copy many children that add none
        // either, so it counts in the limit too.
        const std::size_t size = copy_size(node);
        if (copied_ + size > max_copy_size_) {
            MessageBuilder message;
            message.append("the copies of the templates take more than ");
            write_decimal(message, max_added_copy_size, 0, 0);
            message.append(" bytes: the rest do not show");
            diagnostics_.report(Severity::warning, node.position, message.view());
            frames_.clear();
            return {};
        }
        copied_ += size;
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
            const Use& owner = uses_[use];
            const std::uint32_t group = find_group(owner.host, slot_own_name(node));
            if (group == no_group || is_filled(use, group) || !has_content(group, owner.outer)) {
                return push_frame(node.first_child, parent, use);
            }
            // As in a browser, only the first slot with a name gets the
            // children.
            if (const std::expected<bool, Error> added = filled_.insert(filled_key(use, group));
                !added) {
                return std::unexpected(added.error());
            }
            const SlotGroup& found = groups_[group];
            return frames_.push_back(Frame{
                .next = found.first_entry,
                .parent = parent,
                .use = owner.outer,
                .assigned = true,
                .end = found.first_entry + found.entry_count,
            });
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
                });
                !pushed) {
                return pushed;
            }
            if (const std::expected<void, Error> grouped = group_children(index); !grouped) {
                return grouped;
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
            Frame{.next = first, .parent = parent, .use = use, .assigned = false, .end = 0});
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

    // Warns for each attribute of a slot but its name and its slot (which
    // passes it on to a slot of another template): the slot is not in the
    // tree, so they do nothing.
    void warn_slot_attributes(const Node& slot) const noexcept {
        for (const Attribute& attribute :
             source_attributes_.subspan(slot.first_attribute, slot.attribute_count)) {
            if (attribute.name != "name" && attribute.name != "slot") {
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

    // Sorts the children of the custom tag `host` into groups by the slot
    // that they go to, once for each tag of the source.
    std::expected<void, Error> group_children(NodeIndex host) noexcept {
        if (host_groups_[host] != no_group) {
            return {};
        }
        const auto first_entry = static_cast<std::uint32_t>(entries_.size());
        for (NodeIndex child = source_[host].first_child; child != no_node;
             child = source_[child].next_sibling) {
            if (const std::expected<void, Error> added = entries_.push_back(child); !added) {
                return added;
            }
        }
        // Node indices are in document order, so each group keeps the order
        // of its children.
        const std::span<NodeIndex> entries = entries_.span().subspan(first_entry);
        std::ranges::sort(entries, [this](NodeIndex left, NodeIndex right) noexcept {
            const std::string_view left_name = slot_name(source_[left]);
            const std::string_view right_name = slot_name(source_[right]);
            return left_name != right_name ? left_name < right_name : left < right;
        });
        const auto first_group = static_cast<std::uint32_t>(groups_.size());
        for (std::uint32_t entry = first_entry; entry < entries_.size(); ++entry) {
            const Node& child = source_[entries_[entry]];
            const std::string_view name = slot_name(child);
            if (groups_.size() == first_group || groups_[groups_.size() - 1].name != name) {
                if (const std::expected<void, Error> added = groups_.push_back(SlotGroup{
                        .name = name,
                        .first_entry = entry,
                        .entry_count = 0,
                        .first_slot = 0,
                        .slot_count = 0,
                        .has_plain_content = false,
                    });
                    !added) {
                    return added;
                }
            }
            SlotGroup& group = groups_[groups_.size() - 1];
            ++group.entry_count;
            if (!is_slot(child) &&
                (child.kind == NodeKind::element || !is_white_space_only(child))) {
                group.has_plain_content = true;
            }
        }
        if (const std::expected<void, Error> listed = list_slots(first_group); !listed) {
            return listed;
        }
        if (const std::expected<void, Error> added = hosts_.push_back(HostGroups{
                .first_group = first_group,
                .group_count = static_cast<std::uint32_t>(groups_.size()) - first_group,
            });
            !added) {
            return added;
        }
        host_groups_[host] = static_cast<std::uint32_t>(hosts_.size() - 1);
        return {};
    }

    // The size of a copy of `node`, for the limit of the copies: a fixed
    // part, its name or text, and its attributes.
    [[nodiscard]] std::size_t copy_size(const Node& node) const noexcept {
        std::size_t size = node_copy_size + node.name_or_text.size();
        for (const Attribute& attribute :
             source_attributes_.subspan(node.first_attribute, node.attribute_count)) {
            size += attribute_copy_size + attribute.name.size() + attribute.value.size();
        }
        return size;
    }

    // Lists the children that are slots of each group from `first_group`.
    // The checks for content look only at them, so that many other children
    // do not make each check long.
    std::expected<void, Error> list_slots(std::uint32_t first_group) noexcept {
        for (std::uint32_t group = first_group; group < groups_.size(); ++group) {
            groups_[group].first_slot = static_cast<std::uint32_t>(slot_entries_.size());
            for (std::uint32_t entry = groups_[group].first_entry;
                 entry < groups_[group].first_entry + groups_[group].entry_count; ++entry) {
                if (!is_slot(source_[entries_[entry]])) {
                    continue;
                }
                if (const std::expected<void, Error> added =
                        slot_entries_.push_back(entries_[entry]);
                    !added) {
                    return added;
                }
                ++groups_[group].slot_count;
            }
        }
        return {};
    }

    // The group of the children of the custom tag `host` that go to the
    // slot `slot`, or no_group.
    [[nodiscard]] std::uint32_t find_group(NodeIndex host, std::string_view slot) const noexcept {
        const HostGroups& tag = hosts_[host_groups_[host]];
        const std::span<const SlotGroup> all =
            groups_.span().subspan(tag.first_group, tag.group_count);
        const auto found = std::ranges::lower_bound(all, slot, {}, &SlotGroup::name);
        return found != all.end() && found->name == slot
                   ? tag.first_group + static_cast<std::uint32_t>(found - all.begin())
                   : no_group;
    }

    // The key in filled_ of the group `group` of the use `use`, never 0.
    [[nodiscard]] static std::uint64_t filled_key(std::uint32_t use, std::uint32_t group) noexcept {
        constexpr unsigned group_bits = 32;
        return ((std::uint64_t{use} << group_bits) | group) + 1;
    }

    // True when a slot of `use` took the children of the group `group`.
    [[nodiscard]] bool is_filled(std::uint32_t use, std::uint32_t group) const noexcept {
        return filled_.contains(filled_key(use, group));
    }

    [[nodiscard]] std::string_view slot_own_name(const Node& slot) const noexcept {
        const Attribute* name = find_attribute(slot, "name");
        return name != nullptr ? name->value : std::string_view();
    }

    // The name of the slot that a child of a use goes to: the value of its
    // slot attribute. Text and elements with no slot attribute go to the
    // slot with no name.
    [[nodiscard]] std::string_view slot_name(const Node& node) const noexcept {
        const Attribute* slot =
            node.kind == NodeKind::element ? find_attribute(node, "slot") : nullptr;
        return slot != nullptr ? slot->value : std::string_view();
    }

    [[nodiscard]] static bool is_white_space_only(const Node& text) noexcept {
        return text.name_or_text.find_first_not_of(" \t\n\f\r") == std::string_view::npos;
    }

    // True when the children of the group `group` show something: an
    // element, or text that is not only white space. White space alone does
    // not hide the content of a slot, so that a use on more lines works as
    // one on one line. `use` is the use whose template holds the children.
    [[nodiscard]] bool has_content(std::uint32_t group, std::uint32_t use) noexcept {
        std::uint32_t budget = max_content_checks;
        return group_shows(group, use, budget);
    }

    // A slot that a template passes on shows something only when its
    // content or its own children do, so that a slot that passes on an empty
    // slot shows its own children. Each such slot takes one of `budget`;
    // after the last one, a slot counts as content, so that slots that pass
    // on many slots do not take a long time. All checks of the expansion
    // together look at most at max_content_steps slots and children; after
    // them, all counts as content.
    // NOLINTNEXTLINE(misc-no-recursion): `budget` limits the depth.
    [[nodiscard]] bool group_shows(std::uint32_t group, std::uint32_t use,
                                   std::uint32_t& budget) noexcept {
        const SlotGroup& children = groups_[group];
        if (children.has_plain_content) {
            return true;
        }
        for (std::uint32_t entry = children.first_slot;
             entry < children.first_slot + children.slot_count; ++entry) {
            if (slot_shows(source_[slot_entries_[entry]], use, budget)) {
                return true;
            }
        }
        return false;
    }

    // True when the slot `slot` in the template of `use` shows something.
    // NOLINTNEXTLINE(misc-no-recursion): `budget` limits the depth.
    [[nodiscard]] bool slot_shows(const Node& slot, std::uint32_t use,
                                  std::uint32_t& budget) noexcept {
        if (!take_step(slot)) {
            return true;
        }
        // A slot outside a template shows its children, which count as
        // content.
        if (use == no_use || budget == 0) {
            return true;
        }
        --budget;
        const Use& owner = uses_[use];
        const std::uint32_t group = find_group(owner.host, slot_own_name(slot));
        // A slot that an earlier slot of its use took the content from
        // shows only its own children.
        if (group != no_group && !is_filled(use, group) &&
            group_shows(group, owner.outer, budget)) {
            return true;
        }
        for (NodeIndex child = slot.first_child; child != no_node;
             child = source_[child].next_sibling) {
            const Node& node = source_[child];
            if (!take_step(node)) {
                return true;
            }
            if (is_slot(node) ? slot_shows(node, use, budget)
                              : node.kind == NodeKind::element || !is_white_space_only(node)) {
                return true;
            }
        }
        return false;
    }

    // Takes one of the steps of the checks for content. Gives false, with
    // one warning, when none are left.
    bool take_step(const Node& node) noexcept {
        if (steps_left_ == 0) {
            if (!reported_steps_) {
                reported_steps_ = true;
                diagnostics_.report(Severity::warning, node.position,
                                    "the slots of the templates need too many steps to check "
                                    "for content: the rest count as content");
            }
            return false;
        }
        --steps_left_;
        return true;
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
        return in_template_[index] != 0;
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
    // For each node of the source: its index in hosts_, or no_group before
    // group_children().
    Array<std::uint32_t> host_groups_;
    Array<HostGroups> hosts_;
    Array<SlotGroup> groups_;
    // The children of the custom tags, in groups.
    Array<NodeIndex> entries_;
    // The children of each group that are slots.
    Array<NodeIndex> slot_entries_;
    // The groups of each use that a slot took.
    KeySet filled_;
    Array<Frame> frames_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    // The last child of each new node so far, at the index of the node.
    Array<NodeIndex> last_children_;
    NodeIndex last_root_ = no_node;
    // The copy size of the nodes and slots that the expansion copied, and
    // its limit.
    std::size_t copied_ = 0;
    std::size_t max_copy_size_ = max_added_copy_size;
    // For each node of the source: 1 when it is in a template.
    Array<std::uint8_t> in_template_;
    // The slots and children that the checks for content can still look at.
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
        return is_template(node) || is_slot(node) ||
               (node.kind == NodeKind::element && node.name_or_text.contains('-'));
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
