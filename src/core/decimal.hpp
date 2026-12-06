#pragma once

#include <string_view>

namespace rakit::ui {

// The nearest double to a decimal number, with round half to even, as
// JavaScript gives it. `text` is digits with an optional '.' between or
// before them, then an optional exponent: 'e' or 'E', a sign and digits. It
// has no sign of its own. A number too large for a double gives infinity,
// and one too small gives 0.
double decimal_to_double(std::string_view text) noexcept;

} // namespace rakit::ui
