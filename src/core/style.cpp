#include "core/style.hpp"

#include "core/diagnostics.hpp"
#include "core/source_cursor.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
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

// The largest length in pixels. Each integer up to it has an exact float, and
// a sum of a few such lengths stays finite.
constexpr float max_length = 16777216.0F;

// Why a value is not used.
enum class ValueResult : std::uint8_t {
    invalid,
    too_large,
};

// A length of 0 or more in pixels, such as "10px" or "2.5px", or "0" with no
// unit.
std::expected<float, ValueResult> parse_length(std::string_view text) noexcept {
    if (text == "0") {
        return 0.0F;
    }
    // CSS units do not depend on case.
    constexpr std::string_view unit = "px";
    if (text.size() < unit.size() ||
        !equals_ignoring_ascii_case(text.substr(text.size() - unit.size()), unit)) {
        return std::unexpected(ValueResult::invalid);
    }
    text.remove_suffix(unit.size());
    // Read in double, so that a value just above max_length does not round
    // down to it.
    constexpr double digit_base = 10.0;
    double value = 0.0;
    double fraction_scale = 0.0;
    std::size_t digits = 0;
    for (const char character : text) {
        if (character == '.' && fraction_scale == 0.0) {
            fraction_scale = 1.0;
            continue;
        }
        if (!is_ascii_digit(character)) {
            return std::unexpected(ValueResult::invalid);
        }
        const auto digit = static_cast<double>(character - '0');
        if (fraction_scale == 0.0) {
            value = (value * digit_base) + digit;
        } else {
            fraction_scale /= digit_base;
            value += digit * fraction_scale;
        }
        ++digits;
    }
    if (digits == 0) {
        return std::unexpected(ValueResult::invalid);
    }
    // value <= max_length is false for an infinite value too.
    if (!(value <= static_cast<double>(max_length))) {
        return std::unexpected(ValueResult::too_large);
    }
    return static_cast<float>(value);
}

// A width or a height: a length, or auto.
std::expected<float, ValueResult> parse_size(std::string_view text) noexcept {
    if (equals_ignoring_ascii_case(text, "auto")) {
        // The layout has no auto size yet, so auto is the initial 0.
        return 0.0F;
    }
    return parse_length(text);
}

// A color as "transparent" or in hex: #rgb, #rgba, #rrggbb or #rrggbbaa.
std::expected<Color, ValueResult> parse_color(std::string_view text) noexcept {
    if (equals_ignoring_ascii_case(text, "transparent")) {
        return Color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
    }
    if (!text.starts_with('#')) {
        return std::unexpected(ValueResult::invalid);
    }
    text.remove_prefix(1);
    if (!std::ranges::all_of(text, is_hex_digit)) {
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

// The result of one declaration.
struct DeclarationResult {
    bool known_property;
    // Empty when the style uses the value.
    std::expected<void, ValueResult> value;
    // What a valid value looks like, for the warning.
    std::string_view expected;
};

// Sets the property `name` of `style` to `value`. Property names are ASCII and
// do not depend on case.
DeclarationResult apply_declaration(std::string_view name, std::string_view value,
                                    Style& style) noexcept {
    if (equals_ignoring_ascii_case(name, "width") || equals_ignoring_ascii_case(name, "height")) {
        const std::expected<float, ValueResult> size = parse_size(value);
        if (size) {
            (equals_ignoring_ascii_case(name, "width") ? style.width : style.height) = *size;
        }
        return DeclarationResult{
            .known_property = true,
            .value = size ? std::expected<void, ValueResult>()
                          : std::expected<void, ValueResult>(std::unexpect, size.error()),
            .expected = "a length of 0 or more in px",
        };
    }
    if (equals_ignoring_ascii_case(name, "background-color")) {
        const std::expected<Color, ValueResult> color = parse_color(value);
        if (color) {
            style.background_color = *color;
        }
        return DeclarationResult{
            .known_property = true,
            .value = color ? std::expected<void, ValueResult>()
                           : std::expected<void, ValueResult>(std::unexpect, color.error()),
            .expected = "#rgb, #rgba, #rrggbb, #rrggbbaa or transparent",
        };
    }
    return DeclarationResult{
        .known_property = false,
        .value = {},
        .expected = {},
    };
}

} // namespace

Style parse_inline_style(std::string_view declarations, SourcePosition start, bool exact_positions,
                         const DiagnosticSink& diagnostics) noexcept {
    // Gives the place in the file of an offset in `declarations`. The
    // offsets only go forward, so one cursor reads the text once.
    SourceCursor cursor(declarations, start);
    std::size_t cursor_offset = 0;
    const auto position_at = [&](std::size_t offset) noexcept {
        if (!exact_positions) {
            return start;
        }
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
        if (name.empty()) {
            diagnostics.report(Severity::warning, position_at(offset_of(declaration.substr(colon))),
                               "expected a property name before ':'");
            continue;
        }
        const std::string_view value = trim(declaration.substr(colon + 1));
        const DeclarationResult applied = apply_declaration(name, value, style);
        if (!applied.known_property) {
            diagnostics.report(Severity::warning, position_at(offset_of(name)),
                               MessageBuilder()
                                   .append("the property '")
                                   .append(name)
                                   .append("' is not supported")
                                   .view());
            continue;
        }
        if (!applied.value) {
            MessageBuilder message;
            message.append("the value '").append(value).append("' of '").append(name);
            if (applied.value.error() == ValueResult::too_large) {
                message.append("' is too large: the largest length is 16777216px");
            } else {
                message.append("' is not supported: use ").append(applied.expected);
            }
            diagnostics.report(Severity::warning, position_at(offset_of(value)), message.view());
        }
    }
    return style;
}

} // namespace rakit::ui
