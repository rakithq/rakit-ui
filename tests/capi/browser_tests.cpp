// Compares the boxes of the library with boxes that headless Chrome recorded
// for the fixtures in tests/browser.
#include "browser_boxes.hpp"
#include "input_fixture.hpp"
#include "query.hpp"
#include "rakit_test.hpp"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <sstream>
#include <string>
#include <string_view>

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

// The largest mean and the largest single difference of the image of an
// element of a shape fixture, from 0 to 255.
struct ImageLimit {
    const char* name = "";
    double mean = 0.0;
    int worst = 0;
    // False when the element has a transform or text: at pixel ratios that
    // are not whole numbers, Chrome lays out text and snaps the content of a
    // transformed box from the origin of its layer (ADR 0015), so its edges
    // can be 1 device px from Rakit's. Then only a mean of 4 counts, which
    // still catches a lost shape or a hard edge.
    bool exact_at_part_ratios = true;
    // A pixel ratio at which Chrome lays out or draws the element in its own
    // way, so the image does not count there, or 0.
    float skipped_ratio = 0.0F;
};

// Compares one element of `fixture` with Chrome and checks it against
// `limit`.
void check_image(const char* fixture, const ImageLimit& limit,
                 const rakit::test::ImageOptions& options) {
    if (options.scale == limit.skipped_ratio) {
        return;
    }
    const rakit::test::ImageScore result =
        rakit::test::compare_image_with_browser(fixture, limit.name, options);
    CHECK(result.error.empty());
    std::fprintf(stderr, "%s%s.html @%g %s: mean %.2f, worst %d\n", result.error.c_str(), fixture,
                 static_cast<double>(options.scale), limit.name, result.score, result.worst);
    const bool part_ratio = options.scale != 1.0F && options.scale != 2.0F;
    if (part_ratio && !limit.exact_at_part_ratios) {
        constexpr double part_ratio_mean = 4.0;
        CHECK(result.score <= part_ratio_mean);
        return;
    }
    CHECK(result.score <= limit.mean);
    CHECK(result.worst <= limit.worst);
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

TEST_CASE("small and large text on light and dark gives the boxes of Chrome") {
    CHECK(matches_browser_text("text_sharp"));
}

TEST_CASE("the main menu of the menu sample gives the boxes of Chrome") {
    CHECK(matches_browser_text("menu_main"));
}

TEST_CASE("the settings screen of the menu sample gives the boxes of Chrome") {
    CHECK(matches_browser_text("menu_settings"));
}

namespace {

// The mean absolute difference of the pixels of the library and Chrome in the
// box of an element of text_sharp.html, from 0 to 255, or 255 when the
// fixture does not load.
double image_score(const char* element_id) {
    const rakit::test::ImageScore result =
        rakit::test::compare_image_with_browser("text_sharp", element_id);
    if (!result.error.empty()) {
        std::fprintf(stderr, "text_sharp.html: %s", result.error.c_str());
        return 255.0;
    }
    std::fprintf(stderr, "text_sharp.html %s: %.2f\n", element_id, result.score);
    return result.score;
}

} // namespace

// The scores of develop before coverage glyphs, when each glyph was an SDF
// image at 48 px per em with a 2 px soft edge.
constexpr double sdf_score_dark_14 = 13.01;
constexpr double sdf_score_dark_32 = 7.71;
constexpr double sdf_score_light_14 = 10.25;
constexpr double sdf_score_light_32 = 5.98;

TEST_CASE("14 px text is at most half as far from the pixels of Chrome as SDF glyphs were") {
#ifdef RAKIT_UI_TEST_HINTING
    CHECK(image_score("dark-14") <= sdf_score_dark_14 / 2.0);
    CHECK(image_score("light-14") <= sdf_score_light_14 / 2.0);
#else
    // stb_truetype gives no hinting, so its glyphs are less like Chrome.
    CHECK(image_score("dark-14") <= sdf_score_dark_14);
    CHECK(image_score("light-14") <= sdf_score_light_14);
#endif
}

TEST_CASE("32 px text is not farther from the pixels of Chrome than SDF glyphs were") {
    CHECK(image_score("dark-32") <= sdf_score_dark_32);
    CHECK(image_score("light-32") <= sdf_score_light_32);
}

TEST_CASE("buttons with the default style give the boxes of Chrome") {
    CHECK(matches_browser("buttons"));
}

TEST_CASE("the content of a button is in the middle of its height, as in Chrome") {
    CHECK(matches_browser_text("button_content"));
}

TEST_CASE("changes of the text and the height of a button move its content as in Chrome") {
    CHECK(matches_browser_text("button_changes"));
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

TEST_CASE("checkboxes, ranges and text inputs give the boxes of Chrome") {
    CHECK(matches_browser("inputs"));
}

TEST_CASE("transitions give the values of Chrome at each time of the updates") {
    const std::string differences = rakit::test::compare_transitions_with_browser("transitions");
    if (!differences.empty()) {
        std::fprintf(stderr, "transitions.html is not the same as in Chrome:\n%s",
                     differences.c_str());
    }
    CHECK(differences.empty());
}

TEST_CASE("transitions of math functions give the values of Chrome") {
    const std::string differences =
        rakit::test::compare_transitions_with_browser("math_transitions");
    if (!differences.empty()) {
        std::fprintf(stderr, "math_transitions.html is not the same as in Chrome:\n%s",
                     differences.c_str());
    }
    CHECK(differences.empty());
}

TEST_CASE("inline-flex boxes on lines of text give the boxes of Chrome") {
    CHECK(matches_browser_text("inline_flex"));
}

TEST_CASE("fit-content, min-content and max-content give the boxes of Chrome") {
    CHECK(matches_browser_text("content_sizes"));
}

TEST_CASE("aspect-ratio on boxes, images and flex items gives the boxes of Chrome") {
    CHECK(matches_browser_text("aspect_ratio"));
}

TEST_CASE("the column and row sizes of a grid give the boxes of Chrome") {
    CHECK(matches_browser_text("grid_tracks"));
}

TEST_CASE("the placement of the items of a grid gives the boxes of Chrome") {
    CHECK(matches_browser_text("grid_placement"));
}

TEST_CASE("auto-fill and auto-fit give the boxes of Chrome") {
    CHECK(matches_browser_text("grid_auto_repeat"));
}

TEST_CASE("the flow of the items in rows or columns, also dense, gives the boxes of Chrome") {
    CHECK(matches_browser_text("grid_flow"));
}

TEST_CASE("the baselines of grid items give the boxes of Chrome") {
    CHECK(matches_browser_text("grid_baselines"));
}

TEST_CASE("inline grids give the boxes of Chrome") {
    CHECK(matches_browser_text("inline_grid"));
}

TEST_CASE("the alignment of grid items, columns and rows gives the boxes of Chrome") {
    CHECK(matches_browser_text("grid_alignment"));
}

TEST_CASE("grid items with other layouts, images, ratios and margins give the boxes of Chrome") {
    CHECK(matches_browser_text("grid_items"));
}

TEST_CASE("logical margins, paddings, borders, insets and sizes give the boxes of Chrome") {
    CHECK(matches_browser("logical_sides"));
}

TEST_CASE("layers, @supports, nested rules and @property give the boxes of Chrome") {
    CHECK(matches_browser("cascade_rules"));
}

TEST_CASE("transitions with logical names give the values of Chrome") {
    const std::string differences =
        rakit::test::compare_transitions_with_browser("logical_transitions");
    if (!differences.empty()) {
        std::fprintf(stderr, "logical_transitions.html is not the same as in Chrome:\n%s",
                     differences.c_str());
    }
    CHECK(differences.empty());
}

TEST_CASE("math functions in sizes, margins, gaps and offsets give the boxes of Chrome") {
    CHECK(matches_browser("math_functions"));
}

TEST_CASE("custom tags with templates and slots give the boxes of the same tree in Chrome") {
    CHECK(matches_browser_text("templates"));
}

TEST_CASE("absolute position boxes give the boxes of Chrome") {
    CHECK(matches_browser("position_absolute"));
}

TEST_CASE("relative position boxes give the boxes of Chrome") {
    CHECK(matches_browser("position_relative"));
}

TEST_CASE("relative position moves text and absolute position takes text out of lines, as in "
          "Chrome") {
    CHECK(matches_browser_text("position_text"));
}

TEST_CASE("overflow boxes hold the margins of their children and shrink as flex items, as in "
          "Chrome") {
    CHECK(matches_browser("overflow_layout"));
}

TEST_CASE("scroll containers give the scroll sizes and offsets of Chrome, and move their "
          "content") {
    CHECK(matches_browser("overflow_scroll"));
}

TEST_CASE("children of round overflow panels give the pixels of Chrome") {
    for (const char* panel : {"round", "ellipse"}) {
        const rakit::test::ImageScore result =
            rakit::test::compare_image_with_browser("round_clip", panel);
        CHECK(result.error.empty());
        std::fprintf(stderr, "round_clip.html %s: %.2f\n", panel, result.score);
        // Chrome draws the round edges with its own antialiasing: the mean
        // difference stays well under one gray step of a hard edge.
        CHECK(result.score <= 1.0);
    }
}

TEST_CASE("boxes with round corners and borders give the pixels of Chrome") {
    for (const char* box : {"plain", "framed", "side"}) {
        const rakit::test::ImageScore result =
            rakit::test::compare_image_with_browser("round_box", box);
        CHECK(result.error.empty());
        std::fprintf(stderr, "round_box.html %s: mean %.2f, worst %d\n", box, result.score,
                     result.worst);
        CHECK(result.score <= 1.0);
    }
    // A border with no width must not color the round edge. The light box
    // is near the white page, so the small antialiasing differences of Chrome
    // give small gray steps there, and a dark edge gives large ones.
    const rakit::test::ImageScore plain =
        rakit::test::compare_image_with_browser("round_box", "plain");
    CHECK(plain.worst <= 12);
}

TEST_CASE("checkboxes and ranges at part pixels are on whole pixels, as in Chrome") {
    const auto score = [](const char* control) {
        const rakit::test::ImageScore result =
            rakit::test::compare_image_with_browser("shape_controls", control, {.margin = 2.0F});
        CHECK(result.error.empty());
        std::fprintf(stderr, "%sshape_controls.html %s: mean %.2f, worst %d\n",
                     result.error.c_str(), control, result.score, result.worst);
        return result;
    };
    // The looks copy Chrome's shapes only to about 0.5 px (ADR 0006), so
    // single pixels differ more than the edges of boxes.
    for (const char* control : {"checked", "empty", "big"}) {
        const rakit::test::ImageScore result = score(control);
        CHECK(result.score <= 2.0);
        CHECK(result.worst <= 48);
    }
    // Chrome's track is about 1 px shorter at each end, and its thumb is
    // about 0.4 px lower.
    for (const char* control : {"slider", "moved_slider"}) {
        CHECK(score(control).score <= 3.0);
    }
}

TEST_CASE("shape edges stay like Chrome's at pixel ratios 1.25, 1.5, 2 and 2.5") {
    // The elliptical edge of "joined" and the corners of "turned" differ
    // more (see the tests at pixel ratio 1). The control looks copy
    // Chrome's at pixel ratio 1 and scale with it, but Chrome draws the
    // radius and the check mark of its looks with other rounding at other
    // ratios.
    constexpr std::array<ImageLimit, 7> boxes = {
        ImageLimit{.name = "scaled", .mean = 0.2, .worst = 4, .exact_at_part_ratios = false},
        ImageLimit{.name = "moved", .mean = 0.2, .worst = 4, .exact_at_part_ratios = false},
        ImageLimit{.name = "turned", .mean = 0.4, .worst = 32, .exact_at_part_ratios = false},
        ImageLimit{.name = "joined", .mean = 1.0, .worst = 80},
        ImageLimit{.name = "mitered", .mean = 0.2, .worst = 8},
        ImageLimit{.name = "half", .mean = 0.2, .worst = 4},
        ImageLimit{.name = "shifted", .mean = 0.2, .worst = 4},
    };
    // At 1.25, Chrome draws its small checkbox look about 2 device px lower
    // and smaller than its box.
    constexpr std::array<ImageLimit, 5> controls = {
        ImageLimit{.name = "checked", .mean = 2.5, .worst = 128, .skipped_ratio = 1.25F},
        ImageLimit{.name = "empty", .mean = 1.0, .worst = 48, .skipped_ratio = 1.25F},
        ImageLimit{.name = "big", .mean = 1.5, .worst = 128},
        ImageLimit{.name = "slider", .mean = 3.0, .worst = 200},
        ImageLimit{.name = "moved_slider", .mean = 3.0, .worst = 200},
    };
    for (const float scale : {1.25F, 1.5F, 2.0F, 2.5F}) {
        for (const ImageLimit& limit : boxes) {
            check_image("shape_edges", limit, {.margin = 6.0F, .scale = scale});
        }
        for (const ImageLimit& limit : controls) {
            check_image("shape_controls", limit, {.margin = 2.0F, .scale = scale});
        }
    }
}

TEST_CASE("stretched, see-through, thin, clipping and half-moved boxes have the edges of "
          "Chrome at each pixel ratio") {
    constexpr std::array<ImageLimit, 11> boxes = {
        ImageLimit{.name = "half_moved", .mean = 0.2, .worst = 4},
        ImageLimit{.name = "stretched", .mean = 0.5, .worst = 32, .exact_at_part_ratios = false},
        ImageLimit{.name = "glass", .mean = 0.2, .worst = 4},
        ImageLimit{.name = "faded", .mean = 0.3, .worst = 12},
        ImageLimit{.name = "thin", .mean = 0.5, .worst = 8},
        ImageLimit{.name = "clipper", .mean = 0.2, .worst = 8},
        // The page shows a thin dark line where the background and the
        // clipped child share the soft edge of a round clip: Chrome masks
        // both together (ADR 0015).
        ImageLimit{.name = "round_clipper", .mean = 1.2, .worst = 80},
        ImageLimit{
            .name = "scaled_clipper",
            .mean = 0.4,
            .worst = 16,
            .exact_at_part_ratios = false,
        },
        ImageLimit{.name = "moved_clipper", .mean = 0.2, .worst = 8, .exact_at_part_ratios = false},
        // Chrome draws a box under a small scale as a layer that it scales
        // with filtering, so its soft edge is wider than one device px.
        ImageLimit{.name = "tiny", .mean = 0.5, .worst = 96, .exact_at_part_ratios = false},
        // At 1.25, Chrome lays out the text of the inline box narrower.
        ImageLimit{
            .name = "inline_box",
            .mean = 0.2,
            .worst = 8,
            .exact_at_part_ratios = false,
            .skipped_ratio = 1.25F,
        },
    };
    for (const float scale : {1.0F, 1.25F, 1.5F, 2.0F, 2.5F}) {
        for (const ImageLimit& limit : boxes) {
            check_image("shape_details", limit, {.margin = 4.0F, .scale = scale});
        }
    }
    // The clips and scissors of the draw list scale with the pixel ratio.
    for (const char* panel : {"round", "ellipse"}) {
        check_image("round_clip", ImageLimit{.name = panel, .mean = 0.5, .worst = 255},
                    {.scale = 1.5F});
    }
}

TEST_CASE("an overflow clip in a transformed overflow clip stops at the outer clip, as in "
          "Chrome") {
    // When the inner clip is not inside the outer one, the inner one is
    // the shape clip, and the outer one cuts only with a hard scissor inside
    // its soft edge (ADR 0015).
    constexpr std::array<ImageLimit, 4> boxes = {
        ImageLimit{.name = "nested_scaled", .mean = 0.6, .worst = 24},
        ImageLimit{.name = "nested_moved", .mean = 0.2, .worst = 4},
        ImageLimit{.name = "nested_plain", .mean = 0.2, .worst = 8},
        ImageLimit{.name = "nested_offset", .mean = 4.0, .worst = 160},
    };
    for (const float scale : {1.0F, 1.5F, 2.5F}) {
        for (const ImageLimit& limit : boxes) {
            check_image("shape_nested", limit, {.margin = 4.0F, .scale = scale});
        }
    }
}

TEST_CASE("the colors of two border sides blend at their join, as in Chrome") {
    const rakit::test::ImageScore mitered =
        rakit::test::compare_image_with_browser("shape_edges", "mitered");
    CHECK(mitered.error.empty());
    std::fprintf(stderr, "%sshape_edges.html mitered: mean %.2f, worst %d\n", mitered.error.c_str(),
                 mitered.score, mitered.worst);
    CHECK(mitered.score <= 0.2);
    CHECK(mitered.worst <= 12);
    // Chrome draws an elliptical edge about 0.25 px inside the exact
    // ellipse, so the round edge differs more than the joins.
    const rakit::test::ImageScore joined =
        rakit::test::compare_image_with_browser("shape_edges", "joined");
    CHECK(joined.error.empty());
    std::fprintf(stderr, "%sshape_edges.html joined: mean %.2f, worst %d\n", joined.error.c_str(),
                 joined.score, joined.worst);
    CHECK(joined.score <= 1.0);
    CHECK(joined.worst <= 64);
}

TEST_CASE("box edges at part pixels move to whole pixels, as in Chrome") {
    for (const char* box : {"half", "shifted"}) {
        const rakit::test::ImageScore result =
            rakit::test::compare_image_with_browser("shape_edges", box, {.margin = 4.0F});
        CHECK(result.error.empty());
        std::fprintf(stderr, "%sshape_edges.html %s: mean %.2f, worst %d\n", result.error.c_str(),
                     box, result.score, result.worst);
        CHECK(result.score <= 0.2);
        CHECK(result.worst <= 4);
    }
}

TEST_CASE("boxes with a scale, a turn or a part-pixel move have the soft edges of Chrome") {
    const auto score = [](const char* box) {
        const rakit::test::ImageScore result =
            rakit::test::compare_image_with_browser("shape_edges", box, {.margin = 6.0F});
        CHECK(result.error.empty());
        std::fprintf(stderr, "%sshape_edges.html %s: mean %.2f, worst %d\n", result.error.c_str(),
                     box, result.score, result.worst);
        return result;
    };
    for (const char* box : {"scaled", "moved"}) {
        const rakit::test::ImageScore result = score(box);
        CHECK(result.score <= 0.2);
        CHECK(result.worst <= 4);
    }
    // At a turned corner, the parts inside the two edges multiplied are
    // near the area of the pixel, but not the same.
    const rakit::test::ImageScore turned = score("turned");
    CHECK(turned.score <= 0.4);
    CHECK(turned.worst <= 16);
}

TEST_CASE("each selector finds the same elements as in Chrome") {
    // scripts/record-browser-selectors.py writes the file.
    std::istringstream lines(rakit::test::read_browser_file("selectors.matches.txt"));
    rakit::test::TestHost host;
    // The page has no style sheet: its document type and its elements stay as
    // they are.
    const rakit::test::InputFixture screen(host, rakit::test::read_browser_file("selectors.html"),
                                           "", {}, "");
    REQUIRE(screen.ok());

    int count = 0;
    std::string differences;
    for (std::string line; std::getline(lines, line);) {
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) {
            CHECK((line.empty() || line.starts_with("# ")));
            continue;
        }
        ++count;
        const std::string selector = line.substr(0, tab);
        const std::string expected = line.substr(tab + 1);
        if (const std::string actual =
                rakit::test::matches_of(screen.get(), screen.document(), selector);
            actual != expected) {
            differences.append(selector).append("\n  Chrome: ").append(expected);
            differences.append("\n  Rakit:  ").append(actual).append("\n");
        }
    }
    CHECK(count > 300);
    if (!differences.empty()) {
        std::fprintf(stderr, "%s", differences.c_str());
    }
    CHECK(differences.empty());
}
