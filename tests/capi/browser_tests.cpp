// Compares the boxes of the library with boxes that headless Chrome recorded
// for the fixtures in tests/browser.
#include "browser_boxes.hpp"
#include "rakit_test.hpp"

#include <cstdio>
#include <string>

using rakit::test::compare_with_browser;

namespace {

bool matches_browser(const char* name) {
    const std::string differences = compare_with_browser(name);
    if (!differences.empty()) {
        std::fprintf(stderr, "%s.html is not the same as in Chrome:\n%s", name,
                     differences.c_str());
    }
    return differences.empty();
}

} // namespace

TEST_CASE("block flow gives the boxes of Chrome") {
    CHECK(matches_browser("block_flow"));
}

TEST_CASE("margin collapse gives the boxes of Chrome") {
    CHECK(matches_browser("margin_collapse"));
}

TEST_CASE("flex rows give the boxes of Chrome") {
    CHECK(matches_browser("flex_row"));
}

TEST_CASE("wrapped flex lines give the boxes of Chrome") {
    CHECK(matches_browser("flex_wrap"));
}

TEST_CASE("flex columns give the boxes of Chrome") {
    CHECK(matches_browser("flex_column"));
}

TEST_CASE("flex edge cases give the boxes of Chrome") {
    CHECK(matches_browser("flex_edges"));
}

TEST_CASE("media queries give the boxes of Chrome") {
    CHECK(matches_browser("media"));
}
