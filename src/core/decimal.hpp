#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace rakit::ui {

// The nearest double to a decimal number, with round half to even, as
// JavaScript gives it. `text` is digits with an optional '.' between or
// before them, then an optional exponent: 'e' or 'E', a sign and digits. It
// has no sign of its own. A number too large for a double gives infinity,
// and one too small gives 0.
double decimal_to_double(std::string_view text) noexcept;

// The room that double_to_text needs.
constexpr std::size_t max_number_text = 32;

// Writes a double as JavaScript writes a number as text: the shortest
// decimal that gives the same double back, in plain form ("0.5", "100") when
// the point is from -6 to 21 places, else with an exponent ("1e+21").
// NaN gives "NaN" and infinity "Infinity". Gives the length of the text.
std::size_t double_to_text(double value, std::span<char, max_number_text> out) noexcept;

// The double of the shortest decimal that gives `value` back as a float, so
// that a float 0.1 shows as "0.1" and is equal to 0.1 in an expression.
double shortest_float_value(float value) noexcept;

} // namespace rakit::ui
