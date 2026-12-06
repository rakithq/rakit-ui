#pragma once

#include "core/style.hpp"

#include <cstddef>

namespace rakit::ui {

class Font;

// The most font faces of a document. A text glyph keeps the index of its
// face in 16 bits; a document needs far fewer.
constexpr std::size_t max_font_faces = 1024;

// A font face of a document: an @font-face rule with its font. The context
// owns the font; the name of the family is in the text of a style sheet of
// the document.
struct FontFace {
    FontFamily family{};
    float min_weight = normal_font_weight;
    float max_weight = normal_font_weight;
    FontStyle style = FontStyle::normal;
    Font* font = nullptr;
};

} // namespace rakit::ui
