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

TEST_CASE("an empty block with a zero height collapses its margins as in Chrome") {
    CHECK(matches_browser("collapse_zero_height"));
}

TEST_CASE("a max height keeps the bottom margin of the last child inside, as in Chrome") {
    CHECK(matches_browser("collapse_max_height"));
}

TEST_CASE("space-around and space-evenly with negative free space start as in Chrome") {
    CHECK(matches_browser("flex_negative_space"));
}

TEST_CASE("start and end alignments do not flip with wrap-reverse, as in Chrome") {
    CHECK(matches_browser("flex_wrap_reverse_alignment"));
}

TEST_CASE("a flex item keeps the margins of its children inside, as in Chrome") {
    CHECK(matches_browser("flex_item_margins"));
}

TEST_CASE("an auto height wrap container uses its min and max heights for its lines, as in "
          "Chrome") {
    CHECK(matches_browser("flex_wrap_limits"));
}

TEST_CASE("wrap-reverse keeps the margins of items on their own sides, as in Chrome") {
    CHECK(matches_browser("flex_wrap_reverse_margins"));
}

TEST_CASE("last baseline in a column aligns items at the end, as in Chrome") {
    CHECK(matches_browser("flex_column_last_baseline"));
}

TEST_CASE("negative free space in reverse directions starts at the start, as in Chrome") {
    CHECK(matches_browser("flex_negative_space_reverse"));
}

TEST_CASE("a block whose height resolves to zero collapses its margins as in Chrome") {
    CHECK(matches_browser("collapse_zero_height_variants"));
}

TEST_CASE("last baseline in a wrap-reverse column falls back to flex-end, as in Chrome") {
    CHECK(matches_browser("flex_column_last_baseline_wrap"));
}

namespace {

bool matches_browser_text(const char* name) {
    const std::string differences = compare_with_browser(name, rakit::test::text_tolerance);
    if (!differences.empty()) {
        std::fprintf(stderr, "%s.html is not the same as in Chrome:\n%s", name,
                     differences.c_str());
    }
    return differences.empty();
}

} // namespace

TEST_CASE("text in flex containers gives the boxes of Chrome") {
    CHECK(matches_browser_text("text_flex"));
}

TEST_CASE("lines of text give the boxes of Chrome") {
    CHECK(matches_browser_text("text_lines"));
}

TEST_CASE("buttons with the default style give the boxes of Chrome") {
    CHECK(matches_browser("buttons"));
}

namespace {

bool focus_matches_browser(const char* name) {
    const std::string differences = rakit::test::compare_focus_with_browser(name);
    if (!differences.empty()) {
        std::fprintf(stderr, "%s.html does not move the focus as Chrome:\n%s", name,
                     differences.c_str());
    }
    return differences.empty();
}

} // namespace

TEST_CASE("a menu column and a level grid give the boxes of Chrome") {
    CHECK(matches_browser("nav_menu"));
}

TEST_CASE("the focus moves in a menu column and a level grid as in Chrome") {
    CHECK(focus_matches_browser("nav_menu"));
}

TEST_CASE("a grid with shifted rows gives the boxes of Chrome") {
    CHECK(matches_browser("nav_grid"));
}

TEST_CASE("the focus moves in a grid with shifted rows as in Chrome") {
    CHECK(focus_matches_browser("nav_grid"));
}

TEST_CASE("elements with tabindex values give the boxes of Chrome") {
    CHECK(matches_browser("nav_order"));
}

TEST_CASE("next and previous follow the focus order of Chrome") {
    CHECK(focus_matches_browser("nav_order"));
}

TEST_CASE("changes from the DOM functions give the boxes of the same changes in Chrome") {
    CHECK(matches_browser_text("dom_changes"));
}
