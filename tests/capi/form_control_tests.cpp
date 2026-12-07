// Tests of the form controls: input elements of type checkbox, range and
// text, label, and the two-way binding of data-value.
#include "binding_fixture.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::CallRecorder;
using rakit::test::InputFixture;
using rakit::test::SlotList;
using rakit::test::TestHost;

namespace {

// The solid rectangles of the draw list after an update, one line each:
// "x y width height rrggbbaa", in draw order.
std::string rectangles(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        if (draw.material != RKUI_MATERIAL_SOLID) {
            continue;
        }
        for (std::uint32_t index = 0; index < draw.index_count; index += 6) {
            const auto* indices = static_cast<const std::uint16_t*>(list.indices);
            const std::uint32_t first = draw.vertex_offset + indices[draw.index_offset + index];
            const rkui_vertex& top_left = list.vertices[first];
            const rkui_vertex& bottom_right = list.vertices[first + 2];
            std::array<char, 96> line{};
            std::snprintf(line.data(), line.size(), "%g %g %g %g %02x%02x%02x%02x\n",
                          static_cast<double>(top_left.x), static_cast<double>(top_left.y),
                          static_cast<double>(bottom_right.x - top_left.x),
                          static_cast<double>(bottom_right.y - top_left.y), top_left.color[0],
                          top_left.color[1], top_left.color[2], top_left.color[3]);
            text += line.data();
        }
    }
    return text;
}

// The lines of a recorder, joined with spaces, for a compare that prints
// what it got.
std::string joined(const CallRecorder& calls) {
    std::string text;
    for (const std::string& line : calls.lines) {
        text += text.empty() ? line : " " + line;
    }
    return text;
}

// Makes a model with the name `name`.
rkui_model model(rkui_context* context, std::string_view name) {
    rkui_model made = 0;
    CHECK(rkui_model_create(context, name.data(), name.size(), &made) == RKUI_OK);
    return made;
}

// A settings screen with one range at x 10 to 139 whose value is `volume`.
InputFixture range_screen(TestHost& host, double& volume, std::string_view attributes = "") {
    return InputFixture(host,
                        R"(<body data-model="settings"><input id="volume" type="range" )" +
                            std::string(attributes) + R"( data-value="volume"></body>)",
                        "body { display: flex }", [&](rkui_context* context) {
                            bind(context, model(context, "settings"), "volume", RKUI_BINDING_DOUBLE,
                                 &volume, RKUI_BINDING_WRITABLE);
                        });
}

} // namespace

TEST_CASE("a checkbox has the size and the margins of a Chrome checkbox") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)", "");
    REQUIRE(screen.ok());

    const rkui_element_layout box = screen.layout("box");
    CHECK(box.border_box.x == 12.0F);
    CHECK(box.border_box.width == 13.0F);
    CHECK(box.border_box.height == 13.0F);
    CHECK(box.margin.top == 3.0F);
    CHECK(box.margin.right == 3.0F);
    CHECK(box.margin.bottom == 3.0F);
    CHECK(box.margin.left == 4.0F);
}

TEST_CASE("a click on a checkbox toggles :checked, and a checked attribute checks it at first") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="box" type="checkbox">)"
                              R"(<input id="on" type="checkbox" checked></body>)",
                              "input { background-color: #000 }\n"
                              "input:checked { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "background-color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("on", "background-color") == "rgb(255, 255, 255)");

    screen.click(15.0F, 15.0F);
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");

    screen.click(15.0F, 15.0F);
    CHECK(screen.computed("box", "background-color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("on", "background-color") == "rgb(255, 255, 255)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a checkbox can get the focus, and the accept key toggles it") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "input:checked { background-color: #fff }");
    REQUIRE(screen.ok());
    std::uint32_t used = 7;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);
    CHECK(used == 1);

    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);

    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("data-value checks a checkbox when its bound value is true, at each update") {
    TestHost host;
    bool subtitles = false;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input id="box" type="checkbox" checked data-value="subtitles">)"
                              R"(</body>)",
                              "input:checked { background-color: #fff }",
                              [&](rkui_context* context) {
                                  bind(context, model(context, "settings"), "subtitles",
                                       RKUI_BINDING_BOOLEAN, &subtitles);
                              });
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");

    subtitles = true;
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");

    subtitles = false;
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(rakit::test::same(host.diagnostics.text(), ""));
}

TEST_CASE("a checkbox that the player toggled keeps its state when other bindings change") {
    TestHost host;
    std::int32_t score = 1;
    const InputFixture screen(
        host,
        R"(<body data-model="game"><input id="box" type="checkbox">)"
        R"(<div title="{{score}}"></div></body>)",
        "input:checked { background-color: #fff }", [&](rkui_context* context) {
            bind(context, model(context, "game"), "score", RKUI_BINDING_INT32, &score);
        });
    REQUIRE(screen.ok());
    screen.click(15.0F, 15.0F);
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");

    score = 2;

    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("a click on a checkbox with data-value writes its writable boolean at once") {
    TestHost host;
    bool subtitles = false;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input id="box" type="checkbox" data-value="subtitles"></body>)",
                              "input:checked { background-color: #fff }",
                              [&](rkui_context* context) {
                                  bind(context, model(context, "settings"), "subtitles",
                                       RKUI_BINDING_BOOLEAN, &subtitles, RKUI_BINDING_WRITABLE);
                              });
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);
    CHECK(subtitles);
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");

    subtitles = false;
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a checkbox whose bound value is not writable does not change, with one warning") {
    TestHost host;
    bool subtitles = false;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input id="box" type="checkbox" data-value="subtitles"></body>)",
                              "input:checked { background-color: #fff }",
                              [&](rkui_context* context) {
                                  bind(context, model(context, "settings"), "subtitles",
                                       RKUI_BINDING_BOOLEAN, &subtitles);
                              });
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);
    screen.click(15.0F, 15.0F);
    screen.click(15.0F, 15.0F);

    CHECK(!subtitles);
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(rakit::test::same(host.diagnostics.text(),
                            "warning menu.html:1:112 the player cannot change 'subtitles' in the "
                            "model 'settings': its binding needs RKUI_BINDING_WRITABLE\n"));
}

TEST_CASE("data-value cannot write a value of a data-for item: a click warns and changes nothing") {
    TestHost host;
    SlotList slots{.names = {"one"}, .levels = {0}};
    const InputFixture screen(
        host,
        R"(<body data-model="game"><div data-for="slot in slots">)"
        R"(<input id="box" type="checkbox" data-value="slot.level"></div></body>)",
        "input:checked { background-color: #fff }", [&](rkui_context* context) {
            bind_list(context, model(context, "game"), "slots", slots.binding());
        });
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);
    screen.click(15.0F, 15.0F);

    CHECK(slots.levels[0] == 0);
    CHECK(rakit::test::same(host.diagnostics.text(),
                            "warning menu.html:1:138 the player cannot change 'slot.level': the "
                            "library cannot write a value of a data-for item\n"));
}

TEST_CASE("data-value that is not the name of a value, or not on an input, warns at load") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input type="checkbox" data-value="a == 1">)"
                              R"(<div data-value="volume"></div></body>)",
                              "");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(
        host.diagnostics.text(),
        "warning menu.html:1:103 the data-value value is not valid: expected the name of a "
        "value, such as audio.volume\n"
        "warning menu.html:1:128 data-value has an effect only on an input element\n"
        "error menu.html:1:58 the model 'settings' is not registered\n"));
}

TEST_CASE("code cannot set or remove data-value, as other binding attributes") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)", "");
    REQUIRE(screen.ok());

    CHECK(rkui_element_set_attribute(screen.get(), screen.element("box"), "data-value", 10, "a",
                                     1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_remove_attribute(screen.get(), screen.element("box"), "DATA-VALUE", 10) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("a disabled checkbox does not toggle and cannot get the focus") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox" disabled></body>)",
                              "input:checked { background-color: #fff }\n"
                              "input:disabled { color: #f00 }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "color") == "rgb(255, 0, 0)");

    screen.click(15.0F, 15.0F);
    std::uint32_t used = 7;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);

    CHECK(used == 0);
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE("a checkbox draws a frame, and a filled square with a white center when checked") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    CHECK(rakit::test::same(rectangles(screen.get()), "12 11 13 13 ffffffff\n"
                                                      "12 11 13 1 767676ff\n"
                                                      "12 23 13 1 767676ff\n"
                                                      "12 12 1 11 767676ff\n"
                                                      "24 12 1 11 767676ff\n"));

    screen.click(15.0F, 15.0F);

    CHECK(rakit::test::same(rectangles(screen.get()), "12 11 13 13 0075ffff\n"
                                                      "16 15 5 5 ffffffff\n"));
}

TEST_CASE("a range has the size and the margins of a Chrome range") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="volume" type="range"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    const rkui_element_layout box = screen.layout("volume");
    CHECK(box.border_box.x == 10.0F);
    CHECK(box.border_box.y == 10.0F);
    CHECK(box.border_box.width == 129.0F);
    CHECK(box.border_box.height == 16.0F);
}

TEST_CASE("a press on a range sets its value at the pointer, as in Chrome, and writes it") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input id="volume" type="range" data-value="volume"></body>)",
                              "body { display: flex }", [&](rkui_context* context) {
                                  bind(context, model(context, "settings"), "volume",
                                       RKUI_BINDING_DOUBLE, &volume, RKUI_BINDING_WRITABLE);
                              });
    REQUIRE(screen.ok());

    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();

    CHECK(volume == 37.0);
}

TEST_CASE("a range follows the pointer while the primary button is held, and stops at release") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen = range_screen(host, volume);
    REQUIRE(screen.ok());
    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();

    (void)screen.move(70.0F, 300.0F);
    CHECK(volume == 46.0);
    (void)screen.move(500.0F, 18.0F);
    CHECK(volume == 100.0);
    (void)screen.move(-50.0F, 18.0F);
    CHECK(volume == 0.0);
    (void)screen.release();
    (void)screen.move(70.0F, 18.0F);

    CHECK(volume == 0.0);
}

TEST_CASE("left and right change a focused range by one step, and up and down move the focus") {
    TestHost host;
    double volume = 4.0;
    const InputFixture screen = range_screen(host, volume, R"(min="0" max="10" step="2")");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);
    std::uint32_t used = 7;

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(volume == 6.0);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_LEFT, &used) == RKUI_OK);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_LEFT, &used) == RKUI_OK);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_LEFT, &used) == RKUI_OK);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_LEFT, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(volume == 0.0);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_DOWN, &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(volume == 0.0);
}

TEST_CASE("a range keeps its value in min and max and on a step from min, as in HTML") {
    TestHost host;
    double volume = -5.0;
    const InputFixture screen = range_screen(host, volume, R"(min="-5" max="7" step="3")");
    REQUIRE(screen.ok());

    // Steps from min: -5, -2, 1, 4, 7. The middle of the track is 1.
    (void)screen.move(74.5F, 18.0F);
    (void)screen.press();
    CHECK(volume == 1.0);
    (void)screen.move(84.0F, 18.0F);
    CHECK(volume == 1.0);
    (void)screen.move(90.0F, 18.0F);
    CHECK(volume == 4.0);
    (void)screen.move(500.0F, 18.0F);
    CHECK(volume == 7.0);
    (void)screen.release();
}

TEST_CASE("a range with no valid min, max or step uses 0, 100 and 1") {
    TestHost host;
    double volume = 0.0;
    const InputFixture screen =
        range_screen(host, volume, R"(min="x" max="1e999" step="-1" value="2.5")");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);
    CHECK(volume == 1.0);
}

TEST_CASE("step any lets a range take each value, and a key moves it by one hundredth") {
    TestHost host;
    double volume = 0.5;
    const InputFixture screen = range_screen(host, volume, R"(max="1" step="ANY")");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);
    CHECK(volume == 0.51);
    (void)screen.move(18.0F + 11.3F, 18.0F);
    (void)screen.press();
    CHECK(volume > 0.0999);
    CHECK(volume < 0.1001);
}

TEST_CASE("a control writes int32, float and boolean bindings with the nearest value") {
    TestHost host;
    std::int32_t level = 0;
    float gamma = 0.0F;
    std::int32_t shadows = 0;
    const InputFixture screen(
        host,
        R"(<body data-model="settings">)"
        R"(<input id="level" type="range" step="0.5" data-value="level">)"
        R"(<input id="gamma" type="range" data-value="gamma">)"
        R"(<input id="shadows" type="checkbox" data-value="shadows"></body>)",
        "body { display: flex; flex-direction: column }", [&](rkui_context* context) {
            const rkui_model settings = model(context, "settings");
            bind(context, settings, "level", RKUI_BINDING_INT32, &level, RKUI_BINDING_WRITABLE);
            bind(context, settings, "gamma", RKUI_BINDING_FLOAT, &gamma, RKUI_BINDING_WRITABLE);
            bind(context, settings, "shadows", RKUI_BINDING_INT32, &shadows, RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    const rkui_element_layout box = screen.layout("shadows");

    // 2.5 of 100 is at 18 + 2.825 px.
    screen.click(20.825F, 18.0F);
    screen.click(60.0F, 38.0F);
    screen.click(box.border_box.x + 2.0F, box.border_box.y + 2.0F);

    CHECK(level == 3);
    CHECK(gamma == 37.0F);
    CHECK(shadows == 1);
}

TEST_CASE("a value outside the float range writes the largest float") {
    TestHost host;
    float gamma = 0.0F;
    const InputFixture screen(host,
                              R"(<body data-model="settings">)"
                              R"(<input type="range" max="1e300" data-value="gamma"></body>)",
                              "body { display: flex }", [&](rkui_context* context) {
                                  bind(context, model(context, "settings"), "gamma",
                                       RKUI_BINDING_FLOAT, &gamma, RKUI_BINDING_WRITABLE);
                              });
    REQUIRE(screen.ok());

    screen.click(138.0F, 18.0F);

    CHECK(gamma == std::numeric_limits<float>::max());
}

TEST_CASE("a range draws a track, a filled part up to its value and a thumb") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="a" type="range">)"
                              R"(<input id="b" type="range" min="50" max="10"></body>)",
                              "body { display: flex; flex-direction: column }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(rectangles(screen.get()), "10 16 129 4 b2b2b2ff\n"
                                                      "11 17 127 2 efefefff\n"
                                                      "10 16 64.5 4 0075ffff\n"
                                                      "70.5 10 8 16 0075ffff\n"
                                                      "10 36 129 4 b2b2b2ff\n"
                                                      "11 37 127 2 efefefff\n"
                                                      "10 36 8 4 0075ffff\n"
                                                      "14 30 8 16 0075ffff\n"));
}

TEST_CASE("a range with no data-value keeps the value that the player gives it") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="a" type="range" value="10"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    screen.click(74.5F, 18.0F);

    CHECK(rakit::test::same(rectangles(screen.get()), "10 16 129 4 b2b2b2ff\n"
                                                      "11 17 127 2 efefefff\n"
                                                      "10 16 64.5 4 0075ffff\n"
                                                      "70.5 10 8 16 0075ffff\n"));
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("a"), "value", 5, "90", 2) ==
          RKUI_OK);
    CHECK(rakit::test::same(rectangles(screen.get()), "10 16 129 4 b2b2b2ff\n"
                                                      "11 17 127 2 efefefff\n"
                                                      "10 16 64.5 4 0075ffff\n"
                                                      "70.5 10 8 16 0075ffff\n"));
}

TEST_CASE("a checkbox toggle gives click, then input, then change, which data-on-EVENT get") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<body><div data-on-click="clicked()" data-on-input="input()" )html"
        R"html(data-on-change="changed()"><input id="box" type="checkbox"></div></body>)html",
        "body, div { display: flex }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("clicked", calls);
    screen.record("input", calls);
    screen.record("changed", calls);

    screen.click(15.0F, 15.0F);

    CHECK(rakit::test::same(joined(calls), "clicked() input() changed()"));
    CHECK(rakit::test::same(host.diagnostics.text(), ""));
}

TEST_CASE("a range gives input at each change and change at the release, as in Chrome") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen(
        host,
        R"html(<body data-model="settings"><div data-on-input="input(volume)" )html"
        R"html(data-on-change="changed(volume)"><input type="range" data-value="volume">)html"
        R"html(</div></body>)html",
        "body, div { display: flex }", [&](rkui_context* context) {
            bind(context, model(context, "settings"), "volume", RKUI_BINDING_DOUBLE, &volume,
                 RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("input", calls);
    screen.record("changed", calls);

    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();
    (void)screen.move(60.2F, 18.0F);
    (void)screen.move(70.0F, 18.0F);
    (void)screen.release();
    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();
    (void)screen.move(70.0F, 18.0F);
    (void)screen.move(60.0F, 18.0F);
    (void)screen.release();

    CHECK(rakit::test::same(joined(calls), "input(37) input(46) changed(46) input(37) input(46) "
                                           "input(37) changed(37)"));
}

TEST_CASE("a key step of a range gives input and change, and a step at the end gives none") {
    TestHost host;
    double volume = 99.0;
    const InputFixture screen(
        host,
        R"html(<body data-model="settings"><div data-on-input="input(volume)" )html"
        R"html(data-on-change="changed(volume)">)html"
        R"html(<input id="volume" type="range" data-value="volume"></div></body>)html",
        "", [&](rkui_context* context) {
            bind(context, model(context, "settings"), "volume", RKUI_BINDING_DOUBLE, &volume,
                 RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("input", calls);
    screen.record("changed", calls);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);

    CHECK(rakit::test::same(joined(calls), "input(100) changed(100)"));
}

namespace {

// Records the type of each event and if its target is `target`.
struct TypeRecorder {
    rkui_element target = 0;
    std::string text;

    static void record(void* user_data, const rkui_event* event) {
        auto* self = static_cast<TypeRecorder*>(user_data);
        self->text += event->type == RKUI_EVENT_INPUT    ? "input"
                      : event->type == RKUI_EVENT_CHANGE ? "change"
                                                         : "other";
        self->text += event->target == self->target ? " " : "(other target) ";
    }
};

} // namespace

TEST_CASE("listeners of input and change hear the events of the controls in their element") {
    TestHost host;
    const InputFixture screen(
        host, R"(<body><div id="row"><input id="box" type="checkbox"></div></body>)", "");
    REQUIRE(screen.ok());
    TypeRecorder events{.target = screen.element("box"), .text = {}};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("row"), RKUI_EVENT_INPUT,
                                      &TypeRecorder::record, &events, &listener) == RKUI_OK);
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("row"), RKUI_EVENT_CHANGE,
                                      &TypeRecorder::record, &events, &listener) == RKUI_OK);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("box")) == RKUI_OK);

    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK(rakit::test::same(events.text, "input change "));
}
