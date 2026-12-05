#include "core/style.hpp"

#include "core/css_tokenizer.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

namespace rakit::ui {
namespace {

struct PropertyInfo {
    std::string_view name;
    Property property;
};

constexpr std::array<PropertyInfo, property_count> properties = {
    PropertyInfo{.name = "width", .property = Property::width},
    PropertyInfo{.name = "height", .property = Property::height},
    PropertyInfo{.name = "background-color", .property = Property::background_color},
    PropertyInfo{.name = "-rk-nav-up", .property = Property::rk_nav_up},
    PropertyInfo{.name = "-rk-nav-down", .property = Property::rk_nav_down},
    PropertyInfo{.name = "-rk-nav-left", .property = Property::rk_nav_left},
    PropertyInfo{.name = "-rk-nav-right", .property = Property::rk_nav_right},
};

// A length of 0 or more in pixels, such as "10px" or "2.5px", or "0" with no
// unit.
std::expected<float, ValueResult> parse_length(const Token& token) noexcept {
    if (token.type == TokenType::number && token.number == 0.0) {
        return 0.0F;
    }
    // CSS units do not depend on case.
    if (token.type != TokenType::dimension || !equals_ignoring_ascii_case(token.value, "px") ||
        !(token.number >= 0.0)) {
        return std::unexpected(ValueResult::invalid);
    }
    // value <= max_length is false for an infinite value too. The value is
    // a double, so that a value just above max_length does not round down
    // to it.
    if (!(token.number <= static_cast<double>(max_length))) {
        return std::unexpected(ValueResult::too_large);
    }
    return static_cast<float>(token.number);
}

std::expected<Size, ValueResult> parse_size(const Token& token) noexcept {
    if (token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, "auto")) {
        return Size{.pixels = 0.0F, .is_auto = true};
    }
    const std::expected<float, ValueResult> length = parse_length(token);
    if (!length) {
        return std::unexpected(length.error());
    }
    return Size{.pixels = *length, .is_auto = false};
}

// A color as "transparent" or in hex: #rgb, #rgba, #rrggbb or #rrggbbaa.
std::expected<Color, ValueResult> parse_color(const Token& token) noexcept {
    if (token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, "transparent")) {
        return Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    }
    const std::string_view text = token.value;
    if (token.type != TokenType::hash || !std::ranges::all_of(text, is_hex_digit)) {
        return std::unexpected(ValueResult::invalid);
    }
    // In the short forms, each digit stands for two equal digits: #f80 is
    // #ff8800. Without an alpha digit, the color is opaque.
    constexpr std::size_t short_rgb = 3;
    constexpr std::size_t short_rgba = 4;
    constexpr std::size_t long_rgb = 6;
    constexpr std::size_t long_rgba = 8;
    const bool short_form = text.size() == short_rgb || text.size() == short_rgba;
    if (!short_form && text.size() != long_rgb && text.size() != long_rgba) {
        return std::unexpected(ValueResult::invalid);
    }
    constexpr std::uint32_t short_form_factor = 0x11;
    constexpr std::uint32_t digit_base = 16;
    constexpr std::uint8_t opaque = 0xFF;
    const std::size_t digits = short_form ? 1 : 2;
    const auto channel = [&](std::size_t number) noexcept {
        const std::string_view part = text.substr(std::min(number * digits, text.size()), digits);
        if (part.empty()) {
            return opaque;
        }
        return static_cast<std::uint8_t>(short_form ? hex_digit_value(part[0]) * short_form_factor
                                                    : (hex_digit_value(part[0]) * digit_base) +
                                                          hex_digit_value(part[1]));
    };
    return Color{
        .red = channel(0),
        .green = channel(1),
        .blue = channel(2),
        .alpha = channel(3),
    };
}

// The target of a -rk-nav-* property: auto (an empty id) or an id selector.
std::expected<std::string_view, ValueResult> parse_nav_target(const Token& token) noexcept {
    if (token.type == TokenType::ident && equals_ignoring_ascii_case(token.value, "auto")) {
        return std::string_view();
    }
    if (token.type == TokenType::hash && token.hash_is_id) {
        return token.value;
    }
    return std::unexpected(ValueResult::invalid);
}

template <class T>
std::expected<void, ValueResult> use_value(const std::expected<T, ValueResult>& parsed,
                                           T& target) noexcept {
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    target = *parsed;
    return {};
}

} // namespace

std::expected<Property, ValueResult> find_property(std::string_view name) noexcept {
    for (const PropertyInfo& info : properties) {
        if (equals_ignoring_ascii_case(name, info.name)) {
            return info.property;
        }
    }
    return std::unexpected(ValueResult::unknown_property);
}

std::string_view expected_value(Property property) noexcept {
    switch (property) {
    case Property::width:
    case Property::height:
        return "a length of 0 or more in px";
    case Property::background_color:
        return "#rgb, #rgba, #rrggbb, #rrggbbaa or transparent";
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return "auto or an id such as #start";
    }
    return {};
}

std::expected<void, ValueResult> apply_value(Property property, std::span<const Token> value,
                                             Style& style) noexcept {
    // Each property that the library supports now has a value of one token.
    if (value.size() != 1) {
        return std::unexpected(ValueResult::invalid);
    }
    const Token& token = value[0];
    switch (property) {
    case Property::width:
        return use_value(parse_size(token), style.width);
    case Property::height:
        return use_value(parse_size(token), style.height);
    case Property::background_color:
        return use_value(parse_color(token), style.background_color);
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        return use_value(parse_nav_target(token), nav_target(style, property));
    }
    return std::unexpected(ValueResult::invalid);
}

void copy_value(Property property, const Style& from, Style& target) noexcept {
    switch (property) {
    case Property::width:
        target.width = from.width;
        return;
    case Property::height:
        target.height = from.height;
        return;
    case Property::background_color:
        target.background_color = from.background_color;
        return;
    case Property::rk_nav_up:
    case Property::rk_nav_down:
    case Property::rk_nav_left:
    case Property::rk_nav_right:
        nav_target(target, property) = nav_target(from, property);
        return;
    }
}

} // namespace rakit::ui
