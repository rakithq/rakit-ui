#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

TEST_CASE("a radius over the largest length gives round corners") {
    // Style sheets write the largest number of a browser for a round shape,
    // as a number or as calc(infinity * 1px).
    for (const char* radius : {"2147483647px", "1e40px", "9999em", "calc(infinity * 1px)"}) {
        TestHost host;
        const TestContext context(host);
        REQUIRE(context.ok());
        const std::string html =
            std::string("<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
                        "border-radius: ") +
            radius + "\"></div>";
        load_html(host, context.get(), html);

        CHECK(host.diagnostics.text().empty());
        CHECK(matches_golden("rounded_box_large_radii", frame_text(context.get())));
    }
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

TEST_CASE("box-shadow keeps the first 8 shadows, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"(<div id="box" style="box-shadow: 1px 1px, 2px 2px, 3px 3px, 4px 4px, 5px 5px, )"
        R"(6px 6px, 7px 7px, 8px 8px, 9px 9px"></div>)";

    CHECK(computed(host, context.get(), html, "box-shadow") ==
          "rgb(0, 0, 0) 1px 1px 0px 0px, rgb(0, 0, 0) 2px 2px 0px 0px, rgb(0, 0, 0) 3px 3px 0px "
          "0px, rgb(0, 0, 0) 4px 4px 0px 0px, rgb(0, 0, 0) 5px 5px 0px 0px, rgb(0, 0, 0) 6px 6px "
          "0px 0px, rgb(0, 0, 0) 7px 7px 0px 0px, rgb(0, 0, 0) 8px 8px 0px 0px");
    CHECK(host.diagnostics.text() == "warning style.html:1:34 the value of 'box-shadow' has more "
                                     "than 8 shadows: the library uses only the first ones\n");
}

TEST_CASE("a shadow with no color, or with no offset and no size, changes no command") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const auto frame = [&](const std::string& shadows) {
        rkui_document document = 0;
        host.files.add("box.html",
                       "<div style=\"width: 40px; height: 30px; border: 2px solid blue; "
                       "border-radius: 8px; background-color: lime; box-shadow: " +
                           shadows + "\"></div>");
        CHECK(rkui_document_load(context.get(), "box.html", 8, &document) == RKUI_OK);
        std::string text = frame_text(context.get());
        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        return text;
    };
    const std::string real = "0 10px 15px -3px rgb(0 0 0 / 0.1), 0 4px 6px -4px rgb(0 0 0 / 0.1)";

    // The first frame of the context has other counters.
    frame("none");
    CHECK(frame("inset 0 0 #0000, inset 0 0 #0000, 0 0 #0000, 0 0 #0000") == frame("none"));
    CHECK(frame("inset 0 0 red, 0 0 0 0 red, 0 0 0 -2px red") == frame("none"));
    // The classes of Tailwind give a list such as this one.
    CHECK(frame("inset 0 0 #0000, inset 0 0 #0000, 0 0 #0000, 0 0 #0000, " + real) == frame(real));
    CHECK(frame("0 0 0 1px red") != frame("none"));
    CHECK(frame("inset 0 0 1px red") != frame("none"));
    CHECK(host.diagnostics.text().empty());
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
    load_html(
        host, context.get(),
        "<div style=\"width: 20px; height: 10px; border-radius: 2px; "
        "box-shadow: 1px 1px transparent, 0 1px 0 -4px red, inset 1px 1px transparent\"></div>"
        "<div style=\"width: 40px; height: 30px; border-top: 2px solid blue; "
        "border-bottom: 6px solid blue; border-radius: 10px; "
        "box-shadow: inset 0 1px red\"></div>");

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

TEST_CASE("a gradient warns about more than 8 stops and a second image") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="background-image: linear-gradient(red, red, red, red, red, )html"
        R"html(red, red, red, blue)"></div>)html"
        R"html(<p style="background-image: linear-gradient(red, blue), none"></p>)html"
        R"html(<p style="background-image: radial-gradient(circle 10%, red, blue)"></p>)html";

    // The library keeps the first 8 stops.
    CHECK(computed(host, context.get(), html, "background-image") ==
          "linear-gradient(rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), "
          "rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0), rgb(255, 0, 0))");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:40 the value of 'background-image' has more than 8 color stops: "
          "the library uses only the first ones\n"
          "warning style.html:1:137 the value of 'background-image' has more than 1 image: the "
          "library uses only the first one\n"
          "warning style.html:1:203 the value 'radial-gradient(circle 10%, red, blue)' of "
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

TEST_CASE("opacity is a number from 0 to 1, from a number or a percentage") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(computed(host, context.get(), R"(<div id="box" style="opacity: 0.5"></div>)",
                   "opacity") == "0.5");
    CHECK(computed(host, context.get(), R"(<div id="box" style="opacity: 25%"></div>)",
                   "opacity") == "0.25");
    CHECK(computed(host, context.get(), R"(<div id="box" style="opacity: 1.5"></div>)",
                   "opacity") == "1");
    CHECK(computed(host, context.get(), R"(<div id="box" style="opacity: -2"></div>)", "opacity") ==
          "0");
    CHECK(computed(host, context.get(), R"(<div id="box"></div>)", "opacity") == "1");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("opacity multiplies the alpha of the element and its children, with border colors") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The child gets 0.5 from the parent and 0.5 of its own: 0.25.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-color: #ff0000; )html"
              R"html(opacity: 0.5"><div style="width: 50px; height: 20px; opacity: 0.5; )html"
              R"html(background-color: #0000ff; border: 2px solid #00ff0080"></div></div>)html");

    CHECK(matches_golden("opacity_children", frame_text(context.get())));
}

TEST_CASE("an element with opacity 0 and its children give no commands") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(
        host, context.get(),
        R"html(<div style="width: 100px; height: 50px; background-color: #ff0000; )html"
        R"html(opacity: 0"><div style="height: 20px; background-color: blue"></div></div>)html");

    CHECK(matches_golden("empty", frame_text(context.get())));
}

TEST_CASE("transform keeps a list of translate, scale and rotate functions") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="transform: translate(10px, 20%) )html"
                   R"html(rotate(0.25turn) scale(2) translateY(3px) scaleX(-1)"></div>)html",
                   "transform") ==
          "translate(10px, 20%) rotate(90deg) scale(2, 2) translate(0px, 3px) scale(-1, 1)");
    CHECK(computed(host, context.get(), R"(<div id="box"></div>)", "transform") == "none");
    CHECK(computed(host, context.get(),
                   R"(<div id="box" style="transform-origin: right 10px"></div>)",
                   "transform-origin") == "100% 10px");
    CHECK(computed(host, context.get(), R"(<div id="box"></div>)", "transform-origin") ==
          "50% 50%");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a translate moves the vertices of the element and its children") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // 50% of the border box width of 100px is 50px.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-color: #ff0000; )html"
              R"html(transform: translate(50%, 5px)"><div style="width: 20px; height: 10px; )html"
              R"html(background-color: #0000ff"></div></div>)html");

    CHECK(matches_golden("transform_translate", frame_text(context.get())));
}

TEST_CASE("rotate and scale turn the vertices around the transform origin, not u and v") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The origin is the center (50, 25). rotate(90deg) then scale(2, 1).
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-color: #ff0000; )html"
              R"html(border-radius: 4px; transform: rotate(90deg) scaleX(2)"></div>)html");

    CHECK(matches_golden("transform_rotate", frame_text(context.get())));
}

TEST_CASE("under a rotation that is not a multiple of 90deg, a box gets smooth edges") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // A solid box becomes a rounded box, and the quad is 1px larger on each
    // side, so that the shader can give the edge pixels their coverage.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-color: #ff0000; )html"
              R"html(transform: rotate(45deg)"></div>)html");

    CHECK(matches_golden("transform_rotate_45", frame_text(context.get())));
}

namespace {

// The materials of the commands of a frame, one character each: 'c' for
// coverage glyphs, 'g' for SDF glyphs and '-' for the others. A '!' after
// a 'c' tells that a coverage glyph is not on whole px.
std::string frame_materials(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    std::string materials;
    for (const rkui_draw_command& command :
         std::span(draw_list.commands, draw_list.command_count)) {
        if (command.material == RKUI_MATERIAL_GLYPH_COVERAGE) {
            materials += 'c';
            // Coverage glyphs must be on whole px, with a pixel ratio of 1.
            for (const rkui_vertex& vertex :
                 std::span(draw_list.vertices, draw_list.vertex_count)
                     .subspan(command.vertex_offset, std::size_t{command.index_count} / 6 * 4)) {
                if (vertex.x != std::floor(vertex.x) || vertex.y != std::floor(vertex.y)) {
                    materials += '!';
                    break;
                }
            }
        } else if (command.material == RKUI_MATERIAL_GLYPH) {
            materials += 'g';
        } else {
            materials += '-';
        }
    }
    return materials;
}

} // namespace

TEST_CASE("text under a scale or a rotation uses SDF glyphs, and under a translate coverage") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf",
                   rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("text.css",
                   "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    REQUIRE(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
    const auto materials = [&](const std::string& transform) {
        host.files.add("text.html", R"(<link rel="stylesheet" href="text.css">)"
                                    R"(<p style="font: 14px Noto Sans; transform: )" +
                                        transform + R"(">Play</p>)");
        rkui_document document = 0;
        CHECK(rkui_document_load(context.get(), "text.html", 9, &document) == RKUI_OK);
        const std::string result = frame_materials(context.get());
        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        return result;
    };

    CHECK(materials("none") == "c");
    CHECK(materials("translate(10.3px, 2px)") == "c");
    CHECK(materials("scale(2)") == "g");
    CHECK(materials("rotate(10deg)") == "g");
}

TEST_CASE("transform is not valid with extra arguments, a scale with a unit or a trailing comma") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="transform: translateX(1px, 2px)"></div>)html"
        R"html(<p style="transform: scale(2px)"></p>)html"
        R"html(<p style="transform: translate(1px, 2px, 3px)"></p>)html"
        R"html(<p style="transform: translate(1px,)"></p>)html";

    CHECK(computed(host, context.get(), html, "transform") == "none");
    const std::string expected = "of 'transform' is not supported: use none, or translate(), "
                                 "scale() and rotate() functions and their X and Y forms\n";
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:33 the value 'translateX(1px, 2px)' " + expected +
              "warning style.html:1:82 the value 'scale(2px)' " + expected +
              "warning style.html:1:119 the value 'translate(1px, 2px, 3px)' " + expected +
              "warning style.html:1:170 the value 'translate(1px,)' " + expected);
}

TEST_CASE("transform keeps the first 8 functions, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="transform: scale(1) scale(2) scale(3) scale(4) scale(5) )html"
        R"html(scale(6) scale(7) scale(8) scale(9)"></div>)html";

    CHECK(computed(host, context.get(), html, "transform") ==
          "scale(1, 1) scale(2, 2) scale(3, 3) scale(4, 4) scale(5, 5) scale(6, 6) scale(7, 7) "
          "scale(8, 8)");
    CHECK(host.diagnostics.text() == "warning style.html:1:33 the value of 'transform' has more "
                                     "than 8 functions: the library uses only the first ones\n");
}

TEST_CASE("the transform of a child comes after the transform of its parent") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The parent moves by (10px, 50% of 40px). The child turns around its
    // own center (25, 5) first.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 40px; background-color: #ff0000; )html"
              R"html(transform: translate(10px, 50%)"><div style="width: 50px; height: 10px; )html"
              R"html(background-color: #0000ff; transform: rotate(90deg)"></div></div>)html");

    CHECK(matches_golden("transform_nested", frame_text(context.get())));
}

TEST_CASE("opacity on a gradient goes into the vertex alpha, not into the stops") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; opacity: 0.5; background-image: )html"
              R"html(linear-gradient(to right, red, #0000ff80)"></div>)html");

    CHECK(matches_golden("opacity_gradient", frame_text(context.get())));
}

namespace {

// A quad of the draw list: its first vertex and the size of its rectangle.
struct GlyphQuad {
    rkui_vertex first;
    float width;
    float height;
};

// The coverage glyph quads of a draw list whose vertex color has the red
// value `red`.
std::vector<GlyphQuad> glyph_quads(const rkui_draw_list& list, std::uint8_t red) {
    std::vector<GlyphQuad> quads;
    const std::span<const rkui_vertex> vertices(list.vertices, list.vertex_count);
    for (const rkui_draw_command& command : std::span(list.commands, list.command_count)) {
        if (command.material != RKUI_MATERIAL_GLYPH_COVERAGE) {
            continue;
        }
        const std::size_t count = std::size_t{command.index_count} / 6 * 4;
        for (std::size_t index = 0; index < count; index += 4) {
            const rkui_vertex& first = vertices[command.vertex_offset + index];
            const rkui_vertex& opposite = vertices[command.vertex_offset + index + 2];
            if (first.color[0] == red) {
                quads.push_back(GlyphQuad{
                    .first = first,
                    .width = opposite.x - first.x,
                    .height = opposite.y - first.y,
                });
            }
        }
    }
    return quads;
}

// The pixels in the atlas image of a glyph quad, from 0 to 1, rows from the
// top.
std::vector<double> atlas_pixels(const rakit::test::FakeTextures& textures, const GlyphQuad& quad) {
    const rakit::test::FakeTextures::Texture& page = textures.textures().begin()->second;
    const auto left = static_cast<std::size_t>(quad.first.u * static_cast<float>(page.width));
    const auto top = static_cast<std::size_t>(quad.first.v * static_cast<float>(page.height));
    std::vector<double> pixels;
    for (std::size_t row = 0; row < static_cast<std::size_t>(quad.height); ++row) {
        for (std::size_t column = 0; column < static_cast<std::size_t>(quad.width); ++column) {
            pixels.push_back(page.pixels[((top + row) * page.width) + left + column] / 255.0);
        }
    }
    return pixels;
}

// Adds a font, a style sheet and "text.html": the letter I at `size`, in
// black with a red text shadow of blur 4px.
void add_text_files(TestHost& host, const std::string& size) {
    host.files.add("fonts/NotoSans-Regular.ttf",
                   rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("text.css",
                   "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }");
    host.files.add("text.html",
                   R"html(<link rel="stylesheet" href="text.css"><p style="font: )html" + size +
                       R"html( Noto Sans; color: #000; text-shadow: 0 0 4px )html"
                       R"html(#ff0000">I</p>)html");
}

// Sets a viewport of 400 x 300 px and loads "text.html".
void load_text(rkui_context* context) {
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    CHECK(rkui_set_viewport(context, &viewport) == RKUI_OK);
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "text.html", 9, &document) == RKUI_OK);
}

} // namespace

TEST_CASE("a text shadow with a blur gets a blurred coverage image, 3 deviations larger") {
    TestHost host;
    add_text_files(host, "20px");
    const TestContext context(host);
    REQUIRE(context.ok());
    load_text(context.get());
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    REQUIRE(rkui_render(context.get(), &list) == RKUI_OK);

    const std::vector<GlyphQuad> shadow = glyph_quads(list, 255);
    const std::vector<GlyphQuad> text = glyph_quads(list, 0);
    REQUIRE(shadow.size() == 1);
    REQUIRE(text.size() == 1);
    // Blur 4px is a standard deviation of 2px: 6px more on each side.
    CHECK(shadow[0].width == text[0].width + 12.0F);
    CHECK(shadow[0].height == text[0].height + 12.0F);
    CHECK(shadow[0].first.x == text[0].first.x - 6.0F);
    CHECK(shadow[0].first.y == text[0].first.y - 6.0F);
    // A blur spreads the coverage to more pixels, but keeps its sum.
    const std::vector<double> blurred = atlas_pixels(host.textures, shadow[0]);
    const std::vector<double> sharp = atlas_pixels(host.textures, text[0]);
    const auto lit = [](const std::vector<double>& pixels) {
        return std::ranges::count_if(pixels, [](double value) { return value > 0.0; });
    };
    CHECK(lit(blurred) > lit(sharp) * 2);
    const double ratio = std::accumulate(blurred.begin(), blurred.end(), 0.0) /
                         std::accumulate(sharp.begin(), sharp.end(), 0.0);
    CHECK(ratio > 0.95);
    CHECK(ratio < 1.05);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a blurred text shadow of large text also gets a coverage image") {
    TestHost host;
    // 40px is above the default bitmap text limit of 32px: the text gets an
    // SDF glyph, and its blurred shadow a coverage image.
    add_text_files(host, "40px");
    const TestContext context(host);
    REQUIRE(context.ok());
    load_text(context.get());

    CHECK(frame_materials(context.get()) == "cg");
}

TEST_CASE("a background image loads through the file and texture interfaces as RGBA8") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    // By default, the image has its own size at the top left of the padding
    // box, and repeats on both axes.
    load_html(host, context.get(),
              R"html(<div style="width: 40px; height: 20px; )html"
              R"html(background-image: url(images/check.png)"></div>)html");

    CHECK(matches_golden("image_background", frame_text(context.get())));
    REQUIRE(host.textures.textures().size() == 1);
    const rakit::test::FakeTextures::Texture& texture = host.textures.textures().begin()->second;
    CHECK(texture.format == RKUI_TEXTURE_FORMAT_RGBA8);
    CHECK(texture.width == 2);
    CHECK(texture.height == 2);
    // Red, green, blue, and white with alpha 128, premultiplied.
    const std::vector<unsigned char> expected = {
        255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 128, 128, 128, 128,
    };
    CHECK(texture.pixels == expected);
    CHECK(host.textures.errors() == 0);
    CHECK(host.diagnostics.text().empty());
}

namespace {

// The border box of the element with the id `element_id` after one update.
rkui_rect border_box(rkui_context* context, rkui_document document, std::string_view element_id) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_element element = 0;
    CHECK(rkui_document_find_element_by_id(context, document, element_id.data(), element_id.size(),
                                           &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    CHECK(rkui_element_get_layout(context, element, &layout) == RKUI_OK);
    return layout.border_box;
}

} // namespace

TEST_CASE("an img element gets the size of its image, or keeps its aspect ratio") {
    TestHost host;
    host.files.add("ui/images/wide.png", rakit::test::read_browser_file("images/wide.png"));
    host.files.add("ui/menu.html", R"html(<img id="natural" src="images/wide.png">)html"
                                   R"html(<img id="narrow" src="images/wide.png" )html"
                                   R"html(style="width: 20px; display: block">)html"
                                   R"html(<img id="short" src="images/wide.png" )html"
                                   R"html(style="height: 10px">)html");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "ui/menu.html", 12, &document) == RKUI_OK);

    const rkui_rect natural = border_box(context.get(), document, "natural");
    CHECK(natural.width == 40.0F);
    CHECK(natural.height == 20.0F);
    const rkui_rect narrow = border_box(context.get(), document, "narrow");
    CHECK(narrow.width == 20.0F);
    CHECK(narrow.height == 10.0F);
    const rkui_rect low = border_box(context.get(), document, "short");
    CHECK(low.width == 20.0F);
    CHECK(low.height == 10.0F);
    // The two elements use one texture.
    CHECK(host.textures.created() == 1);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("an img element draws its image in its content box, with no repeat") {
    TestHost host;
    host.files.add("images/wide.png", rakit::test::read_browser_file("images/wide.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              R"html(<img src="images/wide.png" style="display: block; padding: 2px">)html");

    CHECK(matches_golden("image_element", frame_text(context.get())));
}

TEST_CASE("an image that the file interface cannot give is not drawn, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              R"html(<img id="box" src="missing.png"><div style="width: 10px; height: 10px; )html"
              R"html(background-image: url(missing.png)"></div>)html");

    CHECK(matches_golden("empty", frame_text(context.get())));
    // The img comes first; the second use of the file gives no warning.
    CHECK(host.diagnostics.text() == "warning screen.html:1:20 the image 'missing.png' is not "
                                     "loaded: the file interface cannot give it\n");
}

TEST_CASE("background-size, background-position and background-repeat keep their values") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const auto value = [&](const std::string& style, std::string_view property) {
        return computed(host, context.get(), R"(<div id="box" style=")" + style + R"("></div>)",
                        property);
    };

    CHECK(value("", "background-size") == "auto");
    CHECK(value("background-size: cover", "background-size") == "cover");
    CHECK(value("background-size: 10px 50%", "background-size") == "10px 50%");
    CHECK(value("background-size: 10px", "background-size") == "10px auto");
    CHECK(value("", "background-position") == "0% 0%");
    CHECK(value("background-position: 10px bottom", "background-position") == "10px 100%");
    CHECK(value("background-position: bottom left", "background-position") == "0% 100%");
    CHECK(value("background-position: center left", "background-position") == "0% 50%");
    CHECK(value("", "background-repeat") == "repeat");
    CHECK(value("background-repeat: repeat-x", "background-repeat") == "repeat-x");
    CHECK(value("background-repeat: no-repeat repeat", "background-repeat") == "repeat-y");
    CHECK(value("background-repeat: repeat-y", "background-repeat") == "repeat-y");
    CHECK(host.diagnostics.text().empty());
}

namespace {

// The computed values of background-color, background-image,
// background-position, background-size and background-repeat of a box with
// the declarations `style`.
std::string background_values(TestHost& host, rkui_context* context, const std::string& style) {
    const std::string html =
        R"(<div style="color: #010203"><div id="box" style=")" + style + R"("></div></div>)";
    std::string values;
    for (const std::string_view property : {
             "background-color",
             "background-image",
             "background-position",
             "background-size",
             "background-repeat",
         }) {
        values += values.empty() ? "" : " | ";
        values += computed(host, context, html, property);
    }
    return values;
}

} // namespace

TEST_CASE("a position with a length has x first") {
    for (const std::string value : {"bottom 10px", "10px left", "top 20%", "20% right"}) {
        TestHost host;
        const TestContext context(host);
        REQUIRE(context.ok());
        std::string html = R"(<div id="box" style="width: 9px; height: 9px; )"
                           "background-position: 1px 2px; transform-origin: 3px 4px; "
                           "background-position: ";
        html += value;
        html += "; transform-origin: ";
        html += value;
        html += R"("></div>)";

        CHECK(computed(host, context.get(), html, "background-position") == "1px 2px");
        CHECK(computed(host, context.get(), html, "transform-origin") == "3px 4px");
        const std::string warnings = host.diagnostics.text();
        CHECK(warnings.contains("the value '" + value + "' of 'background-position'"));
        CHECK(warnings.contains("the value '" + value + "' of 'transform-origin'"));
    }
}

// The expected values come from Chrome 158.
TEST_CASE("background sets its longhands, and the others get their initial values") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    constexpr std::array<std::array<std::string_view, 2>, 20> cases = {
        {
            {
                "red",
                "rgb(255, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "none",
                "rgba(0, 0, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "none TRANSPARENT",
                "rgba(0, 0, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "0 0",
                "rgba(0, 0, 0, 0) | none | 0px 0px | auto | repeat",
            },
            {
                "center / cover",
                "rgba(0, 0, 0, 0) | none | 50% 50% | cover | repeat",
            },
            {
                "10px/20px",
                "rgba(0, 0, 0, 0) | none | 10px 50% | 20px auto | repeat",
            },
            {
                "10px / contain no-repeat",
                "rgba(0, 0, 0, 0) | none | 10px 50% | contain | no-repeat",
            },
            {
                "left 10px top 5px / 10px 20px repeat-x red",
                "rgb(255, 0, 0) | none | 10px 5px | 10px 20px | repeat-x",
            },
            {
                "center left 10px",
                "rgba(0, 0, 0, 0) | none | 10px 50% | auto | repeat",
            },
            {
                "no-repeat repeat",
                "rgba(0, 0, 0, 0) | none | 0% 0% | auto | repeat-y",
            },
            {
                "currentcolor none",
                "rgb(1, 2, 3) | none | 0% 0% | auto | repeat",
            },
            {
                "rgb(0 0 0 / 50%) 5px / 6px",
                "rgba(0, 0, 0, 0.5) | none | 5px 50% | 6px auto | repeat",
            },
            {
                "linear-gradient(red, blue) no-repeat currentcolor",
                "rgb(1, 2, 3) | linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255)) | 0% 0% | auto | "
                "no-repeat",
            },
            // Unlike background-position, the shorthand gives a percentage.
            {
                "min(10%, 20%) 0 / min(10%, 20%) red",
                "rgb(255, 0, 0) | none | 10% 0px | 10% auto | repeat",
            },
            {
                "calc(10% + 5px) 0 / calc(-5px)",
                "rgba(0, 0, 0, 0) | none | calc(10% + 5px) 0px | 0px auto | repeat",
            },
            {
                "var(--none, red) none",
                "rgb(255, 0, 0) | none | 0% 0% | auto | repeat",
            },
            // These words set the initial values, or they change nothing with
            // no image.
            {
                "red scroll padding-box border-box",
                "rgb(255, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "red border-box fixed",
                "rgb(255, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "inherit",
                "rgba(0, 0, 0, 0) | none | 0% 0% | auto | repeat",
            },
            {
                "red; background-size: 5px",
                "rgb(255, 0, 0) | none | 0% 0% | 5px auto | repeat",
            },
        },
    };

    for (const auto& [value, expected] : cases) {
        CHECK(background_values(host, context.get(),
                                "background: url(a.png) lime bottom right / 9px no-repeat; "
                                "background: " +
                                    std::string(value)) == expected);
    }
    CHECK(host.diagnostics.text().empty());
}

// Chrome 158 also ignores each of these values.
TEST_CASE("background is not valid with a part two times, a wrong order or an empty layer") {
    for (const std::string_view value : {
             "red blue",
             "/ cover",
             "5px red / 6px",
             "left 10px no-repeat top",
             "10px 20px / 10px 20px 30px",
             "10px / cover contain",
             "10px / -5px",
             "10px left",
             "5px 5px 5px",
             "5",
             "repeat-x repeat",
             "no-repeat red repeat",
             "none none none",
             "url(a.png) none",
             "scroll scroll",
             "text text",
             "content-box padding-box border-box",
             "content-box text border-box",
             "text border-box border-area",
             "inherit red",
             "red, blue",
             "red, none",
             "none,",
             ", red",
             "none,, red",
             "none, foo",
         }) {
        TestHost host;
        const TestContext context(host);
        REQUIRE(context.ok());
        const std::string html = R"(<div id="box" style="background-color: lime; background: )" +
                                 std::string(value) + R"("></div>)";

        CHECK(computed(host, context.get(), html, "background-color") == "rgb(0, 255, 0)");
        CHECK(host.diagnostics.text() ==
              "warning style.html:1:58 the value '" + std::string(value) +
                  "' of 'background' is not supported: use a color, an image such as url() or "
                  "linear-gradient(), a position, '/' and a size, and a repeat such as no-repeat, "
                  "each one at most once\n");
    }
}

TEST_CASE("background uses the first of its layers and the color, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(background_values(host, context.get(),
                            "background: linear-gradient(red, blue) 5px 6px no-repeat fixed, "
                            "url(b.png) 7px 8px / 9px, none lime") ==
          "rgb(0, 255, 0) | linear-gradient(rgb(255, 0, 0), rgb(0, 0, 255)) | 5px 6px | auto | "
          "no-repeat");
    const std::string warning = "warning style.html:1:62 the value of 'background' has more than "
                                "1 layer: the library uses only the first one and the color\n";
    CHECK(host.diagnostics.text() == warning + warning + warning + warning + warning);
}

TEST_CASE("background uses its other parts next to a word that is not supported, with a warning") {
    const auto warning = [](const std::string& value) {
        TestHost host;
        const TestContext context(host);
        CHECK(context.ok());
        CHECK(computed(host, context.get(),
                       R"(<div id="box" style="background: )" + value + R"("></div>)",
                       "background-color") == "rgb(255, 0, 0)");
        const std::string text = host.diagnostics.text();
        const std::size_t start = text.find('\'');
        return start == std::string::npos ? text : text.substr(start);
    };
    const std::string other_parts =
        " in the value of 'background' is not supported yet: the library uses the other parts of "
        "the value\n";
    const std::string gradient = "linear-gradient(red, blue) red ";

    CHECK(warning(gradient + "fixed") == "'fixed'" + other_parts);
    CHECK(warning(gradient + "local") == "'local'" + other_parts);
    CHECK(warning(gradient + "border-box") == "'border-box'" + other_parts);
    CHECK(warning(gradient + "content-box border-box") == "'content-box'" + other_parts);
    CHECK(warning("red border-box PADDING-BOX") == "'padding-box'" + other_parts);
    CHECK(warning("red text border-area").starts_with("'text'"));
    CHECK(warning("red border-area") == "'border-area'" + other_parts);
    CHECK(warning(gradient + "border-box text") ==
          "'text' in the value of 'background' is not supported yet: the background fills the box "
          "and not the letters\n");
}

TEST_CASE("background draws the same as its longhands") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    // The url is relative to the folder of the style sheet.
    host.files.add("css/short.css", "div { width: 40px; height: 20px; background: "
                                    "url(../images/check.png) right 5px bottom / 10px repeat-x "
                                    "#ff8000 }");
    host.files.add("css/long.css", "div { width: 40px; height: 20px; background-color: #ff8000; "
                                   "background-image: url(../images/check.png); "
                                   "background-position: right 5px bottom; background-size: 10px; "
                                   "background-repeat: repeat-x }");
    // This document keeps the texture.
    load_html(host, context.get(), R"(<img src="images/check.png">)");
    frame_text(context.get());
    const auto frame = [&](std::string_view name) {
        host.files.add("box.html", R"(<link rel="stylesheet" href="css/)" + std::string(name) +
                                       R"(.css"><div></div>)");
        rkui_document document = 0;
        CHECK(rkui_document_load(context.get(), "box.html", 8, &document) == RKUI_OK);
        std::string text = frame_text(context.get());
        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        return text;
    };

    const std::string expected = frame("long");
    CHECK(expected.contains("textured"));
    CHECK(frame("short") == expected);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("background-size, position and repeat place the copies of a background image") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    // cover: 2 x 2 to 40 x 40, centered. contain: to 20 x 20 at the bottom
    // right. 10px auto: 10 x 10 at (5, 2).
    load_html(host, context.get(),
              R"html(<div style="width: 40px; height: 20px; background-image: )html"
              R"html(url(images/check.png); background-size: cover; background-position: )html"
              R"html(center; background-repeat: no-repeat"></div>)html"
              R"html(<div style="width: 40px; height: 20px; background-image: )html"
              R"html(url(images/check.png); background-size: contain; background-position: )html"
              R"html(right bottom; background-repeat: repeat-x"></div>)html"
              R"html(<div style="width: 40px; height: 20px; background-image: )html"
              R"html(url(images/check.png); background-size: 10px auto; background-position: )html"
              R"html(5px 2px"></div>)html");

    CHECK(matches_golden("image_background_tiles", frame_text(context.get())));
}

TEST_CASE("a url in a style sheet is relative to the folder of the style sheet") {
    TestHost host;
    host.files.add("ui/images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.files.add("ui/css/menu.css", "div { width: 4px; height: 4px; background-image: "
                                      "url(../images/check.png) }");
    host.files.add("ui/menu.html", R"(<link rel="stylesheet" href="css/menu.css"><div></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "ui/menu.html", 12, &document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    CHECK(host.textures.created() == 1);
    CHECK(host.diagnostics.text().empty());
}

namespace {

// Loads `path` and gives the document.
rkui_document load_file(rkui_context* context, std::string_view path) {
    rkui_document document = 0;
    CHECK(rkui_document_load(context, path.data(), path.size(), &document) == RKUI_OK);
    return document;
}

} // namespace

TEST_CASE("an image texture stays while a document uses it, and goes with the last one") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.files.add("a.html", R"(<img src="images/check.png">)");
    host.files.add("b.html", R"(<img src="images/check.png">)");
    const TestContext context(host);
    REQUIRE(context.ok());
    const rkui_document first = load_file(context.get(), "a.html");
    const rkui_document second = load_file(context.get(), "b.html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    CHECK(host.textures.created() == 1);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_OK);
    CHECK(host.textures.destroyed() == 0);
    CHECK(rkui_document_unload(context.get(), second) == RKUI_OK);
    CHECK(host.textures.destroyed() == 1);
}

TEST_CASE("an image whose texture went loads again on a new use") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.files.add("a.html", R"(<img src="images/check.png">)");
    const TestContext context(host);
    REQUIRE(context.ok());
    const rkui_document first = load_file(context.get(), "a.html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_OK);
    load_file(context.get(), "a.html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    CHECK(host.textures.created() == 2);
    CHECK(host.textures.textures().size() == 1);
}

TEST_CASE("an image path loses its ./ parts and name/.. parts, and keeps a .. at its start") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.files.add("images/too_wide.png", rakit::test::read_browser_file("images/too_wide.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(
        host, context.get(),
        R"html(<img src="./images/../images/check.png"><img src="../../images/check.png">)html"
        R"html(<img src="images/too_wide.png">)html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    CHECK(host.textures.created() == 1);
    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:51 the image '../../images/check.png' is not loaded: the file "
          "interface cannot give it\n"
          "warning screen.html:1:85 the image 'images/too_wide.png' is not loaded: it is larger "
          "than 8192 x 8192 px\n");
}

TEST_CASE("-rk-nine-slice keeps an image and 1 to 4 insets in image px") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const auto value = [&](const std::string& style) {
        return computed(host, context.get(), R"(<div id="box" style=")" + style + R"("></div>)",
                        "-rk-nine-slice");
    };

    CHECK(value("") == "none");
    CHECK(value("-rk-nine-slice: url(frame.png) 12") == R"(url("frame.png") 12 12 12 12)");
    CHECK(value("-rk-nine-slice: url('frame.png') 1 2 3") == R"(url("frame.png") 1 2 3 2)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("-rk-nine-slice is not valid with no insets, more than 4 or a negative one") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html =
        R"html(<div id="box" style="-rk-nine-slice: url(a.png)"></div>)html"
        R"html(<p style="-rk-nine-slice: url(a.png) 1 2 3 4 5"></p>)html"
        R"html(<p style="-rk-nine-slice: url(a.png) -1"></p>)html"
        R"html(<p style="-rk-nine-slice: none 1"></p>)html"
        R"html(<p style="-rk-nine-slice: linear-gradient(red, blue) 1"></p>)html";

    CHECK(computed(host, context.get(), html, "-rk-nine-slice") == "none");
    const std::string expected = "of '-rk-nine-slice' is not supported: use none, or url() and 1 "
                                 "to 4 numbers of 0 or more\n";
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:38 the value 'url(a.png)' " + expected +
              "warning style.html:1:82 the value 'url(a.png) 1 2 3 4 5' " + expected +
              "warning style.html:1:134 the value 'url(a.png) -1' " + expected +
              "warning style.html:1:179 the value 'none 1' " + expected +
              "warning style.html:1:217 the value 'linear-gradient(red, blue) 1' " + expected);
}

TEST_CASE("-rk-nine-slice draws its image over the border box, in place of the border") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    // The image is 2 x 2 px: an inset of 1 is half of it.
    load_html(host, context.get(),
              R"html(<div style="width: 40px; height: 20px; background-color: #fff; border: )html"
              R"html(4px solid red; -rk-nine-slice: url(images/check.png) 1"></div>)html");

    CHECK(matches_golden("nine_slice", frame_text(context.get())));
}

TEST_CASE("-rk-nine-slice gives insets in parts of each side of the image, at most all of it") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.files.add("images/wide.png", rakit::test::read_browser_file("images/wide.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    // An inset of 3 is more than the 2 px of the image. In the 40 x 20 image,
    // 4 px is 0.2 of the height and 0.1 of the width. A gradient comes
    // before the frame.
    load_html(host, context.get(),
              R"html(<div style="width: 10px; height: 10px; )html"
              R"html(-rk-nine-slice: url(images/check.png) 3"></div>)html"
              R"html(<div style="width: 10px; height: 10px; )html"
              R"html(-rk-nine-slice: url(images/wide.png) 4"></div>)html"
              R"html(<div style="width: 10px; height: 10px; background-image: linear-gradient()html"
              R"html(red, blue); -rk-nine-slice: url(images/check.png) 1"></div>)html");

    CHECK(matches_golden("nine_slice_insets", frame_text(context.get())));
}

TEST_CASE("a nine-slice image stays while a document uses it") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const std::string html = R"(<div style="-rk-nine-slice: url(images/check.png) 1"></div>)";
    host.files.add("a.html", html);
    host.files.add("b.html", html);
    const TestContext context(host);
    REQUIRE(context.ok());
    const rkui_document first = load_file(context.get(), "a.html");
    load_file(context.get(), "b.html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_OK);

    CHECK(host.textures.destroyed() == 0);
}

TEST_CASE("an img element on a line draws its image, as one box of the line") {
    TestHost host;
    host.files.add("images/wide.png", rakit::test::read_browser_file("images/wide.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(), R"html(<div><img src="images/wide.png"></div>)html");

    CHECK(matches_golden("image_inline", frame_text(context.get())));
}

TEST_CASE("opacity on an inline element multiplies the alpha of its background and its text") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf",
                   rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("text.css",
                   "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }");
    host.files.add("text.html",
                   R"html(<link rel="stylesheet" href="text.css"><p style="font: )html"
                   R"html(14px Noto Sans"><span style="opacity: 0.5; color: #00ff00; )html"
                   R"html(background-color: #ff0000">Play</span></p>)html");
    const TestContext context(host);
    REQUIRE(context.ok());
    load_text(context.get());
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    REQUIRE(rkui_render(context.get(), &list) == RKUI_OK);

    // Each vertex is the red background or the green text: all at alpha 128.
    REQUIRE(list.vertex_count > 4);
    for (const rkui_vertex& vertex : std::span(list.vertices, list.vertex_count)) {
        CHECK(vertex.color[3] == 128);
    }
}

TEST_CASE("an image loads with an allocator that gives only the alignment that it asks for") {
    TestHost host;
    // The sanitizer build finds a decoder in memory with too small an
    // alignment.
    host.allocator.exact_alignment(true);
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(), R"html(<img src="images/check.png">)html");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    REQUIRE(host.textures.textures().size() == 1);
    CHECK(host.textures.textures().begin()->second.pixels.size() == 16);
    CHECK(host.allocator.errors() == 0);
}

TEST_CASE("an img with border-box sizing keeps its aspect ratio in its content box") {
    TestHost host;
    host.files.add("ui/images/wide.png", rakit::test::read_browser_file("images/wide.png"));
    host.files.add("ui/menu.html", R"html(<img id="box" src="images/wide.png" style="height: )html"
                                   R"html(20px; padding: 5px; box-sizing: border-box">)html");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "ui/menu.html", 12, &document) == RKUI_OK);

    // The content box is 10px high, so 20px wide, and the padding adds 10px.
    const rkui_rect box = border_box(context.get(), document, "box");
    CHECK(box.width == 30.0F);
    CHECK(box.height == 20.0F);
}

TEST_CASE("a blurred text shadow under a rotation keeps its blurred coverage image") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf",
                   rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("text.css",
                   "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }");
    host.files.add("text.html", R"html(<link rel="stylesheet" href="text.css"><p style="font: )html"
                                R"html(20px Noto Sans; color: #000; transform: rotate(10deg); )html"
                                R"html(text-shadow: 0 0 4px #ff0000">I</p>)html");
    const TestContext context(host);
    REQUIRE(context.ok());
    load_text(context.get());

    // The shadow: a blurred coverage image, turned off the pixel grid. The
    // text: an SDF glyph.
    CHECK(frame_materials(context.get()) == "c!g");
}

TEST_CASE("a file that is not a PNG file gives no image, with a warning") {
    TestHost host;
    host.files.add("images/bad.png", "GIF89a, not a PNG file");
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(), R"html(<img src="images/bad.png">)html");

    CHECK(matches_golden("empty", frame_text(context.get())));
    CHECK(host.textures.created() == 0);
    CHECK(host.diagnostics.text() == "warning screen.html:1:11 the image 'images/bad.png' is not "
                                     "loaded: it is not a PNG file that the library can read\n");
}

TEST_CASE("an image whose texture the host cannot make is not drawn, with no warning") {
    TestHost host;
    host.files.add("images/check.png", rakit::test::read_browser_file("images/check.png"));
    host.textures.fail_create(true);
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              R"html(<div style="width: 4px; height: 4px; background-image: )html"
              R"html(url(images/check.png)"></div>)html");

    CHECK(matches_golden("empty", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

namespace {

// Loads `html` in a viewport of 200 x 100 px and gives the draw list of one
// frame as text.
std::string viewport_frame_text(TestHost& host, rkui_context* context, std::string html) {
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 200.0F;
    viewport.height = 100.0F;
    CHECK(rkui_set_viewport(context, &viewport) == RKUI_OK);
    load_html(host, context, std::move(html));
    return frame_text(context);
}

} // namespace

TEST_CASE("the background color of the root element fills the whole viewport, as in a browser") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(matches_golden("canvas_root",
                         viewport_frame_text(host, context.get(),
                                             R"html(<html style="background-color: )html"
                                             R"html(#102030"><body style="margin: )html"
                                             R"html(0; height: 20px"></body></html>)html")));
}

TEST_CASE("with a transparent root, the background color of the body fills the viewport") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());

    CHECK(matches_golden("canvas_root",
                         viewport_frame_text(host, context.get(),
                                             R"html(<html><body style="margin: 0; )html"
                                             R"html(height: 20px; background-color: )html"
                                             R"html(#102030"></body></html>)html")));
}

TEST_CASE("a color hint keeps its place, and the color at the hint is half of each neighbor") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-image: linear-gradient(red, 30%, )html"
                   R"html(blue)"></div>)html",
                   "background-image") == "linear-gradient(rgb(255, 0, 0), 30%, rgb(0, 0, 255))");
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(linear-gradient(to right, red, 30%, blue)"></div>)html");

    CHECK(matches_golden("gradient_hint", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a position of 3 or 4 values gives offsets from the sides that it names") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-position: right 10px bottom 20%">)html"
                   R"html(</div>)html",
                   "background-position") == "right 10px bottom 20%");
    CHECK(computed(host, context.get(),
                   R"html(<div id="box" style="background-position: left 4px center"></div>)html",
                   "background-position") == "4px 50%");
    // The center is 10px from the right side and 5px from the top.
    load_html(host, context.get(),
              R"html(<div style="width: 100px; height: 50px; background-image: )html"
              R"html(radial-gradient(circle 10px at right 10px top 5px, red, blue)"></div>)html");

    CHECK(matches_golden("gradient_position_4", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}
