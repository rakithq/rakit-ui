// The draw list as readable text, for golden files.
#pragma once

#include "rakit_ui.h"

#include <string>
#include <string_view>

namespace rakit::test {

// Writes each vertex, index and command of `draw_list` on its own line.
std::string draw_list_text(const rkui_draw_list& draw_list);

// Compares `actual` with the golden file tests/golden/<name>.txt. On a
// difference, prints both and writes `actual` to <name>.actual.txt in the
// working directory, so that a person can check it and copy it over the
// golden file. Gives true when they are equal.
bool matches_golden(std::string_view name, const std::string& actual);

} // namespace rakit::test
