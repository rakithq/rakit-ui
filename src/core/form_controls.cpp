#include "core/form_controls.hpp"

#include "core/decimal.hpp"
#include "core/dom.hpp"
#include "core/error.hpp"
#include "core/inline_content.hpp"
#include "core/math.hpp"
#include "core/pixels.hpp"
#include "core/source_cursor.hpp"
#include "core/style.hpp"
#include "rakit_ui.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <string_view>

namespace rakit::ui {
namespace {

// Which of the HTML rules for an input apply to its type.
struct InputRules {
    bool can_be_required = false;
    // The player types its value, so it can have the readonly attribute.
    bool can_be_read_only = false;
    bool can_have_placeholder = false;
    bool can_be_valid = false;
};

struct InputTypeRules {
    std::string_view type;
    InputRules rules;
};

constexpr InputRules date_rules{
    .can_be_required = true,
    .can_be_read_only = true,
    .can_be_valid = true,
};

constexpr std::array input_types = {
    InputTypeRules{.type = "hidden", .rules = {}},
    InputTypeRules{.type = "button", .rules = {}},
    InputTypeRules{.type = "reset", .rules = {}},
    InputTypeRules{.type = "submit", .rules = {.can_be_valid = true}},
    InputTypeRules{.type = "image", .rules = {.can_be_valid = true}},
    InputTypeRules{.type = "range", .rules = {.can_be_valid = true}},
    InputTypeRules{.type = "color", .rules = {.can_be_valid = true}},
    InputTypeRules{.type = "checkbox", .rules = {.can_be_required = true, .can_be_valid = true}},
    InputTypeRules{.type = "radio", .rules = {.can_be_required = true}},
    InputTypeRules{.type = "file", .rules = {.can_be_required = true}},
    InputTypeRules{.type = "date", .rules = date_rules},
    InputTypeRules{.type = "month", .rules = date_rules},
    InputTypeRules{.type = "week", .rules = date_rules},
    InputTypeRules{.type = "time", .rules = date_rules},
    InputTypeRules{.type = "datetime-local", .rules = date_rules},
};

// The rules of a node: all false when it is not an input. An input with no
// type, or with a type that is not in the list, has the rules of a text
// input.
InputRules input_rules(const Dom& dom, const Node& node) noexcept {
    if (node.kind != NodeKind::element || node.name_or_text != "input") {
        return InputRules{};
    }
    if (const Attribute* type = dom.find_attribute(node, "type"); type != nullptr) {
        for (const InputTypeRules& known : input_types) {
            if (equals_ignoring_ascii_case(type->value, known.type)) {
                return known.rules;
            }
        }
    }
    return InputRules{
        .can_be_required = true,
        .can_be_read_only = true,
        .can_have_placeholder = true,
        .can_be_valid = true,
    };
}

} // namespace

ControlType control_type(const Dom& dom, const Node& node) noexcept {
    if (node.kind != NodeKind::element || node.name_or_text != "input") {
        return ControlType::none;
    }
    const Attribute* type = dom.find_attribute(node, "type");
    if (type != nullptr && equals_ignoring_ascii_case(type->value, "checkbox")) {
        return ControlType::checkbox;
    }
    if (type != nullptr && equals_ignoring_ascii_case(type->value, "range")) {
        return ControlType::range;
    }
    return ControlType::text;
}

bool is_password_text(const Dom& dom, const Node& node) noexcept {
    if (node.kind != NodeKind::text || node.parent == no_node) {
        return false;
    }
    const Node& parent = dom.nodes()[node.parent];
    if (parent.name_or_text != "input") {
        return false;
    }
    const Attribute* type = dom.find_attribute(parent, "type");
    return type != nullptr && equals_ignoring_ascii_case(type->value, "password");
}

bool is_required(const Dom& dom, const Node& node) noexcept {
    return input_rules(dom, node).can_be_required &&
           dom.find_attribute(node, "required") != nullptr;
}

bool takes_typed_text(const Dom& dom, const Node& node) noexcept {
    return input_rules(dom, node).can_be_read_only;
}

bool is_read_write(const Dom& dom, const Node& node) noexcept {
    return takes_typed_text(dom, node) && dom.find_attribute(node, "readonly") == nullptr &&
           !dom.is_disabled(node);
}

bool has_placeholder(const Dom& dom, const Node& node) noexcept {
    return input_rules(dom, node).can_have_placeholder &&
           dom.find_attribute(node, "placeholder") != nullptr;
}

bool has_validity(const Dom& dom, const Node& node) noexcept {
    if (dom.is_disabled(node)) {
        return false;
    }
    if (node.kind == NodeKind::element && node.name_or_text == "button") {
        // A button with no type, or with an unknown one, is a submit button.
        const Attribute* type = dom.find_attribute(node, "type");
        return type == nullptr || (!equals_ignoring_ascii_case(type->value, "button") &&
                                   !equals_ignoring_ascii_case(type->value, "reset"));
    }
    return input_rules(dom, node).can_be_valid && dom.find_attribute(node, "readonly") == nullptr;
}

std::expected<double, NotNumber> parse_html_number(std::string_view text) noexcept {
    std::size_t index = 0;
    const bool negative = !text.empty() && text[0] == '-';
    if (negative) {
        ++index;
    }
    const std::size_t start = index;
    const auto digits = [&] noexcept {
        const std::size_t first = index;
        while (index < text.size() && is_ascii_digit(text[index])) {
            ++index;
        }
        return index - first;
    };
    const std::size_t whole = digits();
    if (index < text.size() && text[index] == '.') {
        ++index;
        if (digits() == 0) {
            return std::unexpected(NotNumber::not_valid);
        }
    } else if (whole == 0) {
        return std::unexpected(NotNumber::not_valid);
    }
    if (index < text.size() && (text[index] == 'e' || text[index] == 'E')) {
        ++index;
        if (index < text.size() && (text[index] == '-' || text[index] == '+')) {
            ++index;
        }
        if (digits() == 0) {
            return std::unexpected(NotNumber::not_valid);
        }
    }
    if (index != text.size()) {
        return std::unexpected(NotNumber::not_valid);
    }
    const double value = decimal_to_double(text.substr(start));
    if (value > std::numeric_limits<double>::max()) {
        return std::unexpected(NotNumber::not_valid);
    }
    return negative ? -value : value;
}

namespace {

// The number of digits after the point in the shortest text of `value`,
// or -1 for a text with an exponent.
int decimal_places(double value) noexcept {
    std::array<char, max_number_text> text{};
    const std::string_view written(text.data(), double_to_text(value, text));
    if (written.contains('e')) {
        return -1;
    }
    const std::size_t point = written.find('.');
    return point == std::string_view::npos ? 0 : static_cast<int>(written.size() - point - 1);
}

// `value` rounded to `places` digits after the point, so that steps such as
// 0.1 give the decimal values, as the decimal arithmetic of a browser does.
// With places below 0 or above 15, the value stays.
double round_to_places(double value, int places) noexcept {
    constexpr int max_places = 15;
    if (places < 0 || places > max_places) {
        return value;
    }
    constexpr double ten = 10.0;
    constexpr double half = 0.5;
    double scale = 1.0;
    for (int place = 0; place < places; ++place) {
        scale *= ten;
    }
    // A large value has no fraction to round, and its scaled value can be
    // too large for a double.
    constexpr double no_fraction = 4503599627370496.0;
    const double scaled = value * scale;
    const bool small = scaled > -no_fraction && scaled < no_fraction;
    return small ? floor_of(scaled + half) / scale : value;
}

// The number of an attribute, or `fallback`.
double attribute_number(const Dom& dom, const Node& node, std::string_view name,
                        double fallback) noexcept {
    const Attribute* attribute = dom.find_attribute(node, name);
    if (attribute == nullptr) {
        return fallback;
    }
    return parse_html_number(attribute->value).value_or(fallback);
}

} // namespace

IntrinsicSize control_intrinsic_size(const Dom& dom, const Node& node, const Style& style,
                                     const FontBoxMetrics& metrics) noexcept {
    constexpr float checkbox_size = 13.0F;
    constexpr float range_width = 129.0F;
    constexpr float range_height = 16.0F;
    constexpr double default_size = 20.0;
    switch (control_type(dom, node)) {
    case ControlType::checkbox:
        return IntrinsicSize{
            .width = checkbox_size,
            .height = checkbox_size,
            .baseline = checkbox_size,
        };
    case ControlType::range:
        return IntrinsicSize{
            .width = range_width,
            .height = range_height,
            .baseline = range_height,
        };
    case ControlType::text: {
        double size = attribute_number(dom, node, "size", default_size);
        if (!(size >= 1.0)) {
            size = default_size;
        }
        const float width = (metrics.character_width * static_cast<float>(size)) +
                            (metrics.max_character_width > 0.0F
                                 ? metrics.max_character_width - metrics.character_width
                                 : 0.0F);
        const float font_height = metrics.ascent + metrics.descent;
        const float height = style.line_height.type == LineHeightType::normal
                                 ? font_height + metrics.line_gap
                                 : line_height_pixels(style);
        constexpr float half = 0.5F;
        const float half_leading = nearest_pixels((height - font_height) * half);
        return IntrinsicSize{
            .width = width,
            .height = height,
            .baseline = half_leading + metrics.ascent,
        };
    }
    case ControlType::none:
        break;
    }
    return IntrinsicSize{};
}

RangeRules RangeRules::of(const Dom& dom, const Node& node) noexcept {
    constexpr double default_max = 100.0;
    RangeRules rules{
        .min = attribute_number(dom, node, "min", 0.0),
        .max = attribute_number(dom, node, "max", default_max),
        .step = 1.0,
    };
    rules.max = std::max(rules.max, rules.min);
    if (const Attribute* step = dom.find_attribute(node, "step"); step != nullptr) {
        if (equals_ignoring_ascii_case(step->value, "any")) {
            rules.step = 0.0;
        } else if (const std::expected<double, NotNumber> number = parse_html_number(step->value);
                   number && *number > 0.0) {
            rules.step = *number;
        }
    }
    return rules;
}

double RangeRules::sanitize(double value) const noexcept {
    const double clamped = std::clamp(value, min, max);
    if (step <= 0.0) {
        return clamped;
    }
    // Round half up to the nearest step from min, then step down when the
    // step is above max.
    const double steps = floor_of(((clamped - min) / step) + 0.5);
    double stepped = min + (steps * step);
    if (stepped > max) {
        stepped -= step;
    }
    return round_to_places(stepped, std::max(decimal_places(step), decimal_places(min)));
}

double RangeRules::default_value(const Dom& dom, const Node& node) const noexcept {
    constexpr double half = 0.5;
    return sanitize(attribute_number(dom, node, "value", min + ((max - min) * half)));
}

std::uint64_t text_hash(std::string_view text) noexcept {
    constexpr std::uint64_t offset_basis = 0xCBF29CE484222325U;
    constexpr std::uint64_t prime = 0x100000001B3U;
    std::uint64_t hash = offset_basis;
    for (const char character : text) {
        hash = (hash ^ static_cast<unsigned char>(character)) * prime;
    }
    return hash;
}

ControlTexts::~ControlTexts() {
    for (const Entry& entry : slots_.span()) {
        release(entry);
    }
}

void ControlTexts::release(const Entry& entry) const noexcept {
    if (entry.data != nullptr) {
        allocator_.deallocate_array(entry.data, entry.capacity, RKUI_MEMORY_TAG_DOCUMENT);
    }
}

const ControlTexts::Entry* ControlTexts::find(NodeIndex node) const noexcept {
    for (const Entry& entry : slots_.span()) {
        if (entry.node == node) {
            return &entry;
        }
    }
    return nullptr;
}

std::expected<void, Error> ControlTexts::set(NodeIndex node, std::string_view text,
                                             bool pending) noexcept {
    Entry* found = nullptr;
    for (Entry& entry : slots_.span()) {
        if (entry.node == node) {
            found = &entry;
        }
    }
    const bool is_new = found == nullptr;
    if (is_new) {
        if (const std::expected<void, Error> added = slots_.push_back(Entry{
                .node = node,
                .data = nullptr,
                .size = 0,
                .capacity = 0,
                .pending = pending,
            });
            !added) {
            return added;
        }
        found = &slots_[slots_.size() - 1];
    }
    if (text.size() > found->capacity) {
        // Room to grow, so that each typed character needs no new memory.
        const std::size_t capacity = text.size() * 2;
        const std::expected<char*, Error> data =
            allocator_.allocate_array<char>(capacity, RKUI_MEMORY_TAG_DOCUMENT);
        if (!data) {
            // A new entry is the last one: it goes again.
            if (is_new) {
                slots_.truncate(slots_.size() - 1);
            }
            return std::unexpected(data.error());
        }
        release(*found);
        found->data = *data;
        found->capacity = static_cast<std::uint32_t>(capacity);
    }
    text.copy(found->data, text.size());
    found->size = static_cast<std::uint32_t>(text.size());
    found->pending = pending;
    return {};
}

bool ControlTexts::end_pending() noexcept {
    bool any = false;
    for (std::size_t index = slots_.size(); index-- > 0;) {
        if (slots_[index].pending) {
            remove(index);
            any = true;
        }
    }
    return any;
}

void ControlTexts::remove(std::size_t index) noexcept {
    release(slots_[index]);
    slots_[index] = slots_[slots_.size() - 1];
    slots_.truncate(slots_.size() - 1);
}

} // namespace rakit::ui
