#include "core/style.hpp"

#include "core/diagnostics.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rakit::ui {

namespace {

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && is_white_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_white_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

// A length of 0 or more in pixels, such as "10px" or "2.5px", or "0" with no
// unit.
bool parse_length(std::string_view text, float& out) noexcept {
    if (text == "0") {
        out = 0.0F;
        return true;
    }
    if (!text.ends_with("px")) {
        return false;
    }
    text.remove_suffix(2);
    constexpr float digit_base = 10.0F;
    float value = 0.0F;
    float fraction_scale = 0.0F;
    std::size_t digits = 0;
    for (const char character : text) {
        if (character == '.' && fraction_scale == 0.0F) {
            fraction_scale = 1.0F;
            continue;
        }
        if (!is_ascii_digit(character)) {
            return false;
        }
        const auto digit = static_cast<float>(character - '0');
        if (fraction_scale == 0.0F) {
            value = (value * digit_base) + digit;
        } else {
            fraction_scale /= digit_base;
            value += digit * fraction_scale;
        }
        ++digits;
    }
    if (digits == 0) {
        return false;
    }
    out = value;
    return true;
}

bool is_hex_digit(char character) noexcept {
    const char lower = to_ascii_lower(character);
    return is_ascii_digit(character) || (lower >= 'a' && lower <= 'f');
}

std::uint32_t hex_value(char character) noexcept {
    constexpr std::uint32_t value_of_hex_a = 10;
    if (is_ascii_digit(character)) {
        return static_cast<std::uint32_t>(character - '0');
    }
    return static_cast<std::uint32_t>(to_ascii_lower(character) - 'a') + value_of_hex_a;
}

// A color as "transparent" or in hex: #rgb, #rgba, #rrggbb or #rrggbbaa.
bool parse_color(std::string_view text, Color& out) noexcept {
    if (equals_ignoring_ascii_case(text, "transparent")) {
        out = Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
        return true;
    }
    if (!text.starts_with('#')) {
        return false;
    }
    text.remove_prefix(1);
    if (!std::ranges::all_of(text, is_hex_digit)) {
        return false;
    }
    // In the short forms, each digit stands for two equal digits: #f80 is
    // #ff8800. Without an alpha digit, the color is opaque.
    constexpr std::size_t short_rgb = 3;
    constexpr std::size_t short_rgba = 4;
    constexpr std::size_t long_rgb = 6;
    constexpr std::size_t long_rgba = 8;
    const bool short_form = text.size() == short_rgb || text.size() == short_rgba;
    if (!short_form && text.size() != long_rgb && text.size() != long_rgba) {
        return false;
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
        return static_cast<std::uint8_t>(short_form ? hex_value(part[0]) * short_form_factor
                                                    : (hex_value(part[0]) * digit_base) +
                                                          hex_value(part[1]));
    };
    out = Color{
        .red = channel(0),
        .green = channel(1),
        .blue = channel(2),
        .alpha = channel(3),
    };
    return true;
}

} // namespace

Style parse_inline_style(std::string_view declarations, SourcePosition start,
                         const DiagnosticSink& diagnostics) noexcept {
    // Gives the place in the file of an offset in `declarations`. The
    // offsets only go forward, so one cursor reads the text once.
    SourceCursor cursor(declarations, start);
    std::size_t cursor_offset = 0;
    const auto position_at = [&](std::size_t offset) noexcept {
        cursor.advance(offset - cursor_offset);
        cursor_offset = offset;
        return cursor.position();
    };
    const auto offset_of = [&](std::string_view part) noexcept {
        return static_cast<std::size_t>(part.data() - declarations.data());
    };

    Style style;
    std::string_view rest = declarations;
    while (!rest.empty()) {
        const std::size_t end = rest.find(';');
        const std::string_view declaration = rest.substr(0, end);
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
        if (trim(declaration).empty()) {
            continue;
        }
        const std::size_t colon = declaration.find(':');
        const std::string_view name = trim(declaration.substr(0, colon));
        if (colon == std::string_view::npos) {
            diagnostics.report(
                Severity::warning, position_at(offset_of(name)),
                MessageBuilder().append("expected ':' after '").append(name).append("'").view());
            continue;
        }
        const std::string_view value = trim(declaration.substr(colon + 1));
        // Property names are ASCII and do not depend on case.
        bool supported = true;
        std::string_view expected;
        if (equals_ignoring_ascii_case(name, "width") ||
            equals_ignoring_ascii_case(name, "height")) {
            float& length = equals_ignoring_ascii_case(name, "width") ? style.width : style.height;
            expected = "a length of 0 or more in px";
            if (equals_ignoring_ascii_case(value, "auto")) {
                // The layout has no auto size yet, so auto is the initial 0.
                length = 0.0F;
            } else {
                supported = parse_length(value, length);
            }
        } else if (equals_ignoring_ascii_case(name, "background-color")) {
            expected = "#rgb, #rgba, #rrggbb, #rrggbbaa or transparent";
            supported = parse_color(value, style.background_color);
        } else {
            diagnostics.report(Severity::warning, position_at(offset_of(name)),
                               MessageBuilder()
                                   .append("the property '")
                                   .append(name)
                                   .append("' is not supported")
                                   .view());
            continue;
        }
        if (!supported) {
            diagnostics.report(Severity::warning, position_at(offset_of(value)),
                               MessageBuilder()
                                   .append("the value '")
                                   .append(value)
                                   .append("' of '")
                                   .append(name)
                                   .append("' is not supported: use ")
                                   .append(expected)
                                   .view());
        }
    }
    return style;
}

} // namespace rakit::ui
