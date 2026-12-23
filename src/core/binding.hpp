#pragma once

#include "core/array.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/dom_edits.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {

class ModelStore;

// The event of a handler attribute.
enum class HandlerEvent : std::uint8_t {
    // data-on-click: a click with the pointer or the accept key.
    click,
    // data-on-back: the back key.
    back,
    // data-on-input: a change of the value of a form control.
    input,
    // data-on-change: the end of a change of the value of a form control.
    change,
    // data-on-animationend: the end of a CSS animation.
    animation_end,
    // data-on-press: a press of the pointer or the accept key.
    press,
    // data-on-release: the end of a press.
    release,
};

// A scope of the bound tree: the model of a data-model element, or one item
// of a data-for list. The names are views of the source DOM.
struct BindingScope {
    enum class Kind : std::uint8_t {
        // Outside all data-model elements.
        root,
        model,
        item,
    };
    Kind kind;
    std::uint32_t parent;
    // For a model: its name. For an item: the name of its list.
    std::string_view name;
    // For an item: the name of the item, such as "slot" in "slot in slots".
    std::string_view item_name;
    std::uint32_t item_index;
};

// What a failed lookup found on its way, for the message of the error.
struct LookupInfo {
    // The model is missing, or the binding has no model around it. The
    // data-model element or the load reported it, so the binding reports
    // nothing.
    bool silent;
    // The name of the item when the name was a value of an item.
    std::string_view item_name;
    // The name of the nearest model.
    std::string_view model_name;
};

// The value of `name` in `scope` of a bound tree: a value of an item of a
// data-for list, or of the nearest model.
std::expected<rkui_value, NotFound> find_bound_value(const ModelStore& models,
                                                     std::span<const BindingScope> scopes,
                                                     std::uint32_t scope, std::string_view name,
                                                     LookupInfo& info) noexcept;

// Where a form control writes the value `name` of its data-value.
struct WriteTarget {
    // The name of the model, or an empty view when no model is around.
    std::string_view model;
    // True when `name` is a value of a data-for item, which the library
    // cannot write.
    bool item;
};
WriteTarget find_write_target(std::span<const BindingScope> scopes, std::uint32_t scope,
                              std::string_view name) noexcept;

// The message of an error of an expression of a binding.
void write_evaluation_error(MessageBuilder& message, const EvaluationError& error,
                            const LookupInfo& info) noexcept;

// What the bindings of a document need from the context.
struct BindingHost {
    using CallFunction = std::expected<rkui_value, NotFound> (*)(
        void* user_data, std::string_view name, std::span<const rkui_value> arguments,
        NodeIndex element) noexcept;

    const ModelStore* models;
    void* user_data;
    // Calls a host function for an expression of `element` (a node of the
    // source tree, or no_node in a data-for copy, which has no handle yet).
    // A text result must stay valid until the next call of end_values().
    CallFunction call;
    // Ends the values of one binding: the texts of call results can go.
    void (*end_values)(void* user_data) noexcept;

    // The text of a data-l10n key. The text stays valid until the next call
    // of end_values().
    struct LocalizedText {
        std::string_view text;
        // The host text was not valid UTF-8: each bad byte shows as U+FFFD.
        bool bad_utf8;
    };
    using Localize = std::expected<LocalizedText, NotFound> (*)(void* user_data,
                                                                std::string_view key) noexcept;
    // Gives the text of a key, or NotFound::not_found when the host has no
    // text for it. Null when the host has no lookup function: each element
    // shows its key.
    Localize localize;
};

// The tree of a document after its bindings: the elements of data-if and
// data-for, and the text of {{ }}. Each node knows its node in the source
// tree and its scope.
struct BoundTree {
    Dom dom;
    // For each node: its node in the source tree.
    Array<NodeIndex> source;
    // For each node: its scope.
    Array<std::uint32_t> scope;
    // For each node: 1 when data-for made it or a parent of it, 2 for the
    // text of a text edit of native code or of data-l10n that is a new node
    // (its source node is the element), else 0.
    Array<std::uint8_t> copy;
    Array<BindingScope> scopes;
};

// True for an attribute that a binding plan reads at the load (data-model,
// data-if, data-for, data-value, data-class-NAME and data-on-EVENT), so that a change of
// it from code would not work. `name` can have ASCII capitals.
bool is_binding_attribute(std::string_view name) noexcept;

// The bindings of a source tree, read at the load: the {{ }} parts of text
// and attributes, data-model, data-if, data-for, data-class-NAME and
// data-on-EVENT.
class BindingPlan {
  public:
    // Reads the bindings of `source`, which must live as long as the plan.
    // Reports a warning for each binding that is not valid; such a binding
    // does nothing. Gives Error::out_of_memory when the host has no memory.
    static std::expected<BindingPlan, Error> create(const Dom& source,
                                                    const HostAllocator& allocator,
                                                    const DiagnosticSink& diagnostics) noexcept;

    // True when an expression calls a host function: then the bindings run
    // again at each update.
    [[nodiscard]] bool has_calls() const noexcept { return has_calls_; }
    // True when the tree has bindings other than data-on-EVENT.
    [[nodiscard]] bool has_bindings() const noexcept { return has_bindings_; }

    // Makes the bound tree of `source` with the values of `host` and the
    // changes of native code in `edits` (null: none). A change of native
    // code wins over the binding of the same attribute. With `diagnostics`,
    // reports each binding that cannot find a name, once until it finds the
    // name again (see rkui_model_create). Gives Error::out_of_memory when
    // the host has no memory.
    std::expected<BoundTree, Error> expand(const Dom& source, const BindingHost& host,
                                           const DiagnosticSink* diagnostics,
                                           const DomEdits* edits = nullptr) noexcept;

    // The call of a handler attribute of a source element.
    struct HandlerCall {
        NodeIndex node;
        HandlerEvent event;
        ExpressionIndex call;
        std::string_view name;
        SourcePosition position;
    };
    // The call of a source element for `event`, or null.
    [[nodiscard]] const HandlerCall* find_call(NodeIndex source_node,
                                               HandlerEvent event) const noexcept;
    // True when an element has a call for `event`.
    [[nodiscard]] bool has_call(HandlerEvent event) const noexcept {
        return std::ranges::contains(handlers_.span(), event, &HandlerCall::event);
    }
    [[nodiscard]] const Expressions& expressions() const noexcept { return expressions_; }
    // The place of the data-value of a source element that has one.
    [[nodiscard]] SourcePosition control_value_position(NodeIndex source_node) const noexcept {
        return sites_[nodes_[source_node].control_value_site].position;
    }
    // The name in the data-value of a source element, or an empty view.
    [[nodiscard]] std::string_view control_value_name(NodeIndex source_node) const noexcept {
        const NodePlan& plan = nodes_[source_node];
        return plan.has_control_value ? expressions_.value_name(plan.control_value)
                                      : std::string_view();
    }

    BindingPlan(Expressions expressions, const HostAllocator& allocator) noexcept;

  private:
    friend class PlanReader;
    friend class Expander;

    // A part of a text with {{ }}: literal text, or an expression.
    struct Part {
        std::string_view literal;
        ExpressionIndex expression;
        // For an expression: its binding, at the place of its "{{".
        std::uint32_t site;
        bool is_expression;
    };

    // An attribute value with {{ }}.
    struct AttributeBinding {
        // The index of the attribute in its element.
        std::uint32_t attribute;
        std::uint32_t first_part;
        std::uint32_t part_count;
        // For disabled="{{expression}}": the one part is the expression, and
        // the element has the attribute only when it is true.
        bool is_condition;
    };

    struct ClassToggle {
        // The class name, from the attribute name after "data-class-".
        std::string_view name;
        ExpressionIndex expression;
        std::uint32_t site;
    };

    static constexpr std::uint32_t no_site = 0xFFFFFFFFU;

    // The bindings of one source node.
    struct NodePlan {
        // For text: the parts of the text, when it has {{ }}.
        std::uint32_t first_part;
        std::uint32_t part_count;
        std::uint32_t first_attribute;
        std::uint32_t attribute_count;
        std::uint32_t first_class;
        std::uint32_t class_count;
        // data-model="name".
        std::string_view model;
        std::uint32_t model_site;
        // data-if.
        ExpressionIndex condition;
        std::uint32_t condition_site;
        // data-for="item in list".
        std::string_view item_name;
        std::string_view list_name;
        std::uint32_t list_site;
        SourcePosition list_position;
        // data-value="name" of a form control.
        ExpressionIndex control_value;
        std::uint32_t control_value_site;
        // data-l10n="key": the binding for the warnings of its key.
        std::uint32_t localization_site;
        bool has_model;
        bool has_condition;
        bool has_list;
        bool has_control_value;
        bool has_localization;
    };

    // The state of a binding for its errors.
    struct Site {
        SourcePosition position;
        // An error of this binding went to the host, and it did not find its
        // names after that.
        bool reported;
        // The last expansion read this binding: with and without an error.
        bool failed;
        bool read;
        // A data-for list had more items than the limit, and a warning told
        // the host.
        bool reported_limit;
    };

    HostAllocator allocator_;
    Expressions expressions_;
    Array<NodePlan> nodes_;
    Array<Part> parts_;
    Array<AttributeBinding> attributes_;
    Array<ClassToggle> classes_;
    Array<Site> sites_;
    Array<HandlerCall> handlers_;
    bool has_calls_ = false;
    bool has_bindings_ = false;
    // The bound tree reached its node limit, and a warning told the host. It
    // comes again only after a tree under the limit.
    bool reported_node_limit_ = false;
};

} // namespace rakit::ui
