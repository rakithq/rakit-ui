// Tests of keyboard and gamepad input through the C API: focus, :focus,
// navigation, accept and back.
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstdint>
#include <string>
#include <string_view>

using rakit::test::CallRecorder;
using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// Buttons of 100 x 40 px in a column, with no gaps, and a :focus color.
constexpr std::string_view column_css = "body { margin: 0 }\n"
                                        "button { display: block; width: 100px; height: 40px;"
                                        " border: 0; padding: 0; background-color: #000 }\n"
                                        "button:focus { background-color: #fff }";

// Moves the focus and gives the used flag.
std::uint32_t navigate(const InputFixture& screen, rkui_nav_direction direction) {
    std::uint32_t used = 7;
    CHECK(rkui_navigate(screen.get(), direction, &used) == RKUI_OK);
    return used;
}

// The element with the focus.
rkui_element focus(const InputFixture& screen) {
    rkui_element element = 7;
    CHECK(rkui_get_focus(screen.get(), &element) == RKUI_OK);
    return element;
}

} // namespace

TEST_CASE("down with no focus gives the focus and :focus to the top button") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button><button id="quit"></button>)x",
                              column_css);
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK(focus(screen) == screen.element("play"));
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("quit", "background-color") == "rgb(0, 0, 0)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("down and up move the focus in a column, and the focus stays at the end") {
    TestHost host;
    const InputFixture screen(
        host, R"x(<button id="a"></button><button id="b"></button><button id="c"></button>)x",
        column_css);
    REQUIRE(screen.ok());
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("c"));

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 0);
    CHECK(focus(screen) == screen.element("c"));

    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(screen.computed("b", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("c", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("left and right move the focus in a grid, and down goes to the next row") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="grid"><button id="a"></button><button id="b"></button>)x"
                              R"x(<button id="c"></button><button id="d"></button></div>)x",
                              "body { margin: 0 }\n"
                              "#grid { display: flex; flex-wrap: wrap; width: 220px }\n"
                              "button { width: 100px; height: 40px; margin: 5px; border: 0 }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_RIGHT) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(navigate(screen, RKUI_NAV_RIGHT) == 0);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("d"));
    CHECK(navigate(screen, RKUI_NAV_LEFT) == 1);
    CHECK(focus(screen) == screen.element("c"));
    CHECK(navigate(screen, RKUI_NAV_LEFT) == 0);
    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("next and previous follow tabindex order, then document order, and wrap") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b" tabindex="2"></button>)x"
                              R"x(<div id="c" tabindex="0"></div><button id="d" tabindex="1">)x"
                              R"x(</button><button id="e" tabindex="-1"></button>)x",
                              column_css);
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("d"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("a"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("c"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("d"));

    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 1);
    CHECK(focus(screen) == screen.element("c"));
    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 1);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("previous with no focus gives the focus to the last element in focus order") {
    TestHost host;
    const InputFixture screen(
        host, R"x(<button id="a" tabindex="1"></button><button id="b"></button>)x", column_css);
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 1);

    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE("next with one element only keeps the focus there and does not use the event") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x", column_css);
    REQUIRE(screen.ok());
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);

    CHECK(navigate(screen, RKUI_NAV_NEXT) == 0);
    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 0);

    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("navigation skips tabindex -1, disabled buttons and elements with no box") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b" tabindex="-1"></button>)x"
                              R"x(<button id="c" disabled></button><button id="d" )x"
                              R"x(style="display: none"></button><div id="e"></div>)x"
                              R"x(<button id="f"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("f"));

    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 1);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("an element with tabindex -1 can get the focus from the host and the pointer") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button><div id="b" tabindex="-1"></div>)x",
                              std::string(column_css) + "\n#b { height: 40px }");
    REQUIRE(screen.ok());

    CHECK(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    CHECK(focus(screen) == 0);

    screen.click(10.0F, 50.0F);
    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE("a tabindex value follows the HTML rules for integers") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="a" tabindex=" +2x"></div><div id="b" tabindex="1">)x"
                              R"x(</div><div id="c" tabindex="x"></div><div id="d" )x"
                              R"x(tabindex="-"></div><div id="e" tabindex="2147483648"></div>)x"
                              R"x(<div id="f" tabindex="0"></div><div id="g" )x"
                              R"x(tabindex="2147483647"></div><div id="h" tabindex="-0"></div>)x"
                              R"x(<div id="i" tabindex="3000000000"></div><div id="j" )x"
                              R"x(tabindex="-2147483649"></div><div id="k" )x"
                              R"x(tabindex="-2147483648"></div>)x",
                              "body { margin: 0 } div { height: 10px }");
    REQUIRE(screen.ok());
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("a"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("g"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("f"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("h"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(rkui_set_focus(screen.get(), screen.element("c")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("d")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("e")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("i")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("j")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("k")) == RKUI_OK);
}

TEST_CASE("-rk-nav properties move the focus to the element with their id") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b"></button>)x"
                              R"x(<button id="c"></button><div id="d" tabindex="-1"></div>)x",
                              std::string(column_css) +
                                  "\n#a { -rk-nav-down: #c; -rk-nav-up: #d; -rk-nav-right: #b }"
                                  "\n#d { height: 40px }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("c"));

    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    CHECK(focus(screen) == screen.element("d"));

    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_RIGHT) == 1);
    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE("-rk-nav with an element that cannot get the focus uses the automatic choice") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b"></button>)x"
                              R"x(<button id="c" disabled></button><p id="p"></p>)x",
                              std::string(column_css) +
                                  "\n#a { -rk-nav-down: #c; -rk-nav-up: #p; -rk-nav-left: #x }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_UP) == 0);
    CHECK(navigate(screen, RKUI_NAV_LEFT) == 0);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE(
    "-rk-nav uses the first element with the id, and the focused element itself does not move") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b"></button>)x"
                              R"x(<button id="b"></button>)x",
                              std::string(column_css) +
                                  "\n#a { -rk-nav-up: #a; -rk-nav-down: #b }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_UP) == 0);
    CHECK(focus(screen) == screen.element("a"));
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE(":focus applies to the focused element only, not to its parents") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="box"><button id="a"></button></div>)x",
                              std::string(column_css) +
                                  "\n:focus { color: #f00 } div { color: #00f }");
    REQUIRE(screen.ok());
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK(screen.computed("a", "color") == "rgb(255, 0, 0)");
    CHECK(screen.computed("box", "color") == "rgb(0, 0, 255)");
}

TEST_CASE("the focus goes away at the next update when its element loses its box") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + "\n#a:focus { display: none }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(focus(screen) == screen.element("a"));

    CHECK(screen.computed("a", "display") == "block");
    CHECK(focus(screen) == 0);
    CHECK(screen.computed("b", "display") == "block");
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    CHECK(rkui_element_get_layout(screen.get(), screen.element("a"), &layout) == RKUI_OK);
    CHECK(layout.has_box == 1);
}

TEST_CASE("accept gives :active to the focused element only and clicks it at the release") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="menu" data-on-click="menu()"><button id="a" )x"
                              R"x(data-on-click="start(1)"></button></div>)x",
                              std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    screen.record("menu", calls);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(screen.computed("a", "color") == "rgb(255, 0, 0)");
    CHECK(screen.computed("menu", "color") == "rgb(0, 0, 0)");
    CHECK(calls.lines.empty());

    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 1);
    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "start(1)");
    CHECK(calls.element == screen.element("a"));
    CHECK(screen.computed("a", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("accept clicks the nearest parent with data-on-click of any focused element") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div data-on-click="open('map')"><div id="tile" tabindex="0">)x"
                              R"x(</div></div>)x",
                              "div { height: 40px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("open", calls);
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);

    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "open('map')");
}

TEST_CASE("accept with no focus is not used and clicks nothing") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a" data-on-click="start()"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);

    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(calls.lines.empty());
}

TEST_CASE("accept does not click when the focus moved during the press") {
    TestHost host;
    const InputFixture screen(
        host,
        R"x(<button id="a" data-on-click="start()"></button><button id="b" data-on-click="quit()">)x"
        R"x(</button>)x",
        std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    screen.record("quit", calls);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);

    CHECK(used == 1);
    CHECK(calls.lines.empty());
    CHECK(screen.computed("a", "color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("b", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("a second accept press while it is held and a release with no press change nothing") {
    TestHost host;
    const InputFixture screen(
        host, R"x(<button id="a" data-on-click="start()"></button><button id="b"></button>)x",
        column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 1);

    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);

    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "start()");
}

TEST_CASE("a pointer press while accept is held stops the accept, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="menu"><button id="a" data-on-click="start()">)x"
                              R"x(</button></div>)x",
                              std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    (void)screen.move(10.0F, 10.0F);
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, true);
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, false);

    CHECK(screen.computed("a", "color") == "rgb(0, 0, 0)");
    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(calls.lines.empty());
}

TEST_CASE("a click while accept is held calls the function once") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a" data-on-click="start()"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    screen.click(10.0F, 10.0F);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK(calls.lines.size() == 1);
}

TEST_CASE("back calls the data-on-back function of the focused element or its nearest parent") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="settings" data-on-back="close('settings', 2)">)x"
                              R"x(<div><button id="a"></button></div></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("close", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 1);
    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "close('settings', 2)");
    CHECK(calls.element == screen.element("settings"));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("back with no data-on-back is not used, so the game can use it") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a" data-on-click="start()"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 0);
    CHECK(calls.lines.empty());
}

TEST_CASE("back with no focus goes to body of the top document") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<html data-on-back="quit()"><body data-on-back="pause()">)x"
                              R"x(<button id="a"></button></body></html>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("pause", calls);
    screen.record("quit", calls);

    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 1);
    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "pause()");
}

TEST_CASE("back with no focus and no body goes to the top-level elements in order") {
    TestHost host;
    const InputFixture screen(
        host, R"x(<div data-on-back="pause()"><p></p></div><div data-on-back="quit()"></div>)x",
        "");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("pause", calls);

    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    REQUIRE(calls.lines.size() == 1);
}

TEST_CASE("back calls an unknown function with an error, and the event is still used") {
    TestHost host;
    const InputFixture screen(host, R"x(<body data-on-back="close()"></body>)x", "");
    REQUIRE(screen.ok());

    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 1);
    CHECK(host.diagnostics.text().contains("'close' is not registered"));
}

TEST_CASE("a data-on-back value that is not a valid call gives a warning at load") {
    TestHost host;
    const InputFixture screen(host, R"x(<body data-on-back="close("></body>)x", "");
    REQUIRE(screen.ok());

    CHECK(host.diagnostics.text().contains("the data-on-back value is not valid"));
    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);
    CHECK(used == 0);
}

TEST_CASE("an element with data-on-click and data-on-back keeps both calls") {
    TestHost host;
    const InputFixture screen(
        host, R"x(<button id="a" data-on-back="close()" data-on-click="start()"></button>)x",
        column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    screen.record("close", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    REQUIRE(calls.lines.size() == 2);
    CHECK(calls.lines[0] == "close()");
    CHECK(calls.lines[1] == "start()");
}

TEST_CASE("a primary press gives the focus to the nearest element that can get it") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"><span id="label">Play</span></button>)x"
                              R"x(<div id="plain"></div>)x",
                              std::string(column_css) + "\n#plain { height: 40px }");
    REQUIRE(screen.ok());

    (void)screen.move(10.0F, 10.0F);
    (void)screen.press();
    CHECK(focus(screen) == screen.element("a"));
    (void)screen.release();

    (void)screen.move(10.0F, 50.0F);
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, true);
    CHECK(focus(screen) == screen.element("a"));
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, false);

    (void)screen.press();
    CHECK(focus(screen) == 0);
    (void)screen.release();
}

TEST_CASE("a press outside all documents takes the focus away") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x", column_css);
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    (void)screen.move(900.0F, 10.0F);
    (void)screen.press();

    CHECK(focus(screen) == 0);
}

TEST_CASE("set focus rejects bad handles and elements that cannot get the focus") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><p id="p"></p><button id="off" )x"
                              R"x(disabled></button><button id="gone" style="display: none">)x"
                              R"x(</button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(rkui_set_focus(nullptr, screen.element("a")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("p")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("off")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), screen.element("gone")) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_focus(screen.get(), (screen.element("a") ^ (std::uint64_t{1} << 63U))) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("the input functions reject a null context and bad values") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x", column_css);
    REQUIRE(screen.ok());
    std::uint32_t used = 7;
    CHECK(rkui_navigate(nullptr, RKUI_NAV_DOWN, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    used = 7;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_PREVIOUS + 1, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    used = 7;
    CHECK(rkui_accept(nullptr, 1, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_accept(screen.get(), 2, nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    used = 7;
    CHECK(rkui_back(nullptr, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    rkui_element element = 7;
    CHECK(rkui_get_focus(nullptr, &element) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(element == 0);
    CHECK(rkui_get_focus(screen.get(), nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_DOWN, nullptr) == RKUI_OK);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("unloading the document of the focus takes the focus away") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a" data-on-click="start()"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    CHECK(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);

    CHECK(focus(screen) == 0);
    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(calls.lines.empty());
}

TEST_CASE("with no focus, navigation starts in the top document and then stays in its document") {
    TestHost host;
    host.files.add("hud.html",
                   R"x(<link rel="stylesheet" href="menu.css"><button id="h"></button>)x"
                   R"x(<button id="h2"></button>)x");
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    rkui_document hud = 0;
    REQUIRE(rkui_document_load(screen.get(), "hud.html", 8, &hud) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_element hud_button = 0;
    REQUIRE(rkui_document_find_element_by_id(screen.get(), hud, "h", 1, &hud_button) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == hud_button);

    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("b"));
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("with no focus, navigation tries the next document when the top one has no element") {
    TestHost host;
    host.files.add("hud.html", R"x(<p>Score</p>)x");
    const InputFixture screen(host, R"x(<button id="a"></button>)x", column_css);
    REQUIRE(screen.ok());
    rkui_document hud = 0;
    REQUIRE(rkui_document_load(screen.get(), "hud.html", 8, &hud) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("a"));
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("a"));
}

TEST_CASE("a :focus rule gives its var() warning at load") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x",
                              "button:focus { color: var(--missing) }");
    REQUIRE(screen.ok());

    CHECK(host.diagnostics.text().contains("--missing"));
}

TEST_CASE("a :focus:hover rule gives its var() warning at load") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x",
                              "button:focus:hover { color: var(--missing) }");
    REQUIRE(screen.ok());

    CHECK(host.diagnostics.text().contains("--missing"));
}

TEST_CASE("-rk-nav uses only the first element with the id, also when it cannot get the focus") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a"></button><button id="b"></button>)x"
                              R"x(<button id="c"></button><button id="c" disabled></button>)x"
                              R"x(<button id="d" disabled></button><button id="d"></button>)x",
                              std::string(column_css) + "\n#a { -rk-nav-down: #d }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE("a second accept press after the focus moved keeps the first target") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a" data-on-click="start()"></button>)x"
                              R"x(<button id="b" data-on-click="quit()"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    screen.record("quit", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK(calls.lines.empty());
}

TEST_CASE("back with no focus goes to the body of the document that was loaded last") {
    TestHost host;
    host.files.add("pause.html", R"x(<body data-on-back="resume()"></body>)x");
    const InputFixture screen(host, R"x(<body data-on-back="pause()"></body>)x", "");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("pause", calls);
    screen.record("resume", calls);
    rkui_document pause = 0;
    REQUIRE(rkui_document_load(screen.get(), "pause.html", 10, &pause) == RKUI_OK);

    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    REQUIRE(calls.lines.size() == 1);
    CHECK(calls.lines[0] == "resume()");
}

TEST_CASE("back with no focus and no body does not go to elements inside the top-level ones") {
    TestHost host;
    const InputFixture screen(host, R"x(<div><p data-on-back="pause()"></p></div>)x", "");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("pause", calls);

    std::uint32_t used = 7;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 0);
    CHECK(calls.lines.empty());
}

TEST_CASE("a press in an element gives the focus to its nearest parent that can get it") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="card" tabindex="0"><div id="inner"></div></div>)x",
                              "body { margin: 0 } #inner { height: 40px }");
    REQUIRE(screen.ok());

    screen.click(10.0F, 10.0F);

    CHECK(focus(screen) == screen.element("card"));
}

TEST_CASE("moving the focus away and back during an accept press does not click") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<button id="a" data-on-click="start()"></button>)x"
                              R"x(<button id="b"></button>)x",
                              std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(screen.computed("a", "color") == "rgb(0, 0, 0)");
    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);

    CHECK(used == 1);
    CHECK(calls.lines.empty());
}

TEST_CASE("spatial navigation never gives the focus to html or body, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<html tabindex="0"><body tabindex="0"><button id="a">)x"
                              R"x(</button><button id="b"></button></body></html>)x",
                              column_css);
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(focus(screen) == screen.element("a"));
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    CHECK(focus(screen) == screen.element("b"));
}

TEST_CASE("the accept key :active stays when a pointer press ends on the same element") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="menu"><button id="a"></button></div>)x",
                              std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    (void)screen.move(10.0F, 10.0F);
    (void)screen.press();
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    (void)screen.release();

    CHECK(screen.computed("a", "color") == "rgb(255, 0, 0)");
    CHECK(screen.computed("menu", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("the pointer :active stays when the accept key ends during a pointer press") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="menu"><button id="a"></button></div>)x",
                              std::string(column_css) + "\n:active { color: #f00 }");
    REQUIRE(screen.ok());
    (void)screen.move(10.0F, 10.0F);
    (void)screen.press();
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);

    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK(screen.computed("a", "color") == "rgb(255, 0, 0)");
    CHECK(screen.computed("menu", "color") == "rgb(255, 0, 0)");
}

TEST_CASE("a second accept release after a full press is not used") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x", column_css);
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    std::uint32_t used = 7;
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);

    CHECK(used == 0);
}

// Chrome 158 with autofocus on "m" gives q for Tab and p for Shift+Tab.
TEST_CASE("next and previous from a tabindex -1 element go on in document order, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="p" tabindex="1"></div><div id="m" tabindex="-1">)x"
                              R"x(</div><div id="q" tabindex="2"></div><div id="z" )x"
                              R"x(tabindex="0"></div>)x",
                              "body { margin: 0 } div { height: 10px }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("m")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("q"));

    CHECK(rkui_set_focus(screen.get(), screen.element("m")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_PREVIOUS) == 1);
    CHECK(focus(screen) == screen.element("p"));
}

TEST_CASE("next and previous from a last tabindex -1 element wrap in focus order") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="p" tabindex="1"></div><div id="z" tabindex="0">)x"
                              R"x(</div><div id="m" tabindex="-1"></div>)x",
                              "body { margin: 0 } div { height: 10px }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("m")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    CHECK(focus(screen) == screen.element("p"));
}
