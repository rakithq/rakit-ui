#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::draw_list_text;
using rakit::test::matches_golden;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

// Loads `html` as "screen.html".
void load_html(TestHost& host, rkui_context* context, std::string html) {
    host.files.add("screen.html", std::move(html));
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "screen.html", 11, &document) == RKUI_OK);
}

// Runs one frame and gives its draw list as text.
std::string frame_text(rkui_context* context) {
    CHECK(rkui_update(context, 1.0F / 60.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    return draw_list_text(draw_list);
}

// Loads `html` and gives the computed value of `property` of the element
// with the id "box".
std::string computed(TestHost& host, rkui_context* context, std::string html,
                     std::string_view property) {
    host.files.add("style.html", std::move(html));
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "style.html", 10, &document) == RKUI_OK);
    rkui_element element = 0;
    CHECK(rkui_document_find_element_by_id(context, document, "box", 3, &element) == RKUI_OK);
    std::array<char, 512> buffer{};
    std::size_t length = 0;
    CHECK(rkui_element_get_computed_style(context, element, property.data(), property.size(),
                                          buffer.data(), buffer.size(), &length) == RKUI_OK);
    CHECK(rkui_document_unload(context, document) == RKUI_OK);
    return {buffer.data(), length <= buffer.size() ? length : 0};
}

} // namespace

TEST_CASE("a box with a solid border gives a rounded box with the border widths and colors") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; border: 4px "
              "solid #0000ff; border-left-color: #00ff00\"></div>");

    CHECK(matches_golden("rounded_box_border", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("border-radius sets the radii of the four corners, with vertical radii after a slash") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = R"(<div id="box" style="border-radius: 10px 20% / 5px"></div>)";

    CHECK(computed(host, context.get(), html, "border-top-left-radius") == "10px 5px");
    CHECK(computed(host, context.get(), html, "border-top-right-radius") == "20% 5px");
    CHECK(computed(host, context.get(), html, "border-bottom-right-radius") == "10px 5px");
    CHECK(computed(host, context.get(), html, "border-bottom-left-radius") == "20% 5px");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a box with border-radius gives a rounded box with the radii in px") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border-radius: 10px 25% / 20%\"></div>");

    CHECK(matches_golden("rounded_box_radii", frame_text(context.get())));
}

TEST_CASE("radii that are too large for the box become smaller by the same factor") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The vertical radii need 160px of 50px, so all radii get 50 / 160.
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border-radius: 80px\"></div>");

    CHECK(matches_golden("rounded_box_large_radii", frame_text(context.get())));
}

TEST_CASE("the radii on the left side alone can make all radii smaller") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The left side needs 160px of 100px, so all radii get 100 / 160.
    load_html(host, context.get(),
              "<div style=\"width: 50px; height: 100px; background-color: #ff8000; "
              "border-radius: 10px / 80px 10px 10px 80px\"></div>");

    CHECK(matches_golden("rounded_box_left_radii", frame_text(context.get())));
}

TEST_CASE("a border on one side gives a rounded box with a border width on that side only") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; border-bottom: 1px solid #00ff00\"></div>");

    CHECK(matches_golden("rounded_box_one_side", frame_text(context.get())));
}

TEST_CASE("a corner radius with more than 2 values is not valid") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = R"(<div id="box" style="border-top-left-radius: 1px 2px 3px"></div>)";

    CHECK(computed(host, context.get(), html, "border-top-left-radius") == "0px");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:46 the value '1px 2px 3px' of 'border-top-left-radius' is not "
          "supported: use 1 or 2 lengths or percentages of 0 or more\n");
}

TEST_CASE("a border style other than solid draws as solid, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = R"(<div id="box" style="border: 2px dashed red"></div>)";

    // The computed value stays as the author gave it, as in a browser.
    CHECK(computed(host, context.get(), html, "border-top-style") == "dashed");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:30 the border style 'dashed' is not supported yet: the border is "
          "solid\n");
}

TEST_CASE("box-shadow keeps up to 4 shadows with their offsets, blur, spread, color and inset") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = "<div id=\"box\" style=\"color: #00ff00; box-shadow: 2px 3px red, "
                             "inset -1px 0 4px 5px\"></div>";

    CHECK(computed(host, context.get(), html, "box-shadow") ==
          "rgb(255, 0, 0) 2px 3px 0px 0px, rgb(0, 255, 0) -1px 0px 4px 5px inset");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("an outer box-shadow comes before the background, outside the border box") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // Blur 8px is a standard deviation of 4px, so the quad goes 12px past the
    // shadow shape, which the spread of 2px makes larger.
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border-radius: 10px; box-shadow: 5px 6px 8px 2px #0000ff80\"></div>");

    CHECK(matches_golden("shadow_outer", frame_text(context.get())));
}

TEST_CASE("an inset box-shadow comes between the background and the border, in the padding box") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border: 4px solid #000000; box-shadow: inset 3px 4px 6px 1px red\"></div>");

    CHECK(matches_golden("shadow_inset", frame_text(context.get())));
}

TEST_CASE("the spread of a shadow changes its corner radii, less for a radius below the spread") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // Outer: radius 2px < spread 4px, so it grows by 4 * (1 + (0.5 - 1)^3) =
    // 3.5px. Inset: the padding box radius is 12 - 4 = 8px, and the spread
    // of 2px makes the shape radius 6px.
    load_html(host, context.get(),
              "<div style=\"width: 20px; height: 10px; border-radius: 2px; "
              "box-shadow: 0 0 0 4px red\"></div>"
              "<div style=\"width: 40px; height: 30px; border: 4px solid blue; "
              "border-radius: 12px; box-shadow: inset 0 0 0 2px red\"></div>");

    CHECK(matches_golden("shadow_spread_radii", frame_text(context.get())));
}

TEST_CASE("box-shadow keeps the first 4 shadows, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"(<div id="box" style="box-shadow: 1px 1px, 2px 2px, 3px 3px, 4px 4px, 5px 5px"></div>)";

    CHECK(computed(host, context.get(), html, "box-shadow") ==
          "rgb(0, 0, 0) 1px 1px 0px 0px, rgb(0, 0, 0) 2px 2px 0px 0px, rgb(0, 0, 0) 3px 3px 0px "
          "0px, rgb(0, 0, 0) 4px 4px 0px 0px");
    CHECK(host.diagnostics.text() == "warning style.html:1:34 the value of 'box-shadow' has more "
                                     "than 4 shadows: the library uses only the first ones\n");
}

TEST_CASE("box-shadow is not valid with lengths apart, a negative blur, two insets or one length") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = "<div id=\"box\" style=\"box-shadow: 2px red 3px\"></div>"
                             "<p style=\"box-shadow: 1px 1px -2px\"></p>"
                             "<p style=\"box-shadow: inset inset 1px 1px\"></p>"
                             "<p style=\"box-shadow: 1px\"></p>";

    CHECK(computed(host, context.get(), html, "box-shadow") == "none");
    const std::string expected = "of 'box-shadow' is not supported: use none, or shadows of "
                                 "inset, 2 to 4 lengths and a color, separated by commas\n";
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:34 the value '2px red 3px' " + expected +
              "warning style.html:1:75 the value '1px 1px -2px' " + expected +
              "warning style.html:1:115 the value 'inset inset 1px "
              "1px' " +
              expected + "warning style.html:1:162 the value '1px' " + expected);
}

TEST_CASE("a transparent shadow gives no command, and a radius does not go below 0") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The spread of -4px takes 3.5px from the radius of 2px: 0px is left.
    // The inset radii use the top border for the top corners and the bottom
    // border for the bottom corners.
    load_html(host, context.get(),
              "<div style=\"width: 20px; height: 10px; border-radius: 2px; "
              "box-shadow: 0 0 transparent, 0 0 0 -4px red, inset 0 0 transparent\"></div>"
              "<div style=\"width: 40px; height: 30px; border-top: 2px solid blue; "
              "border-bottom: 6px solid blue; border-radius: 10px; "
              "box-shadow: inset 0 0 red\"></div>");

    CHECK(matches_golden("shadow_edge_cases", frame_text(context.get())));
}
