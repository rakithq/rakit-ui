#include "binding_fixture.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <string>
#include <string_view>

using rakit::test::bind;
using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The style sheet of a page with no body margin, where the element with the
// id "play" is black, and white while it has :hover.
std::string hover_sheet(const std::string& play) {
    return "body { margin: 0 }\n"
           "#play { width: 100px; height: 50px; background-color: #000; " +
           play +
           " }\n"
           "#play:hover { background-color: #fff }";
}

// A settings screen with one range whose value is `volume`. Without a
// transform, the range is at x 10 to 139 and y 10 to 26, and a press at x 60
// gives the value 37.
InputFixture range_screen(TestHost& host, double& volume, std::string_view transform) {
    return {host,
            R"(<body data-model="settings">)"
            R"(<input id="volume" type="range" data-value="volume"></body>)",
            "body { display: flex }\n#volume { transform: " + std::string(transform) + " }",
            [&](rkui_context* context) {
                rkui_model settings = 0;
                CHECK(rkui_model_create(context, "settings", 8, &settings) == RKUI_OK);
                bind(context, settings, "volume", RKUI_BINDING_DOUBLE, &volume,
                     RKUI_BINDING_WRITABLE);
            }};
}

} // namespace

TEST_CASE("a pointer over a translated element hits the element at its drawn place") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("transform: translate(200px, 100px)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(250.0F, 120.0F) == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("a pointer over the place of a translated element before its transform misses it") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("transform: translate(200px, 100px)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(20.0F, 20.0F) == 0);

    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("a rotated element is hit inside its turned box and missed at its old corners") {
    TestHost host;
    // A square at (100, 100) to (200, 200) that turns 45 degrees around its
    // center: it is a diamond with corners 70.7 px from the center.
    const InputFixture screen(
        host, R"(<div id="play"></div>)",
        hover_sheet("height: 100px; margin: 100px; transform: rotate(45deg)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(150.0F, 85.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(105.0F, 105.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("a scaled element is hit in all of its larger box") {
    TestHost host;
    // The box (100, 100) to (200, 150) grows around its center (150, 125)
    // to (50, 75) to (250, 175).
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("margin: 100px; transform: scale(2)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(60.0F, 80.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(45.0F, 80.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("the hit test of a transformed element uses its transform origin") {
    TestHost host;
    // Around its top left corner, the box (100, 100) to (200, 150) grows
    // to (100, 100) to (300, 200).
    const InputFixture screen(
        host, R"(<div id="play"></div>)",
        hover_sheet("margin: 100px; transform-origin: 0 0; transform: scale(2)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(280.0F, 190.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(60.0F, 80.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("the hit test of a child uses its own transform after the transform of its parent") {
    TestHost host;
    // The child box (100, 100) to (150, 120) grows from its top left corner
    // to (100, 100) to (200, 140). The parent then turns it 90 degrees
    // around (150, 150) to (160, 100) to (200, 200).
    const InputFixture screen(
        host, R"(<div id="frame"><div id="play"></div></div>)",
        "body { margin: 0 }\n"
        "#frame { width: 100px; height: 100px; margin: 100px; transform: rotate(90deg) }\n"
        "#play { width: 50px; height: 20px; background-color: #000; transform-origin: 0 0; "
        "transform: scale(2) }\n"
        "#play:hover { background-color: #fff }\n"
        "#frame:hover { color: #fff }");
    REQUIRE(screen.ok());

    CHECK(screen.move(180.0F, 190.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("frame", "color") == "rgb(255, 255, 255)");

    CHECK(screen.move(120.0F, 110.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("frame", "color") == "rgb(255, 255, 255)");
}

TEST_CASE("an element centered with translate(-50%, -50%) is hit where it is drawn") {
    TestHost host;
    // The box (400, 300) to (600, 400) moves back by half of its size to
    // (300, 250) to (500, 350).
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("width: 200px; height: 100px; margin: 300px 0 0 50%; "
                                          "transform: translate(-50%, -50%)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(310.0F, 260.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(550.0F, 380.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("the transform of an inline element does not move the hit test of its children") {
    TestHost host;
    // A transform does not apply to an inline box (CSS Transforms 1), so
    // paint draws the button at its place in the line.
    const InputFixture screen(
        host, R"(<div><span id="line"><button id="play"></button></span></div>)",
        hover_sheet("padding: 0; border: 0") + "\n#line { transform: translate(300px, 0) }");
    REQUIRE(screen.ok());
    const rkui_element_layout box = screen.layout("play");

    CHECK(screen.move(box.border_box.x + 10.0F, box.border_box.y + 10.0F) == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("an element with a transform that has no inverse and its children get no hit") {
    TestHost host;
    // scale(0), scale(0, 1) and scale(1, 0) draw the box on one point or on
    // one line.
    // The pointer then goes through to the element under them.
    for (const char* flat : {"scale(0)", "scale(0, 1)", "scale(1, 0)"}) {
        const InputFixture screen(host,
                                  R"(<div id="back"><div id="play"><p id="kid"></p></div></div>)",
                                  "body { margin: 0 }\n"
                                  "#back { width: 200px; height: 100px }\n"
                                  "#play { width: 100px; height: 100px; transform: " +
                                      std::string(flat) +
                                      " }\n"
                                      "#kid { width: 100px; height: 100px; margin: 0 }\n"
                                      "#back:hover { color: #fff }\n"
                                      "#play:hover { background-color: #fff }\n"
                                      "#kid:hover { background-color: #fff }");
        REQUIRE(screen.ok());

        CHECK(screen.move(50.0F, 50.0F) == 1);

        CHECK(screen.computed("back", "color") == "rgb(255, 255, 255)");
        CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
        CHECK(screen.computed("kid", "background-color") == "rgba(0, 0, 0, 0)");
    }
}

TEST_CASE("the hit test uses the transform of a transition at its current time") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("transition: transform 1s linear") +
                                  "\n#play.moved { transform: translate(200px, 0) }");
    REQUIRE(screen.ok());
    const std::string_view moved = "moved";
    REQUIRE(rkui_element_add_class(screen.get(), screen.element("play"), moved.data(),
                                   moved.size()) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    // Half of the time: the box is at (100, 0) to (200, 50).
    REQUIRE(rkui_update(screen.get(), 0.5F) == RKUI_OK);

    CHECK(screen.move(150.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(50.0F, 20.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("where a transformed element and a sibling overlap, the one drawn last gets the hit") {
    TestHost host;
    // A transform makes a stacking context, which paints after the boxes in
    // the flow, as in Chrome: the transformed element is on top.
    const InputFixture below(host, R"(<div id="first"></div><div id="second"></div>)",
                             "body { margin: 0 }\n"
                             "div { width: 100px; height: 50px }\n"
                             "#first { transform: translate(0, 30px) }\n"
                             "div:hover { color: #fff }");
    REQUIRE(below.ok());
    CHECK(below.move(20.0F, 60.0F) == 1);
    CHECK(below.computed("first", "color") == "rgb(255, 255, 255)");
    CHECK(below.computed("second", "color") == "rgb(0, 0, 0)");

    const InputFixture above(host, R"(<div id="first"></div><div id="second"></div>)",
                             "body { margin: 0 }\n"
                             "div { width: 100px; height: 50px }\n"
                             "#second { transform: translate(0, -30px) }\n"
                             "div:hover { color: #fff }");
    REQUIRE(above.ok());
    CHECK(above.move(20.0F, 30.0F) == 1);
    CHECK(above.computed("second", "color") == "rgb(255, 255, 255)");
    CHECK(above.computed("first", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("a press in the turned box of a rotated element gives it :active") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="play"></div>)",
        hover_sheet("height: 100px; margin: 100px; transform: rotate(45deg)") +
            "\n#play:active { color: #fff }");
    REQUIRE(screen.ok());

    (void)screen.move(150.0F, 85.0F);
    CHECK(screen.press() == 1);
    CHECK(screen.computed("play", "color") == "rgb(255, 255, 255)");
    CHECK(screen.release() == 1);

    (void)screen.move(105.0F, 105.0F);
    CHECK(screen.press() == 0);
    CHECK(screen.computed("play", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("a range under a transform takes its value along its own drawn track") {
    TestHost host;
    double moved = 50.0;
    const InputFixture translated = range_screen(host, moved, "translate(100px, 50px)");
    REQUIRE(translated.ok());
    (void)translated.move(160.0F, 68.0F);
    (void)translated.press();
    CHECK(moved == 37.0);

    // Turned 90 degrees around its center (74.5, 18), the track goes down
    // the screen: x 60 of the track is at y 3.5.
    double turned = 50.0;
    const InputFixture vertical = range_screen(host, turned, "rotate(90deg)");
    REQUIRE(vertical.ok());
    (void)vertical.move(74.5F, 3.5F);
    (void)vertical.press();
    CHECK(turned == 37.0);
    (void)vertical.move(74.5F, 200.0F);
    CHECK(turned == 100.0);
}

TEST_CASE("a range that gets a transform with no inverse during a drag keeps its value") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen = range_screen(host, volume, "none");
    REQUIRE(screen.ok());
    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();
    REQUIRE(volume == 37.0);
    const std::string_view name = "style";
    const std::string_view scale_zero = "transform: scale(0)";
    REQUIRE(rkui_element_set_attribute(screen.get(), screen.element("volume"), name.data(),
                                       name.size(), scale_zero.data(),
                                       scale_zero.size()) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    (void)screen.move(100.0F, 18.0F);

    CHECK(volume == 37.0);
}

TEST_CASE("a mirrored element is hit in its drawn box") {
    TestHost host;
    // scale(-1, 2) around the center (150, 125) draws the box (100, 100) to
    // (200, 150) at (100, 75) to (200, 175).
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              hover_sheet("margin: 100px; transform: scale(-1, 2)"));
    REQUIRE(screen.ok());

    CHECK(screen.move(110.0F, 80.0F) == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("a transformed img on a line is hit where it is drawn") {
    TestHost host;
    // An img is a replaced element: one box on the line, which takes its
    // transform, as an inline-block does.
    const InputFixture screen(host, R"(<p><img id="play"></p>)",
                              hover_sheet("transform: translate(200px, 0)") + "\np { margin: 0 }");
    REQUIRE(screen.ok());
    const rkui_element_layout box = screen.layout("play");

    CHECK(screen.move(box.border_box.x + 210.0F, box.border_box.y + 10.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(box.border_box.x + 10.0F, box.border_box.y + 10.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("a turned range in a moved parent takes its value along its drawn track") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen(
        host,
        R"(<body data-model="settings"><div id="panel">)"
        R"(<input id="volume" type="range" data-value="volume"></div></body>)",
        "#panel { transform: translate(100px, 50px) }\n#volume { transform: rotate(90deg) }",
        [&](rkui_context* context) {
            rkui_model settings = 0;
            CHECK(rkui_model_create(context, "settings", 8, &settings) == RKUI_OK);
            bind(context, settings, "volume", RKUI_BINDING_DOUBLE, &volume, RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    // The range turns around its center, then the parent moves it. The
    // track place 50 px from the left edge of the range, which gives 37, is
    // 14.5 px before the center, so it is 14.5 px above the center on the
    // screen.
    const rkui_rect box = screen.layout("volume").border_box;
    const float center_x = box.x + (box.width / 2.0F);
    const float center_y = box.y + (box.height / 2.0F);

    (void)screen.move(center_x + 100.0F, center_y - 14.5F + 50.0F);
    (void)screen.press();

    CHECK(volume == 37.0);
}
