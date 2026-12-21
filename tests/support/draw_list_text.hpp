// The draw list as readable text, for golden files.
#pragma once

#include "rakit_ui.h"

#include <string>
#include <string_view>

namespace rakit::test {

// Writes each vertex, index and command of `draw_list` on its own line.
std::string draw_list_text(const rkui_draw_list& draw_list);

// Compares `actual` with the golden file tests/golden/<name>.txt (see the
// matches_golden of golden.hpp).
bool matches_golden(std::string_view name, const std::string& actual);

} // namespace rakit::test
