// Compares the boxes of the library with boxes that headless Chrome recorded
// for the same HTML and CSS (scripts/record-browser-boxes.sh).
#pragma once

#include <string>
#include <string_view>

namespace rakit::test {

// The largest difference in px between a box of the library and the box of
// Chrome. Chrome rounds layout sizes to 1/64 px.
constexpr float browser_tolerance = 0.05F;

// Loads the fixture tests/browser/<name>.html with the style sheets of that
// folder, sets the viewport of <name>.boxes.txt, runs one update and compares
// the border box of each element in that file. Gives an empty text when all
// boxes match, else one line for each difference.
std::string compare_with_browser(std::string_view name);

} // namespace rakit::test
