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

TEST_CASE("background-image keeps a linear gradient with its direction and color stops") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-image: linear-gradient(45deg, red, )html"
                   R"html(#0000ff 80%, lime 10px 20px)"></div>)html",
                   "background-image") ==
          "linear-gradient(45deg, rgb(255, 0, 0), rgb(0, 0, 255) 80%, rgb(0, 255, 0) 10px, "
          "rgb(0, 255, 0) 20px)");
    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-image: linear-gradient(to left top, )html"
                   R"html(red, blue)"></div>)html",
                   "background-image") ==
          "linear-gradient(to left top, rgb(255, 0, 0), rgb(0, 0, 255))");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("background-image keeps a radial gradient with its shape, size and position") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-image: radial-gradient(circle )html"
                   R"html(closest-side at 20% 30px, red, blue)"></div>)html",
                   "background-image") ==
          "radial-gradient(circle closest-side at 20% 30px, rgb(255, 0, 0), rgb(0, 0, 255))");
    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-image: radial-gradient(40px 50% at )html"
                   R"html(top, red, blue)"></div>)html",
                   "background-image") ==
          "radial-gradient(40px 50% at 50% 0%, rgb(255, 0, 0), rgb(0, 0, 255))");
    CHECK(computed(host, context.get(), R"html(<div id="box"></div>)html", "background-image") ==
          "none");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a gradient warns about more than 8 stops, a color hint and a second image") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="background-image: linear-gradient(red, red, red, red, red, )html"
        R"html(red, red, red, blue)"></div>)html"
        R"html(<p style="background-image: linear-gradient(red, 30%, blue)"></p>)html"
        R"html(<p style="background-image: linear-gradient(red, blue), none"></p>)html"
        R"html(<p style="background-image: radial-gradient(circle 10%, red, blue)"></p>)html";

    // The library keeps the first 8 stops.
    CHECK(computed(host, context.get(), html, "background-image") ==
          "linear-gradient(rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), "
          "rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0))");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:40 the value of 'background-image' has more than 8 color stops: "
          "the library uses only the first ones\n"
          "warning style.html:1:137 the color hint of 'background-image' is not supported yet: "
          "the colors change linearly\n"
          "warning style.html:1:202 the value of 'background-image' has more than 1 image: the "
          "library uses only the first one\n"
          "warning style.html:1:268 the value 'radial-gradient(circle 10%, red, blue)' of "
          "'background-image' is not supported: use none, url(), linear-gradient() or "
          "radial-gradient()\n");
}

TEST_CASE("a linear gradient gives its line and its stops, with missing positions filled in") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The line is 100px long. Blue gets the middle of 20px and 50%, and
    // black at 40% cannot come before lime at 50%.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(linear-gradient(to right, red 20px, blue, lime 50%, #000 40%)"></div>)html");

    CHECK(matches_golden("gradient_linear", frame_text(context.get())));
}

TEST_CASE("a linear gradient at an angle has a line that reaches the corners") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // At 45deg in a 100 x 50 box, the line is (100 + 50) / sqrt(2) long.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(linear-gradient(45deg, red, blue)"></div>)html");

    CHECK(matches_golden("gradient_angle", frame_text(context.get())));
}

TEST_CASE("a radial gradient gives its center and radii, over the background color") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // Closest side of (20, 30) in 100 x 50: 20px. The default ellipse goes
    // through the corners: radii 50 * sqrt(2) and 25 * sqrt(2).
    load_html(
        host, context.get(),
        R"html(<div style="width: 100px; height: 50px; background-image: )html"
        R"html(radial-gradient(circle closest-side at 20% 30px, red, blue 10px)"></div>)html"
        R"html(<div style="width: 100px; height: 50px; background-color: #fff; )html"
        R"html(border-radius: 8px; background-image: radial-gradient(red, blue)"></div>)html");

    CHECK(matches_golden("gradient_radial", frame_text(context.get())));
}

TEST_CASE("background-image gives angles in deg, positions in percent and urls in quotes") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const auto image = [&](const std::string& value) {
        return computed(host, context.get(),
                        R"(<div id="box" style="background-image: )" + value + R"("></div>)",
                        "background-image");
    };

    CHECK(image("linear-gradient(0.5turn, red, blue)") ==
          "linear-gradient(180deg, rgb(255, 0, 0), rgb(0, 0, 255))");
    CHECK(image("radial-gradient(at top left, red, blue)") ==
          "radial-gradient(at 0% 0%, rgb(255, 0, 0), rgb(0, 0, 255))");
    CHECK(image("url('frame.png')") == R"(url("frame.png"))");
    CHECK(image("url(menu/back.png)") == R"(url("menu/back.png"))");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE(
    "a gradient is not valid with two sides on one axis, a size twice, two hints or one stop") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="background-image: linear-gradient(to left right, red, )html"
        R"html(blue)"></div>)html"
        R"html(<p style="background-image: radial-gradient(40px closest-side, red, blue)"></p>)html"
        R"html(<p style="background-image: linear-gradient(red, 10%, 20%, blue)"></p>)html"
        R"html(<p style="background-image: linear-gradient(red)"></p>)html";

    CHECK(computed(host, context.get(), html, "background-image") == "none");
    const std::string expected = "of 'background-image' is not supported: use none, url(), "
                                 "linear-gradient() or radial-gradient()\n";
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:40 the value 'linear-gradient(to left right, red, blue)' " +
              expected +
              "warning style.html:1:117 the value 'radial-gradient(40px closest-side, red, "
              "blue)' " +
              expected +
              "warning style.html:1:196 the value 'linear-gradient(red, 10%, 20%, blue)' " +
              expected + "warning style.html:1:266 the value 'linear-gradient(red)' " + expected);
}

TEST_CASE("a gradient to a corner has its middle on the other two corners of the padding box") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The padding box is 100 x 50 at x 10. To the top right, the line goes
    // at right angles to the line from (10, 0) to (110, 50).
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; color: lime; border-left: 10px )html"
              R"html(solid #000; background-image: linear-gradient(to top right, red, )html"
              R"html(currentcolor)"></div>)html");

    CHECK(matches_golden("gradient_corner", frame_text(context.get())));
}

TEST_CASE("a radial gradient sizes its ending shape by the closest side or corner, or lengths") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(radial-gradient(circle closest-side at 20% 10px, red, blue)"></div>)html"
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(radial-gradient(40px 50%, red, blue)"></div>)html"
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(radial-gradient(circle closest-corner at 20px 10px, red, blue)"></div>)html");

    CHECK(matches_golden("gradient_radial_sizes", frame_text(context.get())));
}
