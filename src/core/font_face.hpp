#pragma once

#include "core/style.hpp"

namespace rakit::ui {

class Font;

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
