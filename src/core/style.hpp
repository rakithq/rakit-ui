#pragma once

#include "core/diagnostics.hpp"

#include <cstdint>
#include <string_view>

namespace rakit::ui {

// A color with straight (not premultiplied) alpha.
struct Color {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;
    std::uint8_t alpha;
};

// The style values of an element that the library supports now. A value
// that the style does not set has its initial value.
struct Style {
    // In pixels. 0 when the style does not set it: the layout has no auto
    // size yet.
    float width = 0.0F;
    float height = 0.0F;
    Color background_color{.red = 0, .green = 0, .blue = 0, .alpha = 0};
};

// Reads the declarations of a style attribute, such as
// "width: 10px; background-color: #fff". `start` is the place of the first
// character of the value in the file. Reports a warning for each property or
// value that the library does not support, and ignores that declaration, as a
// browser does. When `exact_positions` is false, the text is not the same as
// the source (it had character references), so each warning gives `start`.
Style parse_inline_style(std::string_view declarations, SourcePosition start, bool exact_positions,
                         const DiagnosticSink& diagnostics) noexcept;

} // namespace rakit::ui
