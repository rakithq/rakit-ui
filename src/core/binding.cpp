#include "core/binding.hpp"

#include "core/array.hpp"
#include "core/decimal.hpp"
#include "core/diagnostics.hpp"
#include "core/dom.hpp"
#include "core/dom_edits.hpp"
#include "core/error.hpp"
#include "core/expression.hpp"
#include "core/form_controls.hpp"
#include "core/host_allocator.hpp"
#include "core/models.hpp"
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

constexpr std::string_view class_prefix = "data-class-";
constexpr std::string_view handler_prefix = "data-on-";
// The most nodes of a bound tree, so that lists in lists cannot take all
// memory.
constexpr std::size_t max_bound_nodes = (std::size_t{1} << 20U) - 1;

// The copy value of the text of a text edit (see BoundTree::copy).
constexpr std::uint8_t edit_text_copy = 2;

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_white_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_white_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

// The length of a name at the start of `text`: name characters, with dots
// between the parts when `dots` is true. 0 when `text` does not start with
// a name.
std::size_t name_length(std::string_view text, bool dots) noexcept {
    std::size_t length = 0;
    while (length < text.size() && starts_expression_name(text[length])) {
        while (length < text.size() && continues_expression_name(text[length])) {
            ++length;
        }
        if (!dots || length + 1 >= text.size() || text[length] != '.' ||
            !starts_expression_name(text[length + 1])) {
            break;
        }
        ++length;
    }
    return length;
}

// The nearest model scope of a scope.
std::uint32_t model_scope_of(std::span<const BindingScope> scopes, std::uint32_t scope) noexcept {
    while (scopes[scope].kind == BindingScope::Kind::item) {
        scope = scopes[scope].parent;
    }
    return scope;
}

// The place of the character at `offset` of a text that starts at `start`.
SourcePosition position_at(std::string_view text, SourcePosition start, std::size_t offset,
                           bool exact) noexcept {
    if (!exact) {
        return start;
    }
    SourceCursor cursor(text, start);
    cursor.advance(offset);
    return cursor.position();
}

// The offset of the "}}" that ends a binding which starts at `from`: the
// first one outside quotes. npos when there is none.
std::size_t find_close(std::string_view text, std::size_t from) noexcept {
    char quote = '\0';
    for (std::size_t index = from; index < text.size(); ++index) {
        const char character = text[index];
        if (quote != '\0') {
            if (character == quote) {
                quote = '\0';
            }
        } else if (character == '\'' || character == '"') {
            quote = character;
        } else if (character == '}' && index + 1 < text.size() && text[index + 1] == '}') {
            return index;
        }
    }
    return std::string_view::npos;
}

} // namespace

BindingPlan::BindingPlan(Expressions expressions, const HostAllocator& allocator) noexcept
    : allocator_(allocator), expressions_(std::move(expressions)),
      nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT), parts_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
      attributes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
      classes_(allocator, RKUI_MEMORY_TAG_DOCUMENT), sites_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
      handlers_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

// Reads the bindings of a source tree into a plan.
class PlanReader {
  public:
    PlanReader(BindingPlan& plan, const Dom& source, const DiagnosticSink& diagnostics,
               const HostAllocator& allocator) noexcept
        : plan_(&plan), source_(&source), diagnostics_(&diagnostics),
          in_model_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<void, Error> read() noexcept {
        const std::span<const Node> nodes = source_->nodes();
        if (!plan_->nodes_.reserve(nodes.size()) || !in_model_.reserve(nodes.size())) {
            return std::unexpected(Error::out_of_memory);
        }
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            const Node& node = nodes[index];
            const bool parent_in_model = node.parent != no_node && in_model_[node.parent] != 0;
            const bool own_model = node.kind == NodeKind::element &&
                                   source_->find_attribute(node, "data-model") != nullptr;
            in_model_.push_back_within_capacity(parent_in_model || own_model ? 1 : 0);
            BindingPlan::NodePlan plan{};
            plan.model_site = BindingPlan::no_site;
            plan.condition_site = BindingPlan::no_site;
            plan.list_site = BindingPlan::no_site;
            plan.localization_site = BindingPlan::no_site;
            in_model_now_ = parent_in_model || own_model;
            parent_in_model_ = parent_in_model;
            const std::expected<void, Error> done = node.kind == NodeKind::element
                                                        ? read_element(index, node, plan)
                                                        : read_text(node, plan);
            if (!done) {
                return done;
            }
            plan_->nodes_.push_back_within_capacity(plan);
        }
        return {};
    }

  private:
    void warn(SourcePosition position, std::string_view message) const noexcept {
        diagnostics_->report(Severity::warning, position, message);
    }

    // Warns when a binding has no data-model around it.
    void check_model(SourcePosition position) const noexcept {
        if (!in_model_now_) {
            warn(position, "a binding needs an element with data-model around it: it shows no "
                           "value");
        }
    }

    std::expected<std::uint32_t, Error> add_site(SourcePosition position) noexcept {
        if (!plan_->sites_.push_back(BindingPlan::Site{
                .position = position,
                .reported = false,
                .failed = false,
                .read = false,
                .reported_limit = false,
            })) {
            return std::unexpected(Error::out_of_memory);
        }
        return static_cast<std::uint32_t>(plan_->sites_.size() - 1);
    }

    // Parses an expression that starts at `start` in its file. Gives no
    // value, with the warning "the <label> <noun> is not valid", when it is
    // not valid.
    std::expected<std::expected<ExpressionIndex, ExpressionSyntax>, Error>
    parse_and_warn(std::string_view text, SourcePosition start, bool exact, std::string_view label,
                   std::string_view noun) noexcept {
        const std::expected<ExpressionIndex, ExpressionSyntax> parsed =
            plan_->expressions_.parse(text, start, exact);
        if (!parsed && parsed.error().error == ExpressionSyntaxError::out_of_memory) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!parsed) {
            warn(parsed.error().position, MessageBuilder()
                                              .append("the ")
                                              .append(label)
                                              .append(" ")
                                              .append(noun)
                                              .append(" is not valid: ")
                                              .append(message_of(parsed.error().error))
                                              .view());
        }
        return parsed;
    }

    // Parses the expression of an attribute value, such as data-if, whose
    // calls run at each update.
    std::expected<std::expected<ExpressionIndex, ExpressionSyntax>, Error>
    parse_value(const Attribute& attribute, std::string_view label) noexcept {
        const auto parsed = parse_and_warn(attribute.value, attribute.value_position,
                                           attribute.value_is_source_text, label, "value");
        if (parsed && *parsed) {
            plan_->has_calls_ = plan_->has_calls_ || plan_->expressions_.has_call(**parsed);
        }
        return parsed;
    }

    // Reads the {{ }} parts of a text into the parts of the plan. Gives the
    // number of parts, or 0 when the text has no valid binding.
    std::expected<std::uint32_t, Error> read_parts(std::string_view text, SourcePosition start,
                                                   bool exact) noexcept {
        const std::size_t first = plan_->parts_.size();
        std::size_t literal_start = 0;
        std::size_t search = 0;
        bool any = false;
        while (true) {
            const std::size_t open = text.find("{{", search);
            if (open == std::string_view::npos) {
                break;
            }
            const std::size_t close = find_close(text, open + 2);
            if (close == std::string_view::npos) {
                warn(position_at(text, start, open, exact),
                     "the binding has no '}}': it shows as written");
                break;
            }
            const std::string_view inner = text.substr(open + 2, close - open - 2);
            const std::expected<std::expected<ExpressionIndex, ExpressionSyntax>, Error> result =
                parse_and_warn(inner, position_at(text, start, open + 2, exact), exact, "{{ }}",
                               "expression");
            if (!result) {
                return std::unexpected(result.error());
            }
            const std::expected<ExpressionIndex, ExpressionSyntax>& parsed = *result;
            if (parsed) {
                plan_->has_calls_ = plan_->has_calls_ || plan_->expressions_.has_call(*parsed);
                const std::expected<std::uint32_t, Error> site =
                    add_site(position_at(text, start, open, exact));
                if (!site ||
                    !add_part(text.substr(literal_start, open - literal_start), 0, 0, false) ||
                    !add_part({}, *parsed, *site, true)) {
                    return std::unexpected(Error::out_of_memory);
                }
                literal_start = close + 2;
                any = true;
            }
            search = close + 2;
        }
        if (!any) {
            plan_->parts_.truncate(first);
            return 0;
        }
        if (!add_part(text.substr(literal_start), 0, 0, false)) {
            return std::unexpected(Error::out_of_memory);
        }
        return static_cast<std::uint32_t>(plan_->parts_.size() - first);
    }

    std::expected<void, Error> add_part(std::string_view literal, ExpressionIndex expression,
                                        std::uint32_t site, bool is_expression) noexcept {
        if (!is_expression && literal.empty()) {
            return {};
        }
        return plan_->parts_.push_back(BindingPlan::Part{
            .literal = literal,
            .expression = expression,
            .site = site,
            .is_expression = is_expression,
        });
    }

    std::expected<void, Error> read_text(const Node& node, BindingPlan::NodePlan& plan) noexcept {
        if (!node.name_or_text.contains("{{")) {
            return {};
        }
        const auto first = static_cast<std::uint32_t>(plan_->parts_.size());
        const std::expected<std::uint32_t, Error> count =
            read_parts(node.name_or_text, node.position, true);
        if (!count) {
            return std::unexpected(count.error());
        }
        if (*count == 0) {
            return {};
        }
        check_model(node.position);
        plan.first_part = first;
        plan.part_count = *count;
        plan_->has_bindings_ = true;
        return {};
    }

    std::expected<void, Error> read_element(NodeIndex index, const Node& node,
                                            BindingPlan::NodePlan& plan) noexcept {
        plan.first_attribute = static_cast<std::uint32_t>(plan_->attributes_.size());
        plan.first_class = static_cast<std::uint32_t>(plan_->classes_.size());
        warn_unsupported_type(node);
        const std::span<const Attribute> attributes = source_->attributes(node);
        for (std::uint32_t number = 0; number < attributes.size(); ++number) {
            const Attribute& attribute = attributes[number];
            std::expected<void, Error> done{};
            if (attribute.name == "data-model") {
                done = read_model(attribute, plan);
            } else if (attribute.name == "data-if") {
                done = read_condition(attribute, plan);
            } else if (attribute.name == "data-for") {
                done = read_list(attribute, plan);
            } else if (attribute.name.starts_with(class_prefix)) {
                done = read_class(attribute);
            } else if (attribute.name == "data-on-click") {
                done = read_handler(index, node, attribute, HandlerEvent::click);
            } else if (attribute.name == "data-on-press") {
                done = read_handler(index, node, attribute, HandlerEvent::press);
            } else if (attribute.name == "data-on-release") {
                done = read_handler(index, node, attribute, HandlerEvent::release);
            } else if (attribute.name == "data-on-back") {
                done = read_handler(index, node, attribute, HandlerEvent::back);
            } else if (attribute.name == "data-on-input") {
                done = read_handler(index, node, attribute, HandlerEvent::input);
            } else if (attribute.name == "data-on-change") {
                done = read_handler(index, node, attribute, HandlerEvent::change);
            } else if (attribute.name == "data-on-animationend") {
                done = read_handler(index, node, attribute, HandlerEvent::animation_end);
            } else if (attribute.name.starts_with(handler_prefix)) {
                warn_unknown_event(attribute);
            } else if (attribute.name == "data-value") {
                done = read_control_value(node, attribute, plan);
            } else if (attribute.name == "data-l10n") {
                done = read_localization(node, number, attribute, plan);
            } else if (attribute.value.contains("{{")) {
                done = read_attribute(node, number, attribute);
            }
            if (!done) {
                return done;
            }
        }
        plan.attribute_count =
            static_cast<std::uint32_t>(plan_->attributes_.size()) - plan.first_attribute;
        plan.class_count = static_cast<std::uint32_t>(plan_->classes_.size()) - plan.first_class;
        return {};
    }

    // Warns for a data-on- attribute of an event that the library does not
    // have, such as data-on-hover: it never calls its function.
    void warn_unknown_event(const Attribute& attribute) const noexcept {
        warn(attribute.value_position,
             MessageBuilder()
                 .append(attribute.name)
                 .append(" has no effect: the events are data-on-click, data-on-press, "
                         "data-on-release, data-on-back, data-on-input, data-on-change and "
                         "data-on-animationend")
                 .view());
    }

    // Warns for an input type other than text, password, checkbox, range and
    // hidden: such an input acts as a text input.
    void warn_unsupported_type(const Node& node) const noexcept {
        if (node.name_or_text != "input") {
            return;
        }
        const Attribute* type = source_->find_attribute(node, "type");
        if (type == nullptr) {
            return;
        }
        for (const std::string_view supported :
             {"text", "password", "checkbox", "range", "hidden"}) {
            if (equals_ignoring_ascii_case(type->value, supported)) {
                return;
            }
        }
        warn(type->value_position, MessageBuilder()
                                       .append("the input type '")
                                       .append(type->value)
                                       .append("' is not supported: it acts as a text input")
                                       .view());
    }

    // Reads data-value, which must be the name of a value, because a change
    // of the control writes it.
    std::expected<void, Error> read_control_value(const Node& node, const Attribute& attribute,
                                                  BindingPlan::NodePlan& plan) noexcept {
        if (control_type(*source_, node) == ControlType::none) {
            warn(attribute.value_position, "data-value has an effect only on an input element");
            return {};
        }
        const auto parsed = parse_value(attribute, "data-value");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (!*parsed) {
            return {};
        }
        if (plan_->expressions_.value_name(**parsed).empty()) {
            warn(attribute.value_position, "the data-value value is not valid: expected the name "
                                           "of a value, such as audio.volume");
            return {};
        }
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        plan.control_value = **parsed;
        plan.control_value_site = *site;
        plan.has_control_value = true;
        plan_->has_bindings_ = true;
        return {};
    }

    // Reads data-l10n="key". The key can have {{ }} parts, as other
    // attributes can, so the expansion reads the key from the bound
    // attribute.
    std::expected<void, Error> read_localization(const Node& node, std::uint32_t number,
                                                 const Attribute& attribute,
                                                 BindingPlan::NodePlan& plan) noexcept {
        if (node.name_or_text == "input") {
            warn(attribute.value_position, "data-l10n has no effect on an input element");
            return {};
        }
        if (trim(attribute.value).empty()) {
            warn(attribute.value_position,
                 "the data-l10n value is empty: the element keeps its children");
            return {};
        }
        for (NodeIndex child = node.first_child; child != no_node;
             child = source_->nodes()[child].next_sibling) {
            if (source_->nodes()[child].kind == NodeKind::element) {
                warn(attribute.value_position, "the text of data-l10n replaces the children of "
                                               "the element: its child elements do not show");
                break;
            }
        }
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        plan.localization_site = *site;
        plan.has_localization = true;
        plan_->has_bindings_ = true;
        if (attribute.value.contains("{{")) {
            return read_attribute(node, number, attribute);
        }
        return {};
    }

    std::expected<void, Error> read_model(const Attribute& attribute,
                                          BindingPlan::NodePlan& plan) noexcept {
        const std::string_view name = trim(attribute.value);
        if (name.empty()) {
            warn(attribute.value_position, "the data-model value is empty: it uses no model");
            return {};
        }
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        plan.has_model = true;
        plan.model = name;
        plan.model_site = *site;
        plan_->has_bindings_ = true;
        return {};
    }

    std::expected<void, Error> read_condition(const Attribute& attribute,
                                              BindingPlan::NodePlan& plan) noexcept {
        const auto parsed = parse_value(attribute, "data-if");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (!*parsed) {
            return {};
        }
        check_model(attribute.value_position);
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        plan.has_condition = true;
        plan.condition = **parsed;
        plan.condition_site = *site;
        plan_->has_bindings_ = true;
        return {};
    }

    // Reads "item in list", with white space between the parts.
    std::expected<void, Error> read_list(const Attribute& attribute,
                                         BindingPlan::NodePlan& plan) noexcept {
        std::string_view rest = trim(attribute.value);
        const std::size_t item_size = name_length(rest, false);
        const std::string_view item = rest.substr(0, item_size);
        rest.remove_prefix(item_size);
        const std::string_view after_item = trim(rest);
        const bool spaced = !rest.empty() && is_white_space(rest.front());
        const bool has_in = spaced && after_item.starts_with("in") && after_item.size() > 2 &&
                            is_white_space(after_item[2]);
        const std::string_view list = has_in ? trim(after_item.substr(2)) : std::string_view();
        const bool valid = item_size != 0 && item != "true" && item != "false" && has_in &&
                           !list.empty() && name_length(list, true) == list.size();
        if (!valid) {
            warn(attribute.value_position,
                 "the data-for value is not valid: expected 'item in list', such as 'slot in "
                 "slots'");
            return {};
        }
        // data-for reads its list from the model around the element: a
        // data-model on the same element is the model of each copy.
        if (in_model_now_ && !parent_in_model_) {
            warn(attribute.value_position,
                 "data-for needs an element with data-model around it: a data-model on the same "
                 "element is the model of each copy");
        } else {
            check_model(attribute.value_position);
        }
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        plan.has_list = true;
        plan.item_name = item;
        plan.list_name = list;
        plan.list_site = *site;
        plan.list_position = attribute.value_position;
        plan_->has_bindings_ = true;
        return {};
    }

    std::expected<void, Error> read_class(const Attribute& attribute) noexcept {
        const std::string_view name = attribute.name.substr(class_prefix.size());
        if (name.empty()) {
            warn(attribute.value_position,
                 "data-class- needs a class name after it, such as data-class-active");
            return {};
        }
        const auto parsed = parse_value(attribute, attribute.name);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (!*parsed) {
            return {};
        }
        check_model(attribute.value_position);
        const std::expected<std::uint32_t, Error> site = add_site(attribute.value_position);
        if (!site) {
            return std::unexpected(site.error());
        }
        if (!plan_->classes_.push_back(BindingPlan::ClassToggle{
                .name = name,
                .expression = **parsed,
                .site = *site,
            })) {
            return std::unexpected(Error::out_of_memory);
        }
        plan_->has_bindings_ = true;
        return {};
    }

    std::expected<void, Error> read_handler(NodeIndex index, const Node& node,
                                            const Attribute& attribute,
                                            HandlerEvent event) noexcept {
        // The UI does not use a pointer over html or body (see
        // rkui_pointer_move), so a press or a click there must not run a
        // function too.
        const bool from_pointer = event == HandlerEvent::click || event == HandlerEvent::press ||
                                  event == HandlerEvent::release;
        if (from_pointer && Dom::is_html_or_body(node)) {
            warn(attribute.value_position,
                 MessageBuilder()
                     .append(attribute.name)
                     .append(" on html or body has no effect: the UI does not use the pointer "
                             "there, so put it on an element that covers the screen")
                     .view());
            return {};
        }
        const std::expected<std::expected<ExpressionIndex, ExpressionSyntax>, Error> result =
            parse_and_warn(attribute.value, attribute.value_position,
                           attribute.value_is_source_text, attribute.name, "value");
        if (!result) {
            return std::unexpected(result.error());
        }
        const std::expected<ExpressionIndex, ExpressionSyntax>& parsed = *result;
        if (!parsed) {
            return {};
        }
        const std::string_view name = plan_->expressions_.call_name(*parsed);
        if (name.empty()) {
            warn(attribute.value_position, MessageBuilder()
                                               .append("the ")
                                               .append(attribute.name)
                                               .append(" value is not valid: expected a function "
                                                       "call, such as start(1)")
                                               .view());
            return {};
        }
        if (!plan_->handlers_.push_back(BindingPlan::HandlerCall{
                .node = index,
                .event = event,
                .call = *parsed,
                .name = name,
                .position = attribute.value_position,
            })) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    std::expected<void, Error> read_attribute(const Node& node, std::uint32_t number,
                                              const Attribute& attribute) noexcept {
        if (node.name_or_text == "link" && attribute.name == "href") {
            warn(attribute.value_position, "a binding in the href of a link has no effect: the "
                                           "style sheets load with the document");
            return {};
        }
        const auto first = static_cast<std::uint32_t>(plan_->parts_.size());
        const std::expected<std::uint32_t, Error> count =
            read_parts(attribute.value, attribute.value_position, attribute.value_is_source_text);
        if (!count) {
            return std::unexpected(count.error());
        }
        if (*count == 0) {
            return {};
        }
        check_model(attribute.value_position);
        BindingPlan::AttributeBinding binding{
            .attribute = number,
            .first_part = first,
            .part_count = *count,
            .is_condition = false,
        };
        if (attribute.name == "disabled") {
            make_condition(binding);
        }
        if (!plan_->attributes_.push_back(binding)) {
            return std::unexpected(Error::out_of_memory);
        }
        plan_->has_bindings_ = true;
        return {};
    }

    // Makes `binding` a condition when its value is one {{ }} expression,
    // with only white space around it.
    void make_condition(BindingPlan::AttributeBinding& binding) const noexcept {
        std::uint32_t expressions = 0;
        std::uint32_t expression = 0;
        for (std::uint32_t index = binding.first_part;
             index < binding.first_part + binding.part_count; ++index) {
            const BindingPlan::Part& part = plan_->parts_[index];
            if (part.is_expression) {
                ++expressions;
                expression = index;
            } else if (!trim(part.literal).empty()) {
                return;
            }
        }
        if (expressions == 1) {
            binding.first_part = expression;
            binding.part_count = 1;
            binding.is_condition = true;
        }
    }

    BindingPlan* plan_;
    const Dom* source_;
    const DiagnosticSink* diagnostics_;
    // For each node: 1 when it or a parent has data-model.
    Array<std::uint8_t> in_model_;
    bool in_model_now_ = false;
    // A parent of the node that runs now has data-model.
    bool parent_in_model_ = false;
};

std::expected<BindingPlan, Error> BindingPlan::create(const Dom& source,
                                                      const HostAllocator& allocator,
                                                      const DiagnosticSink& diagnostics) noexcept {
    BindingPlan plan(Expressions(allocator, RKUI_MEMORY_TAG_DOCUMENT), allocator);
    RepeatFilter filter(diagnostics, allocator);
    const DiagnosticSink filtered = filter.sink();
    PlanReader reader(plan, source, filtered, allocator);
    if (const std::expected<void, Error> done = reader.read(); !done) {
        return std::unexpected(done.error());
    }
    return plan;
}

const BindingPlan::HandlerCall* BindingPlan::find_call(NodeIndex source_node,
                                                       HandlerEvent event) const noexcept {
    // The calls are in node order.
    const std::span<const HandlerCall> calls = handlers_.span();
    for (auto found = std::ranges::lower_bound(calls, source_node, {}, &HandlerCall::node);
         found != calls.end() && found->node == source_node; ++found) {
        if (found->event == event) {
            return &*found;
        }
    }
    return nullptr;
}

// Makes the bound tree of a source tree.
class Expander {
  public:
    Expander(BindingPlan& plan, const Dom& source, const BindingHost& host,
             const DiagnosticSink* diagnostics, const DomEdits* edits,
             const HostAllocator& allocator) noexcept
        : plan_(&plan), source_(&source), host_(&host), diagnostics_(diagnostics), edits_(edits),
          class_words_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          nodes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          attributes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          text_(allocator, RKUI_MEMORY_TAG_DOCUMENT), fixes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          last_child_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          source_of_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          scope_of_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          copy_(allocator, RKUI_MEMORY_TAG_DOCUMENT), scopes_(allocator, RKUI_MEMORY_TAG_DOCUMENT),
          tasks_(allocator, RKUI_MEMORY_TAG_DOCUMENT) {}

    std::expected<BoundTree, Error> run() noexcept {
        if (diagnostics_ != nullptr) {
            for (BindingPlan::Site& site : plan_->sites_.span()) {
                site.failed = false;
                site.read = false;
            }
        }
        if (!scopes_.push_back(BindingScope{
                .kind = BindingScope::Kind::root,
                .parent = 0,
                .name = {},
                .item_name = {},
                .item_index = 0,
            })) {
            return std::unexpected(Error::out_of_memory);
        }
        if (const std::expected<void, Error> pushed =
                push_siblings(first_top_level(), 0, no_node, false);
            !pushed) {
            return std::unexpected(pushed.error());
        }
        while (!tasks_.empty()) {
            const Task task = tasks_[tasks_.size() - 1];
            tasks_.truncate(tasks_.size() - 1);
            if (const std::expected<void, Error> done = run_task(task); !done) {
                return std::unexpected(done.error());
            }
        }
        fix_text();
        if (diagnostics_ != nullptr && !limit_hit_) {
            plan_->reported_node_limit_ = false;
        }
        if (diagnostics_ != nullptr) {
            // An unknown model gives its error also when its element is not
            // in the tree, for example under a data-if that is false.
            for (const BindingPlan::NodePlan& plan : plan_->nodes_.span()) {
                if (plan.has_model && !plan_->sites_[plan.model_site].read) {
                    check_model_site(plan);
                }
            }
            for (BindingPlan::Site& site : plan_->sites_.span()) {
                if (site.read && !site.failed) {
                    site.reported = false;
                }
            }
        }
        return BoundTree{
            .dom = Dom(std::move(nodes_), std::move(attributes_), std::move(text_)),
            .source = std::move(source_of_),
            .scope = std::move(scope_of_),
            .copy = std::move(copy_),
            .scopes = std::move(scopes_),
        };
    }

  private:
    // A source node to add to the bound tree under `parent`, in `scope`.
    // A node with data-for first makes one task for each item.
    struct Task {
        NodeIndex source;
        std::uint32_t scope;
        NodeIndex parent;
        bool copy;
        // True for a copy of a data-for element in its item scope.
        bool item;
    };

    // A view of the bound tree into text_, which can still move: it gets its
    // place after the expansion.
    enum class FixTarget : std::uint8_t {
        // The text of a node.
        text,
        attribute_value,
        attribute_name,
    };
    struct TextFix {
        FixTarget target;
        std::uint32_t index;
        std::uint32_t offset;
        std::uint32_t size;
    };

    [[nodiscard]] NodeIndex first_top_level() const noexcept {
        const std::span<const Node> nodes = source_->nodes();
        for (NodeIndex index = 0; index < nodes.size(); ++index) {
            if (nodes[index].parent == no_node) {
                return index;
            }
        }
        return no_node;
    }

    // Pushes tasks for `first` and its next siblings, in reverse order, so
    // that the first one runs first.
    std::expected<void, Error> push_siblings(NodeIndex first, std::uint32_t scope, NodeIndex parent,
                                             bool copy) noexcept {
        const std::size_t start = tasks_.size();
        for (NodeIndex node = first; node != no_node; node = source_->nodes()[node].next_sibling) {
            if (!tasks_.push_back(Task{
                    .source = node,
                    .scope = scope,
                    .parent = parent,
                    .copy = copy,
                    .item = false,
                })) {
                return std::unexpected(Error::out_of_memory);
            }
        }
        reverse_tasks(start);
        return {};
    }

    void reverse_tasks(std::size_t start) noexcept {
        for (std::size_t low = start, high = tasks_.size(); low + 1 < high; ++low, --high) {
            std::swap(tasks_[low], tasks_[high - 1]);
        }
    }

    std::expected<void, Error> run_task(const Task& task) noexcept {
        const BindingPlan::NodePlan& plan = plan_->nodes_[task.source];
        if (plan.has_list && !task.item) {
            return expand_list(task, plan);
        }
        return add_node(task, plan);
    }

    std::expected<void, Error> expand_list(const Task& task,
                                           const BindingPlan::NodePlan& plan) noexcept {
        const std::uint32_t model_at = model_scope_of(scopes_.span(), task.scope);
        if (scopes_[model_at].kind != BindingScope::Kind::model) {
            return {};
        }
        const Model* model = host_->models->find(scopes_[model_at].name);
        if (model == nullptr) {
            // The data-model element reported it.
            return {};
        }
        BindingPlan::Site& site = plan_->sites_[plan.list_site];
        site.read = true;
        const ListValues* list = model->find_list(plan.list_name);
        if (list == nullptr) {
            fail(site, MessageBuilder()
                           .append("the list '")
                           .append(plan.list_name)
                           .append("' is not bound in the model '")
                           .append(model->name())
                           .append("'")
                           .view());
            return {};
        }
        if (list->host_count() > list->count() && diagnostics_ != nullptr && !site.reported_limit) {
            MessageBuilder message;
            message.append("the list '").append(plan.list_name).append("' has more than ");
            write_decimal(message, ModelStore::max_items, 0, 0);
            message.append(" items: only the first ");
            write_decimal(message, ModelStore::max_items, 0, 0);
            message.append(" show");
            diagnostics_->report(Severity::warning, site.position, message.view());
        }
        if (diagnostics_ != nullptr) {
            site.reported_limit = list->host_count() > list->count();
        }
        const std::size_t start = tasks_.size();
        for (std::uint32_t index = 0; index < list->count(); ++index) {
            if (!scopes_.push_back(BindingScope{
                    .kind = BindingScope::Kind::item,
                    .parent = task.scope,
                    .name = plan.list_name,
                    .item_name = plan.item_name,
                    .item_index = index,
                })) {
                return std::unexpected(Error::out_of_memory);
            }
            if (!tasks_.push_back(Task{
                    .source = task.source,
                    .scope = static_cast<std::uint32_t>(scopes_.size() - 1),
                    .parent = task.parent,
                    .copy = true,
                    .item = true,
                })) {
                return std::unexpected(Error::out_of_memory);
            }
        }
        reverse_tasks(start);
        return {};
    }

    // Reports an error of a binding, once until it finds its names again.
    void fail(BindingPlan::Site& site, std::string_view message) noexcept {
        fail_at(site, message, site.position);
    }

    void fail_at(BindingPlan::Site& site, std::string_view message, SourcePosition position,
                 Severity severity = Severity::error) noexcept {
        if (diagnostics_ == nullptr) {
            return;
        }
        site.failed = true;
        if (!site.reported) {
            site.reported = true;
            diagnostics_->report(severity, position, message);
        }
    }

    // The value of an expression, or no value after an error. Reports the
    // error, unless it comes from a model that is missing, which its
    // data-model element reports.
    std::expected<rkui_value, NotFound> evaluate(ExpressionIndex expression, std::uint32_t site,
                                                 std::uint32_t scope, NodeIndex element) noexcept {
        BindingPlan::Site& state = plan_->sites_[site];
        state.read = true;
        site_ = site;
        scope_ = scope;
        element_ = element;
        info_ = LookupInfo{.silent = false, .item_name = {}, .model_name = {}};
        const ExpressionScope expression_scope{
            .user_data = this,
            .find = &find,
            .call = &call,
            .report = &report,
        };
        const std::expected<rkui_value, EvaluationError> value =
            plan_->expressions_.evaluate(expression, expression_scope);
        if (value) {
            return *value;
        }
        if (info_.silent && value.error().kind == EvaluationErrorKind::unknown_value) {
            return std::unexpected(NotFound::not_found);
        }
        MessageBuilder message;
        write_evaluation_error(message, value.error(), info_);
        fail_at(state, message.view(), value.error().position);
        return std::unexpected(NotFound::not_found);
    }

    static std::expected<rkui_value, NotFound> find(void* user_data,
                                                    std::string_view name) noexcept {
        return static_cast<Expander*>(user_data)->find_name(name);
    }

    // Reports an error after which the evaluation goes on.
    static void report(void* user_data, const EvaluationError& error) noexcept {
        auto* self = static_cast<Expander*>(user_data);
        MessageBuilder message;
        write_evaluation_error(message, error, self->info_);
        self->fail_at(self->plan_->sites_[self->site_], message.view(), error.position);
    }

    static std::expected<rkui_value, NotFound> call(void* user_data, std::string_view name,
                                                    std::span<const rkui_value> arguments,
                                                    SourcePosition /*position*/) noexcept {
        const auto* self = static_cast<const Expander*>(user_data);
        return self->host_->call(self->host_->user_data, name, arguments, self->element_);
    }

    std::expected<rkui_value, NotFound> find_name(std::string_view name) noexcept {
        return find_bound_value(*host_->models, scopes_.span(), scope_, name, info_);
    }

    // Appends the text of a value to text_.
    std::expected<void, Error> append_value(const rkui_value& value) noexcept {
        if (value.type == RKUI_VALUE_STRING) {
            return append(string_of(value));
        }
        if (value.type == RKUI_VALUE_BOOLEAN) {
            return append(value.boolean != 0 ? "true" : "false");
        }
        std::array<char, max_number_text> number{};
        const std::size_t size = double_to_text(value.number, number);
        return append(std::string_view(number.data(), size));
    }

    std::expected<void, Error> append(std::string_view text) noexcept {
        return text_.append(std::span<const char>(text.data(), text.size()));
    }

    // Writes the text of the parts of a binding to text_, and gives its
    // offset. A part with an error gives no text.
    std::expected<std::uint32_t, Error> write_parts(std::uint32_t first, std::uint32_t count,
                                                    std::uint32_t scope,
                                                    NodeIndex element) noexcept {
        const auto offset = static_cast<std::uint32_t>(text_.size());
        for (std::uint32_t index = first; index < first + count; ++index) {
            const BindingPlan::Part& part = plan_->parts_[index];
            if (!part.is_expression) {
                if (!append(part.literal)) {
                    return std::unexpected(Error::out_of_memory);
                }
                continue;
            }
            const std::expected<rkui_value, NotFound> value =
                evaluate(part.expression, part.site, scope, element);
            const std::expected<void, Error> written =
                value ? append_value(*value) : std::expected<void, Error>();
            host_->end_values(host_->user_data);
            if (!written) {
                return std::unexpected(written.error());
            }
        }
        return offset;
    }

    std::expected<void, Error> add_fix(FixTarget target, std::size_t index,
                                       std::uint32_t offset) noexcept {
        return fixes_.push_back(TextFix{
            .target = target,
            .index = static_cast<std::uint32_t>(index),
            .offset = offset,
            .size = static_cast<std::uint32_t>(text_.size()) - offset,
        });
    }

    void fix_text() noexcept {
        for (const TextFix& fix : fixes_.span()) {
            const std::string_view text(text_.data() + fix.offset, fix.size);
            switch (fix.target) {
            case FixTarget::text:
                nodes_[fix.index].name_or_text = text;
                break;
            case FixTarget::attribute_value:
                attributes_[fix.index].value = text;
                break;
            case FixTarget::attribute_name:
                attributes_[fix.index].name = text;
                break;
            }
        }
    }

    // The scope of the bindings of an element and its children: a new model
    // scope for an element with data-model, which reads its model in its own
    // bindings too.
    std::expected<std::uint32_t, Error> element_scope(const Task& task,
                                                      const BindingPlan::NodePlan& plan) noexcept {
        if (!plan.has_model) {
            return task.scope;
        }
        if (!scopes_.push_back(BindingScope{
                .kind = BindingScope::Kind::model,
                .parent = task.scope,
                .name = plan.model,
                .item_name = {},
                .item_index = 0,
            })) {
            return std::unexpected(Error::out_of_memory);
        }
        return static_cast<std::uint32_t>(scopes_.size() - 1);
    }

    // True when a data-if of the element is false or has an error.
    bool removed_by_condition(const BindingPlan::NodePlan& plan, std::uint32_t scope,
                              NodeIndex element) noexcept {
        if (!plan.has_condition) {
            return false;
        }
        const std::expected<rkui_value, NotFound> value =
            evaluate(plan.condition, plan.condition_site, scope, element);
        host_->end_values(host_->user_data);
        return !value || !is_truthy(*value);
    }

    // True when the tree has room for one more node. Warns once when it has
    // not.
    bool has_room(SourcePosition position) noexcept {
        if (nodes_.size() < max_bound_nodes) {
            return true;
        }
        limit_hit_ = true;
        if (!plan_->reported_node_limit_ && diagnostics_ != nullptr) {
            plan_->reported_node_limit_ = true;
            MessageBuilder message;
            message.append("the bindings make more than ");
            write_decimal(message, max_bound_nodes, 0, 0);
            message.append(" nodes: the rest do not show");
            diagnostics_->report(Severity::warning, position, message.view());
        }
        return false;
    }

    // Reports a data-model element whose model is not registered.
    void check_model_site(const BindingPlan::NodePlan& plan) noexcept {
        BindingPlan::Site& site = plan_->sites_[plan.model_site];
        site.read = true;
        if (host_->models->find(plan.model) == nullptr) {
            fail(site, MessageBuilder()
                           .append("the model '")
                           .append(plan.model)
                           .append("' is not registered")
                           .view());
        }
    }

    std::expected<void, Error> add_node(const Task& task,
                                        const BindingPlan::NodePlan& plan) noexcept {
        const Node& source = source_->nodes()[task.source];
        const auto live = static_cast<NodeIndex>(nodes_.size());
        const bool is_element = source.kind == NodeKind::element;
        const std::expected<std::uint32_t, Error> scope =
            is_element ? element_scope(task, plan) : task.scope;
        if (!scope) {
            return std::unexpected(scope.error());
        }
        const NodeIndex element = task.copy ? no_node : task.source;
        // An unknown model gives its error also when data-if removes the
        // element.
        if (is_element && plan.has_model) {
            check_model_site(plan);
        }
        if ((is_element && removed_by_condition(plan, *scope, element)) ||
            !has_room(source.position)) {
            return {};
        }
        Node node = source;
        node.parent = task.parent;
        node.first_child = no_node;
        node.next_sibling = no_node;
        node.previous_sibling = no_node;
        node.first_attribute = static_cast<std::uint32_t>(attributes_.size());
        node.attribute_count = 0;
        if (!nodes_.push_back(node) || !last_child_.push_back(no_node) ||
            !source_of_.push_back(task.source) || !scope_of_.push_back(*scope) ||
            !copy_.push_back(task.copy ? 1 : 0)) {
            return std::unexpected(Error::out_of_memory);
        }
        link(live, task.parent);
        if (!is_element) {
            if (plan.part_count == 0) {
                return {};
            }
            const std::expected<std::uint32_t, Error> offset = write_parts(
                plan.first_part, plan.part_count, *scope, task.copy ? no_node : source.parent);
            if (!offset || !add_fix(FixTarget::text, live, *offset)) {
                return std::unexpected(Error::out_of_memory);
            }
            return {};
        }
        if (const std::expected<void, Error> added =
                add_attributes(task, plan, live, *scope, element);
            !added) {
            return added;
        }
        // A text input shows its value as its only child.
        if (control_type(*source_, source) == ControlType::text) {
            return add_value_text(live, *scope, source.position);
        }
        // A text edit replaces the children, with their bindings.
        if (const DomEdit* text = DomEdits::find_text(edits_of(task)); text != nullptr) {
            return add_edit_text(task, live, *scope, edits_->value(*text));
        }
        // So does the text of data-l10n.
        const std::expected<bool, Error> localized = add_localized_text(task, plan, live, *scope);
        if (!localized) {
            return std::unexpected(localized.error());
        }
        if (*localized) {
            return {};
        }
        return push_siblings(source.first_child, *scope, live, task.copy);
    }

    // Adds the value attribute of the text input `parent` as its only
    // child, a new node whose source node is the input.
    std::expected<void, Error> add_value_text(NodeIndex parent, std::uint32_t scope,
                                              SourcePosition position) noexcept {
        std::string_view value;
        std::size_t value_index = attributes_.size();
        const Node& input = nodes_[parent];
        for (std::size_t index = input.first_attribute;
             index < input.first_attribute + input.attribute_count; ++index) {
            if (attributes_[index].name == "value") {
                value = attributes_[index].value;
                value_index = index;
            }
        }
        // A value from a binding is in text_ and gets its place after the
        // expansion: the text takes the same place.
        const TextFix* bound = nullptr;
        for (const TextFix& fix : fixes_.span()) {
            if (fix.target == FixTarget::attribute_value && fix.index == value_index) {
                bound = &fix;
            }
        }
        const TextFix value_fix = bound != nullptr ? *bound : TextFix{};
        // The node is there also with no value, so that the document can
        // show the text that the player types.
        if (!has_room(position)) {
            return {};
        }
        const auto text_node = static_cast<NodeIndex>(nodes_.size());
        const auto offset = static_cast<std::uint32_t>(text_.size());
        // A copy: the push below can move the array.
        const NodeIndex source = source_of_[parent];
        if (!nodes_.push_back(Node{
                .kind = NodeKind::text,
                .name_or_text = {},
                .parent = parent,
                .first_child = no_node,
                .next_sibling = no_node,
                .previous_sibling = no_node,
                .first_attribute = static_cast<std::uint32_t>(attributes_.size()),
                .attribute_count = 0,
                .position = position,
            }) ||
            !last_child_.push_back(no_node) || !source_of_.push_back(source) ||
            !scope_of_.push_back(scope) || !copy_.push_back(edit_text_copy)) {
            return std::unexpected(Error::out_of_memory);
        }
        const bool fixed = bound != nullptr
                               ? fixes_
                                     .push_back(TextFix{
                                         .target = FixTarget::text,
                                         .index = text_node,
                                         .offset = value_fix.offset,
                                         .size = value_fix.size,
                                     })
                                     .has_value()
                               : append(value) && add_fix(FixTarget::text, text_node, offset);
        if (!fixed) {
            return std::unexpected(Error::out_of_memory);
        }
        link(text_node, parent);
        return {};
    }

    // Adds the text of a text edit or of data-l10n as the only child of the
    // element `parent`. When the first child of the source element is a
    // text, the text takes its place, so that an element with only one text
    // keeps its nodes, as for a change of a {{ }} text; else it is a new
    // node. When `text` is in text_, text_ must have room for a copy of it.
    std::expected<void, Error> add_edit_text(const Task& task, NodeIndex parent,
                                             std::uint32_t scope, std::string_view text) noexcept {
        const Node& element = source_->nodes()[task.source];
        const bool replaces_text = element.first_child != no_node &&
                                   source_->nodes()[element.first_child].kind == NodeKind::text;
        if ((text.empty() && !replaces_text) || !has_room(element.position)) {
            return {};
        }
        const auto text_node = static_cast<NodeIndex>(nodes_.size());
        const auto offset = static_cast<std::uint32_t>(text_.size());
        const NodeIndex source = replaces_text ? element.first_child : task.source;
        if (!nodes_.push_back(Node{
                .kind = NodeKind::text,
                .name_or_text = {},
                .parent = parent,
                .first_child = no_node,
                .next_sibling = no_node,
                .previous_sibling = no_node,
                .first_attribute = static_cast<std::uint32_t>(attributes_.size()),
                .attribute_count = 0,
                .position = source_->nodes()[source].position,
            }) ||
            !last_child_.push_back(no_node) || !source_of_.push_back(source) ||
            !scope_of_.push_back(scope) ||
            !copy_.push_back(replaces_text ? std::uint8_t{0} : edit_text_copy) || !append(text) ||
            !add_fix(FixTarget::text, text_node, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        link(text_node, parent);
        return {};
    }

    // The key of the data-l10n attribute of an element after its bindings
    // and edits: a view of text_ from `offset`, or else `text`.
    struct LocalizationKey {
        bool found;
        // True when the key is not from the file but from an edit of native
        // code: the diagnostics are for the author of the file only.
        bool from_edit;
        bool in_text;
        std::uint32_t offset;
        std::string_view text;
    };

    [[nodiscard]] LocalizationKey find_localization_key(const Task& task,
                                                        NodeIndex live) const noexcept {
        const std::span<const DomEdit> edits = edits_of(task);
        const DomEdit* edit = edits.empty() ? nullptr : edits_->find_attribute(edits, "data-l10n");
        const bool from_edit = edit != nullptr && edit->kind == DomEditKind::attribute;
        const Node& node = nodes_[live];
        for (std::uint32_t index = node.first_attribute;
             index < node.first_attribute + node.attribute_count; ++index) {
            // An attribute from an edit gets its name after the expansion,
            // so only the attributes of the file have a name now.
            if (attributes_[index].name != "data-l10n") {
                continue;
            }
            for (const TextFix& fix : fixes_.span()) {
                if (fix.target == FixTarget::attribute_value && fix.index == index) {
                    return LocalizationKey{
                        .found = true,
                        .from_edit = from_edit,
                        .in_text = true,
                        .offset = fix.offset,
                        .text = {text_.data() + fix.offset, fix.size},
                    };
                }
            }
            return LocalizationKey{
                .found = true,
                .from_edit = false,
                .in_text = false,
                .offset = 0,
                .text = attributes_[index].value,
            };
        }
        if (from_edit) {
            return LocalizationKey{
                .found = true,
                .from_edit = true,
                .in_text = false,
                .offset = 0,
                .text = edits_->value(*edit),
            };
        }
        return LocalizationKey{
            .found = false,
            .from_edit = false,
            .in_text = false,
            .offset = 0,
            .text = {},
        };
    }

    // Reports a warning of a binding, once until it has no problem again.
    void warn(BindingPlan::Site& site, std::string_view message) noexcept {
        fail_at(site, message, site.position, Severity::warning);
    }

    // Adds the text of the data-l10n key of the element `live` as its only
    // child: the text from the lookup function of the host, or else the
    // key. Gives false when the element has no key, so that it keeps its
    // children.
    std::expected<bool, Error> add_localized_text(const Task& task,
                                                  const BindingPlan::NodePlan& plan, NodeIndex live,
                                                  std::uint32_t scope) noexcept {
        if (nodes_[live].name_or_text == "input") {
            return false;
        }
        const LocalizationKey key = find_localization_key(task, live);
        const std::string_view key_text = trim(key.text);
        if (!key.found || key_text.empty()) {
            return false;
        }
        BindingPlan::Site* site = plan.has_localization && !key.from_edit
                                      ? &plan_->sites_[plan.localization_site]
                                      : nullptr;
        if (site != nullptr) {
            site->read = true;
        }
        const std::expected<BindingHost::LocalizedText, NotFound> found =
            host_->localize == nullptr ? std::unexpected(NotFound::not_found)
                                       : host_->localize(host_->user_data, key_text);
        std::string_view text = key_text;
        if (found) {
            text = found->text;
            if (found->bad_utf8 && site != nullptr) {
                warn(*site, MessageBuilder()
                                .append("the text of the localization key '")
                                .append(key_text)
                                .append("' is not valid UTF-8: each bad byte shows as U+FFFD")
                                .view());
            }
        } else if (host_->localize != nullptr && site != nullptr) {
            warn(*site, MessageBuilder()
                            .append("the lookup function has no text for the localization "
                                    "key '")
                            .append(key_text)
                            .append("': the element shows the key")
                            .view());
        }
        if (!found && key.in_text) {
            // The key is in text_, which the copy can move: make room first,
            // then take the view again.
            const auto offset =
                key.offset + static_cast<std::uint32_t>(key_text.data() - key.text.data());
            const auto size = key_text.size();
            if (!text_.reserve_more(size)) {
                return std::unexpected(Error::out_of_memory);
            }
            text = std::string_view(text_.data() + offset, size);
        }
        const std::expected<void, Error> added = add_edit_text(task, live, scope, text);
        host_->end_values(host_->user_data);
        if (!added) {
            return std::unexpected(added.error());
        }
        return true;
    }

    void link(NodeIndex live, NodeIndex parent) noexcept {
        link_after(nodes_.span(), live, parent == no_node ? last_top_ : last_child_[parent]);
    }

    // The {{ }} binding of the attribute at `number` of an element, or null.
    [[nodiscard]] const BindingPlan::AttributeBinding*
    find_attribute_binding(const BindingPlan::NodePlan& plan, std::uint32_t number) const noexcept {
        for (std::uint32_t index = plan.first_attribute;
             index < plan.first_attribute + plan.attribute_count; ++index) {
            if (plan_->attributes_[index].attribute == number) {
                return &plan_->attributes_[index];
            }
        }
        return nullptr;
    }

    // Adds an attribute, with the text of its {{ }} binding and, for the
    // class attribute, the classes of data-class-NAME and of the edits. The
    // value of an attribute edit `edit` replaces the value and its binding.
    std::expected<void, Error> add_attribute(Attribute attribute, std::uint32_t number,
                                             const BindingPlan::NodePlan& plan, std::uint32_t scope,
                                             NodeIndex element, std::span<const DomEdit> edits,
                                             const DomEdit* edit) noexcept {
        const BindingPlan::AttributeBinding* binding =
            edit == nullptr ? find_attribute_binding(plan, number) : nullptr;
        if (binding != nullptr && binding->is_condition) {
            return add_condition_attribute(attribute, plan_->parts_[binding->first_part], scope,
                                           element);
        }
        const bool is_class = attribute.name == "class";
        const bool rewrite = edit != nullptr || binding != nullptr ||
                             (is_class && (plan.class_count != 0 || has_class_edits(edits)));
        const auto offset = static_cast<std::uint32_t>(text_.size());
        if (rewrite) {
            const bool written =
                binding != nullptr
                    ? write_parts(binding->first_part, binding->part_count, scope, element)
                          .has_value()
                    : append(edit != nullptr ? edits_->value(*edit) : attribute.value).has_value();
            if (!written || (is_class && (!append_classes(plan, scope, element, offset) ||
                                          !apply_class_edits(edits, offset)))) {
                return std::unexpected(Error::out_of_memory);
            }
            attribute.value_is_source_text = false;
        }
        if (!attributes_.push_back(attribute) ||
            (rewrite && !add_fix(FixTarget::attribute_value, attributes_.size() - 1, offset))) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    // Adds an attribute whose value is the one expression `part`, when the
    // expression is true. As for data-if, an expression with an error is
    // false.
    std::expected<void, Error> add_condition_attribute(Attribute attribute,
                                                       const BindingPlan::Part& part,
                                                       std::uint32_t scope,
                                                       NodeIndex element) noexcept {
        const std::expected<rkui_value, NotFound> value =
            evaluate(part.expression, part.site, scope, element);
        const auto offset = static_cast<std::uint32_t>(text_.size());
        const bool shown = value && is_truthy(*value);
        const bool written = !shown || append_value(*value);
        host_->end_values(host_->user_data);
        if (!written) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!shown) {
            return {};
        }
        attribute.value_is_source_text = false;
        if (!attributes_.push_back(attribute) ||
            !add_fix(FixTarget::attribute_value, attributes_.size() - 1, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    // Adds an attribute that the source element does not have, from an
    // attribute edit.
    std::expected<void, Error> add_new_attribute(const DomEdit& edit,
                                                 const BindingPlan::NodePlan& plan,
                                                 std::uint32_t scope, NodeIndex element,
                                                 std::span<const DomEdit> edits,
                                                 SourcePosition position) noexcept {
        const auto name_offset = static_cast<std::uint32_t>(text_.size());
        if (!append(edits_->name(edit))) {
            return std::unexpected(Error::out_of_memory);
        }
        const auto name_fix_size = static_cast<std::uint32_t>(text_.size());
        const auto offset = static_cast<std::uint32_t>(text_.size());
        const bool is_class = edits_->name(edit) == "class";
        if (!append(edits_->value(edit)) ||
            (is_class && (!append_classes(plan, scope, element, offset) ||
                          !apply_class_edits(edits, offset)))) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!attributes_.push_back(Attribute{
                .name = {},
                .value = {},
                .value_position = position,
                .value_is_source_text = false,
            }) ||
            !fixes_.push_back(TextFix{
                .target = FixTarget::attribute_name,
                .index = static_cast<std::uint32_t>(attributes_.size() - 1),
                .offset = name_offset,
                .size = name_fix_size - name_offset,
            }) ||
            !add_fix(FixTarget::attribute_value, attributes_.size() - 1, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    // Adds a class attribute for the classes of data-class-NAME and of the
    // edits, for an element with no class attribute.
    std::expected<void, Error> add_class_attribute(const BindingPlan::NodePlan& plan,
                                                   std::uint32_t scope, NodeIndex element,
                                                   SourcePosition position,
                                                   std::span<const DomEdit> edits) noexcept {
        const auto offset = static_cast<std::uint32_t>(text_.size());
        if (!append_classes(plan, scope, element, offset) || !apply_class_edits(edits, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        if (text_.size() == offset) {
            return {};
        }
        if (!attributes_.push_back(Attribute{
                .name = "class",
                .value = {},
                .value_position = position,
                .value_is_source_text = false,
            }) ||
            !add_fix(FixTarget::attribute_value, attributes_.size() - 1, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    std::expected<void, Error> add_attributes(const Task& task, const BindingPlan::NodePlan& plan,
                                              NodeIndex live, std::uint32_t scope,
                                              NodeIndex element) noexcept {
        const Node& source = source_->nodes()[task.source];
        const std::span<const Attribute> attributes = source_->attributes(source);
        const std::span<const DomEdit> edits = edits_of(task);
        // The value of data-value replaces the checked attribute of a
        // checkbox, and the value attribute of the other controls.
        const ControlType type =
            plan.has_control_value ? control_type(*source_, source) : ControlType::none;
        const std::string_view bound_name = bound_attribute(type);
        bool has_class = false;
        for (std::uint32_t number = 0; number < attributes.size(); ++number) {
            const DomEdit* edit =
                edits.empty() ? nullptr : edits_->find_attribute(edits, attributes[number].name);
            if (is_dropped(edit, attributes[number].name, bound_name)) {
                continue;
            }
            has_class = has_class || attributes[number].name == "class";
            if (const std::expected<void, Error> added =
                    add_attribute(attributes[number], number, plan, scope, element, edits, edit);
                !added) {
                return added;
            }
        }
        // The attributes that only the edits have come after the others, as
        // in a browser.
        for (const DomEdit& edit : edits) {
            if (edit.kind != DomEditKind::attribute ||
                source_->find_attribute(source, edits_->name(edit)) != nullptr) {
                continue;
            }
            has_class = has_class || edits_->name(edit) == "class";
            if (const std::expected<void, Error> added =
                    add_new_attribute(edit, plan, scope, element, edits, source.position);
                !added) {
                return added;
            }
        }
        if (!has_class && (plan.class_count != 0 || has_class_edits(edits))) {
            if (const std::expected<void, Error> added =
                    add_class_attribute(plan, scope, element, source.position, edits);
                !added) {
                return added;
            }
        }
        if (const std::expected<void, Error> added =
                add_control_value(plan, type, bound_name, scope, element, source.position);
            !added) {
            return added;
        }
        nodes_[live].attribute_count =
            static_cast<std::uint32_t>(attributes_.size()) - nodes_[live].first_attribute;
        return {};
    }

    // True for an attribute that the bound tree does not get: an edit
    // removed it, or data-value replaces it (`bound_name`).
    [[nodiscard]] static bool is_dropped(const DomEdit* edit, std::string_view name,
                                         std::string_view bound_name) noexcept {
        return (edit != nullptr && edit->kind == DomEditKind::attribute_removed) ||
               (!bound_name.empty() && name == bound_name);
    }

    // The attribute that the value of data-value replaces, or an empty view
    // for an element that is not a form control.
    [[nodiscard]] static std::string_view bound_attribute(ControlType type) noexcept {
        if (type == ControlType::none) {
            return {};
        }
        return type == ControlType::checkbox ? "checked" : "value";
    }

    // Adds the attribute `name` that gives the value of the data-value of a
    // control: checked when the value is true for a checkbox, else value
    // with the text of the value. A value that the binding cannot find
    // gives no attribute, and an empty name (no data-value) none at all.
    std::expected<void, Error> add_control_value(const BindingPlan::NodePlan& plan,
                                                 ControlType type, std::string_view name,
                                                 std::uint32_t scope, NodeIndex element,
                                                 SourcePosition position) noexcept {
        if (name.empty()) {
            return {};
        }
        const std::expected<rkui_value, NotFound> value =
            evaluate(plan.control_value, plan.control_value_site, scope, element);
        const auto offset = static_cast<std::uint32_t>(text_.size());
        const bool shown = value && (type != ControlType::checkbox || is_truthy(*value));
        const bool written = !shown || type == ControlType::checkbox || append_value(*value);
        host_->end_values(host_->user_data);
        if (!written) {
            return std::unexpected(Error::out_of_memory);
        }
        if (!shown) {
            return {};
        }
        if (!attributes_.push_back(Attribute{
                .name = name,
                .value = {},
                .value_position = position,
                .value_is_source_text = false,
            }) ||
            !add_fix(FixTarget::attribute_value, attributes_.size() - 1, offset)) {
            return std::unexpected(Error::out_of_memory);
        }
        return {};
    }

    // The edits of native code for the element of a task. A data-for copy
    // has none, because its source node has no handle for a change.
    [[nodiscard]] std::span<const DomEdit> edits_of(const Task& task) const noexcept {
        return edits_ == nullptr ? std::span<const DomEdit>() : edits_->of(task.source);
    }

    [[nodiscard]] static bool has_class_edits(std::span<const DomEdit> edits) noexcept {
        return std::ranges::any_of(
            edits, [](const DomEdit& edit) noexcept { return is_class_edit(edit.kind); });
    }

    // Applies the class edits to the class attribute in text_ from `start`,
    // as classList does in a browser: after the first class edit, the value
    // has each class once, with one space between classes.
    std::expected<void, Error> apply_class_edits(std::span<const DomEdit> edits,
                                                 std::size_t start) noexcept {
        if (!has_class_edits(edits)) {
            return {};
        }
        class_words_.clear();
        const auto word_of = [this](const TextRange& range) noexcept {
            return std::string_view(text_.data() + range.offset, range.size);
        };
        const auto find_word = [&](std::string_view word) noexcept {
            return std::ranges::find_if(class_words_.span(), [&](const TextRange& range) noexcept {
                return word_of(range) == word;
            });
        };
        const std::string_view value(text_.data() + start, text_.size() - start);
        bool full = false;
        any_word(value, [&](std::string_view word) noexcept {
            if (find_word(word) == class_words_.span().end() &&
                !class_words_.push_back(TextRange{
                    .offset = static_cast<std::uint32_t>(word.data() - text_.data()),
                    .size = static_cast<std::uint32_t>(word.size()),
                })) {
                full = true;
            }
            return false;
        });
        if (full) {
            return std::unexpected(Error::out_of_memory);
        }
        for (const DomEdit& edit : edits) {
            if (!is_class_edit(edit.kind)) {
                continue;
            }
            const std::string_view name = edits_->name(edit);
            auto found = find_word(name);
            if (edit.kind == DomEditKind::class_added_last && found != class_words_.span().end()) {
                class_words_.erase_first(*found);
                found = class_words_.span().end();
            }
            if (edit.kind != DomEditKind::class_removed && found == class_words_.span().end()) {
                const auto offset = static_cast<std::uint32_t>(text_.size());
                if (!append(name) || !class_words_.push_back(TextRange{
                                         .offset = offset,
                                         .size = static_cast<std::uint32_t>(name.size()),
                                     })) {
                    return std::unexpected(Error::out_of_memory);
                }
            } else if (edit.kind == DomEditKind::class_removed &&
                       found != class_words_.span().end()) {
                class_words_.erase_first(*found);
            }
        }
        // Writes the words after the text, then moves them to `start`. The
        // words are in text_, so it gets its room first.
        const std::size_t joined = text_.size();
        std::size_t needed = 0;
        for (const TextRange& range : class_words_.span()) {
            needed += range.size + 1;
        }
        if (!text_.reserve(joined + needed)) {
            return std::unexpected(Error::out_of_memory);
        }
        for (const TextRange& range : class_words_.span()) {
            if (text_.size() != joined) {
                text_.push_back_within_capacity(' ');
            }
            text_.append_within_capacity(
                std::span<const char>(text_.data() + range.offset, range.size));
        }
        const std::size_t size = text_.size() - joined;
        std::ranges::copy(text_.span().subspan(joined, size), text_.span().subspan(start).begin());
        text_.truncate(start + size);
        return {};
    }

    // Appends the classes of the data-class-NAME bindings that are true,
    // each after a space when the class attribute has text after `start`.
    std::expected<void, Error> append_classes(const BindingPlan::NodePlan& plan,
                                              std::uint32_t scope, NodeIndex element,
                                              std::size_t start) noexcept {
        for (std::uint32_t index = plan.first_class; index < plan.first_class + plan.class_count;
             ++index) {
            const BindingPlan::ClassToggle& toggle = plan_->classes_[index];
            const std::expected<rkui_value, NotFound> value =
                evaluate(toggle.expression, toggle.site, scope, element);
            host_->end_values(host_->user_data);
            const std::string_view written(text_.data() + start, text_.size() - start);
            if (!value || !is_truthy(*value) ||
                any_word(written,
                         [&](std::string_view word) noexcept { return word == toggle.name; })) {
                continue;
            }
            const bool space = text_.size() != start;
            if ((space && !append(" ")) || !append(toggle.name)) {
                return std::unexpected(Error::out_of_memory);
            }
        }
        return {};
    }

    BindingPlan* plan_;
    const Dom* source_;
    const BindingHost* host_;
    const DiagnosticSink* diagnostics_;
    const DomEdits* edits_;
    // A place in text_.
    struct TextRange {
        std::uint32_t offset;
        std::uint32_t size;
        bool operator==(const TextRange&) const noexcept = default;
    };
    // The class words of one class attribute, for apply_class_edits().
    Array<TextRange> class_words_;
    Array<Node> nodes_;
    Array<Attribute> attributes_;
    Array<char> text_;
    Array<TextFix> fixes_;
    // The last child of each node so far.
    Array<NodeIndex> last_child_;
    Array<NodeIndex> source_of_;
    Array<std::uint32_t> scope_of_;
    Array<std::uint8_t> copy_;
    Array<BindingScope> scopes_;
    Array<Task> tasks_;
    NodeIndex last_top_ = no_node;
    // The tree reached max_bound_nodes in this expansion.
    bool limit_hit_ = false;
    // The state of the evaluation that runs now.
    std::uint32_t site_ = 0;
    std::uint32_t scope_ = 0;
    NodeIndex element_ = no_node;
    LookupInfo info_{.silent = false, .item_name = {}, .model_name = {}};
};

namespace {

// The value of `name` in the item of an item scope: the item itself for its
// name, or a value of it for "item.value".
std::expected<rkui_value, NotFound> find_item_value(const ModelStore& models,
                                                    std::span<const BindingScope> scopes,
                                                    std::uint32_t scope, std::string_view name,
                                                    LookupInfo& info) noexcept {
    const BindingScope& entry = scopes[scope];
    const bool whole = name == entry.item_name;
    const Model* model = models.find(scopes[model_scope_of(scopes, scope)].name);
    const ListValues* list = model == nullptr ? nullptr : model->find_list(entry.name);
    const rkui_value* value =
        list == nullptr
            ? nullptr
            : list->find(entry.item_index,
                         whole ? std::string_view() : name.substr(entry.item_name.size() + 1));
    if (value == nullptr) {
        info.item_name = entry.item_name;
        info.silent = list == nullptr;
        return std::unexpected(NotFound::not_found);
    }
    return *value;
}

// True when `name` is the name of an item, or a value of it.
bool names_item(std::string_view name, std::string_view item_name) noexcept {
    return name == item_name || (name.size() > item_name.size() + 1 &&
                                 name.starts_with(item_name) && name[item_name.size()] == '.');
}

} // namespace

std::expected<rkui_value, NotFound> find_bound_value(const ModelStore& models,
                                                     std::span<const BindingScope> scopes,
                                                     std::uint32_t scope, std::string_view name,
                                                     LookupInfo& info) noexcept {
    info = LookupInfo{.silent = false, .item_name = {}, .model_name = {}};
    // The items of data-for come first, also outside the nearest model.
    for (std::uint32_t level = scope; scopes[level].kind != BindingScope::Kind::root;
         level = scopes[level].parent) {
        if (scopes[level].kind == BindingScope::Kind::item &&
            names_item(name, scopes[level].item_name)) {
            return find_item_value(models, scopes, level, name, info);
        }
    }
    const std::uint32_t level = model_scope_of(scopes, scope);
    const BindingScope& entry = scopes[level];
    const Model* model =
        entry.kind == BindingScope::Kind::model ? models.find(entry.name) : nullptr;
    info.model_name = entry.name;
    const rkui_value* value = model == nullptr ? nullptr : model->find_value(name);
    if (value == nullptr) {
        // With no model, the data-model element or the load reported it.
        info.silent = model == nullptr;
        return std::unexpected(NotFound::not_found);
    }
    return *value;
}

WriteTarget find_write_target(std::span<const BindingScope> scopes, std::uint32_t scope,
                              std::string_view name) noexcept {
    for (std::uint32_t level = scope; scopes[level].kind != BindingScope::Kind::root;
         level = scopes[level].parent) {
        if (scopes[level].kind == BindingScope::Kind::item &&
            names_item(name, scopes[level].item_name)) {
            return WriteTarget{.model = {}, .item = true};
        }
    }
    const BindingScope& entry = scopes[model_scope_of(scopes, scope)];
    return WriteTarget{
        .model = entry.kind == BindingScope::Kind::model ? entry.name : std::string_view(),
        .item = false,
    };
}

void write_evaluation_error(MessageBuilder& message, const EvaluationError& error,
                            const LookupInfo& info) noexcept {
    switch (error.kind) {
    case EvaluationErrorKind::unknown_value:
        if (!info.item_name.empty()) {
            const std::string_view rest = error.name.size() > info.item_name.size()
                                              ? error.name.substr(info.item_name.size() + 1)
                                              : std::string_view();
            message.append("the item '").append(info.item_name);
            if (rest.empty()) {
                message.append("' has no value of its own");
            } else {
                message.append("' has no value '").append(rest).append("'");
            }
        } else if (info.model_name.empty()) {
            message.append("the value '")
                .append(error.name)
                .append("' needs an element with data-model around it");
        } else {
            message.append("the value '")
                .append(error.name)
                .append("' is not bound in the model '")
                .append(info.model_name)
                .append("'");
        }
        return;
    case EvaluationErrorKind::unknown_function:
        message.append("the function '").append(error.name).append("' is not registered");
        return;
    case EvaluationErrorKind::not_a_number:
        message.append("'").append(error.name).append("' compares only numbers");
        return;
    }
}

bool is_binding_attribute(std::string_view name) noexcept {
    const auto starts_with = [name](std::string_view prefix) noexcept {
        return name.size() >= prefix.size() &&
               equals_ignoring_ascii_case(name.substr(0, prefix.size()), prefix);
    };
    return equals_ignoring_ascii_case(name, "data-model") ||
           equals_ignoring_ascii_case(name, "data-if") ||
           equals_ignoring_ascii_case(name, "data-for") ||
           equals_ignoring_ascii_case(name, "data-value") || starts_with(class_prefix) ||
           starts_with(handler_prefix);
}

std::expected<BoundTree, Error> BindingPlan::expand(const Dom& source, const BindingHost& host,
                                                    const DiagnosticSink* diagnostics,
                                                    const DomEdits* edits) noexcept {
    if (diagnostics == nullptr) {
        Expander expander(*this, source, host, nullptr, edits, allocator_);
        return expander.run();
    }
    RepeatFilter filter(*diagnostics, allocator_);
    const DiagnosticSink filtered = filter.sink();
    Expander expander(*this, source, host, &filtered, edits, allocator_);
    return expander.run();
}

} // namespace rakit::ui
