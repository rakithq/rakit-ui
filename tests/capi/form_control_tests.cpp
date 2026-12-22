// Tests of the form controls: input elements of type checkbox, range and
// text, label, and the two-way binding of data-value.
#include "binding_fixture.hpp"
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::CallRecorder;
using rakit::test::draw_list_text;
using rakit::test::InputFixture;
using rakit::test::matches_golden;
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

// The shape rectangles of the rounded box commands of the draw list after
// an update, one line each: "x y width height rrggbbaa", with the color of
// the first vertex, in draw order.
std::string shapes(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        if (draw.material != RKUI_MATERIAL_ROUNDED_BOX) {
            continue;
        }
        const rkui_rect& rect = list.material_data[command].shape.rect;
        const rkui_vertex& first = list.vertices[draw.vertex_offset];
        std::array<char, 96> line{};
        std::snprintf(line.data(), line.size(), "%g %g %g %g %02x%02x%02x%02x\n",
                      static_cast<double>(rect.x), static_cast<double>(rect.y),
                      static_cast<double>(rect.width), static_cast<double>(rect.height),
                      first.color[0], first.color[1], first.color[2], first.color[3]);
        text += line.data();
    }
    return text;
}

// The draw list after an update, as text for a golden file.
std::string frame_text(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    return draw_list_text(list);
}

// The material and the color of the first vertex of each command after an
// update, one line each: "material rrggbbaa", in draw order.
std::string command_colors(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        const rkui_vertex& first = list.vertices[draw.vertex_offset];
        std::array<char, 32> line{};
        std::snprintf(line.data(), line.size(), "%u %02x%02x%02x%02x\n", draw.material,
                      first.color[0], first.color[1], first.color[2], first.color[3]);
        text += line.data();
    }
    return text;
}

// The color of each check mark of the draw list after an update, one line
// each: "rrggbbaa". A check mark is a rounded box with a left border and a
// top border of a negative width.
std::string mark_colors(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_material_data& data = list.material_data[command];
        if (list.commands[command].material != RKUI_MATERIAL_ROUNDED_BOX ||
            data.border_widths[0] >= 0.0F || data.border_widths[3] <= 0.0F) {
            continue;
        }
        std::array<char, 16> line{};
        std::snprintf(line.data(), line.size(), "%02x%02x%02x%02x\n", data.border_colors[3][0],
                      data.border_colors[3][1], data.border_colors[3][2], data.border_colors[3][3]);
        text += line.data();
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

// The left x of each glyph quad of the draw list after an update, one
// number each, in draw order.
std::string glyph_lefts(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        if (draw.material != RKUI_MATERIAL_GLYPH && draw.material != RKUI_MATERIAL_GLYPH_COVERAGE) {
            continue;
        }
        for (std::uint32_t index = 0; index < draw.index_count; index += 6) {
            const auto* indices = static_cast<const std::uint16_t*>(list.indices);
            const rkui_vertex& top_left =
                list.vertices[draw.vertex_offset + indices[draw.index_offset + index]];
            std::array<char, 32> number{};
            std::snprintf(number.data(), number.size(), text.empty() ? "%g" : " %g",
                          static_cast<double>(top_left.x));
            text += number.data();
        }
    }
    return text;
}

// Adds Noto Sans Regular of the browser fixtures to the files of a host.
void add_font(TestHost& host) {
    host.files.add("fonts/NotoSans-Regular.ttf",
                   rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
}

// A style sheet start that gives the document Noto Sans.
constexpr std::string_view noto_sans =
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }\n"
    "body { font-family: Noto Sans; display: flex; align-items: flex-start }\n"
    "input { font-family: inherit }\n";

// Makes a model with the name `name`.
rkui_model model(rkui_context* context, std::string_view name) {
    rkui_model made = 0;
    CHECK(rkui_model_create(context, name.data(), name.size(), &made) == RKUI_OK);
    return made;
}

// A settings screen with one range at x 10 to 139 whose value is `volume`.
InputFixture range_screen(TestHost& host, double& volume, std::string_view attributes = "") {
    return {host,
            R"(<body data-model="settings"><input id="volume" type="range" )" +
                std::string(attributes) + R"( data-value="volume"></body>)",
            "body { display: flex }", [&](rkui_context* context) {
                bind(context, model(context, "settings"), "volume", RKUI_BINDING_DOUBLE, &volume,
                     RKUI_BINDING_WRITABLE);
            }};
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

TEST_CASE("an unchecked checkbox draws a white rounded box with a gray border, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_unchecked", frame_text(screen.get())));
}

TEST_CASE("a checked checkbox draws a box in the accent color and a check mark, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox" checked></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_checked", frame_text(screen.get())));
}

TEST_CASE("a disabled checkbox draws Chrome's light gray look") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" disabled></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_disabled", frame_text(screen.get())));
}

TEST_CASE("a disabled checked checkbox draws a gray box with a light check mark") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" disabled checked></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_disabled_checked", frame_text(screen.get())));
}

TEST_CASE("a light accent color gets a dark check mark, as in Chrome") {
    // Chrome draws the check mark dark when the contrast of the accent
    // color with white is below 3: rgb(148, 148, 148) has 3.03 and
    // rgb(150, 150, 150) has 2.95.
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="a" type="checkbox" checked>)"
                              R"(<input id="b" type="checkbox" checked></body>)",
                              "body { display: flex } #a { accent-color: #949494 }\n"
                              "#b { accent-color: #969696 }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(mark_colors(screen.get()), "ffffffff\n"
                                                       "3b3b3bff\n"));
}

TEST_CASE("a checkbox that is not square draws the largest square in its middle, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex } input { width: 30px; height: 13px }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_wide", frame_text(screen.get())));
}

TEST_CASE("a checkbox that is taller than wide draws its square in the middle too") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex } input { width: 13px; height: 30px }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_tall", frame_text(screen.get())));
}

TEST_CASE("opacity fades the fill and the border of a checkbox") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex } input { opacity: 0.5 }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_opacity", frame_text(screen.get())));
}

TEST_CASE("a larger checkbox keeps the radius and the border, and its check mark grows") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex } input { width: 26px; height: 26px }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_large", frame_text(screen.get())));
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
        "body { display: flex; flex-direction: column; align-items: flex-start }",
        [&](rkui_context* context) {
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

TEST_CASE("a range draws Chrome's rounded track, the part up to its value and a round thumb") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<body><input type="range" value="0"><input type="range">)"
        R"(<input type="range" value="100"></body>)",
        "body { display: flex; flex-direction: column; align-items: flex-start }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("range_values", frame_text(screen.get())));
}

TEST_CASE("a disabled range draws Chrome's light gray look") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="range" value="30" disabled></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("range_disabled", frame_text(screen.get())));
}

TEST_CASE("a light accent color gets a dark track with a light border, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="range" value="70"></body>)",
                              "body { display: flex; accent-color: #f97316 }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("range_light_accent", frame_text(screen.get())));
}

TEST_CASE("a taller range keeps its track and its thumb in the middle") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="range"></body>)",
                              "body { display: flex } input { width: 200px; height: 30px }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("range_tall", frame_text(screen.get())));
}

TEST_CASE("a pressed checkbox gets Chrome's darker border") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    (void)screen.move(15.0F, 15.0F);
    (void)screen.press();

    CHECK(matches_golden("checkbox_pressed", frame_text(screen.get())));
}

TEST_CASE("a pressed checked checkbox gets Chrome's lighter blue") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    (void)screen.move(15.0F, 15.0F);
    (void)screen.press();

    CHECK(rakit::test::same(command_colors(screen.get()), "4 3793ffff\n"
                                                          "4 00000000\n"));
}

TEST_CASE("a pressed checkbox with a custom accent color keeps its look") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex; accent-color: #ff0000 }");
    REQUIRE(screen.ok());

    (void)screen.move(15.0F, 15.0F);
    (void)screen.press();

    CHECK(rakit::test::same(command_colors(screen.get()), "4 ff0000ff\n"
                                                          "4 00000000\n"));
}

TEST_CASE("a pressed range gets Chrome's lighter blue, track and border") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="range"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    (void)screen.move(74.5F, 18.0F);
    (void)screen.press();

    CHECK(matches_golden("range_pressed", frame_text(screen.get())));
}

TEST_CASE("a checkbox that gets the focus from navigation draws Chrome's focus ring") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    std::uint32_t used = 0;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);

    CHECK(matches_golden("checkbox_focus_ring", frame_text(screen.get())));
}

TEST_CASE("a checkbox that gets the focus from a click draws no focus ring, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);

    rkui_element focused = 0;
    CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
    CHECK(focused == screen.element("box"));
    CHECK(rakit::test::same(command_colors(screen.get()), "4 0075ffff\n"
                                                          "4 00000000\n"));
}

TEST_CASE("a range that gets the focus from navigation draws Chrome's focus ring") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="range"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    std::uint32_t used = 0;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);

    CHECK(matches_golden("range_focus_ring", frame_text(screen.get())));
}

TEST_CASE("host focus shows the focus ring unless the last input was a pointer press") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    const rkui_element box = screen.element("box");
    constexpr std::string_view with_ring = "4 ffffffff\n4 00000000\n4 00000000\n";
    constexpr std::string_view without_ring = "4 ffffffff\n";

    CHECK(rkui_set_focus(screen.get(), box) == RKUI_OK);
    CHECK(rakit::test::same(command_colors(screen.get()), with_ring));

    screen.click(300.0F, 300.0F);
    CHECK(rkui_set_focus(screen.get(), box) == RKUI_OK);
    CHECK(rakit::test::same(command_colors(screen.get()), without_ring));

    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    std::uint32_t used = 0;
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, &used) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), box) == RKUI_OK);
    CHECK(rakit::test::same(command_colors(screen.get()), with_ring));
}

TEST_CASE("the accept key counts as key input for the focus ring") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    screen.click(300.0F, 300.0F);

    std::uint32_t used = 0;
    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), screen.element("box")) == RKUI_OK);

    CHECK(rakit::test::same(command_colors(screen.get()), "4 ffffffff\n"
                                                          "4 00000000\n"
                                                          "4 00000000\n"));
}

TEST_CASE("navigation after a pointer press shows the focus ring again") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    screen.click(300.0F, 300.0F);

    std::uint32_t used = 0;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);

    CHECK(rakit::test::same(command_colors(screen.get()), "4 ffffffff\n"
                                                          "4 00000000\n"
                                                          "4 00000000\n"));
}

TEST_CASE("the back key and typed text count as key input for the focus ring") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    const rkui_element box = screen.element("box");
    constexpr std::string_view with_ring = "4 ffffffff\n4 00000000\n4 00000000\n";

    screen.click(300.0F, 300.0F);
    std::uint32_t used = 0;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), box) == RKUI_OK);
    CHECK(rakit::test::same(command_colors(screen.get()), with_ring));

    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    screen.click(300.0F, 300.0F);
    CHECK(rkui_text_input(screen.get(), "a", 1, &used) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), box) == RKUI_OK);
    CHECK(rakit::test::same(command_colors(screen.get()), with_ring));
}

TEST_CASE("a checked checkbox of size 0 draws no check mark") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex } input { width: 0; height: 0 }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(command_colors(screen.get()), "4 0075ffff\n"));
}

TEST_CASE("a pressed checked checkbox draws Chrome's lighter blue box with its check mark") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    (void)screen.move(15.0F, 15.0F);
    (void)screen.press();

    CHECK(matches_golden("checkbox_pressed_checked", frame_text(screen.get())));
}

TEST_CASE("a checkbox with a light accent color draws a dark check mark") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox" checked></body>)",
                              "body { display: flex; accent-color: #f97316 }");
    REQUIRE(screen.ok());

    CHECK(matches_golden("checkbox_dark_mark", frame_text(screen.get())));
}

TEST_CASE("the track turns dark when the accent color has a contrast below 3 with the track") {
    // Chrome compares the accent color with the light track (#efefef), not
    // with white: #8a8a8a keeps the light track and #8b8b8b does not.
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="a" type="range" value="0">)"
                              R"(<input id="b" type="range" value="0"></body>)",
                              "body { display: flex; flex-direction: column; "
                              "align-items: flex-start } #a { accent-color: #8a8a8a }\n"
                              "#b { accent-color: #8b8b8b }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(command_colors(screen.get()), "4 efefefff\n"
                                                          "4 8a8a8aff\n"
                                                          "4 8a8a8aff\n"
                                                          "4 3b3b3bff\n"
                                                          "4 8b8b8bff\n"
                                                          "4 8b8b8bff\n"));
}

TEST_CASE("an accent color that is not opaque is made opaque over white, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="a" type="checkbox" checked>)"
                              R"(<input id="b" type="checkbox" checked></body>)",
                              "body { display: flex } #a { accent-color: #00000080 }\n"
                              "#b { accent-color: transparent }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(command_colors(screen.get()), "4 7f7f7fff\n"
                                                          "4 00000000\n"
                                                          "4 ffffffff\n"
                                                          "4 00000000\n"));
    CHECK(rakit::test::same(mark_colors(screen.get()), "ffffffff\n"
                                                       "3b3b3bff\n"));
}

TEST_CASE("a key press shows the focus ring of a control that got the focus from a click") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    screen.click(15.0F, 15.0F);
    screen.click(15.0F, 15.0F);
    CHECK(rakit::test::same(command_colors(screen.get()), "4 ffffffff\n"));

    std::uint32_t used = 0;
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, &used) == RKUI_OK);

    CHECK(rakit::test::same(command_colors(screen.get()), "4 ffffffff\n"
                                                          "4 00000000\n"
                                                          "4 00000000\n"));
}

TEST_CASE("a range with no data-value keeps the value that the player gives it") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="a" type="range" value="10"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());

    screen.click(74.5F, 18.0F);

    CHECK(rakit::test::same(shapes(screen.get()), "10 14 129 8 efefefff\n"
                                                  "10 14 64.5 8 0075ffff\n"
                                                  "66.5 10 16 16 0075ffff\n"));
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("a"), "value", 5, "90", 2) ==
          RKUI_OK);
    CHECK(rakit::test::same(shapes(screen.get()), "10 14 129 8 efefefff\n"
                                                  "10 14 64.5 8 0075ffff\n"
                                                  "66.5 10 16 16 0075ffff\n"));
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
        if (event->type == RKUI_EVENT_INPUT) {
            self->text += "input";
        } else {
            self->text += event->type == RKUI_EVENT_CHANGE ? "change" : "other";
        }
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

TEST_CASE("a text input has Chrome's size: its size attribute in average characters of its font") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host,
                              R"(<body><input id="name" type="text" value="Player 1">)"
                              R"(<input id="short" size="10"><input id="empty"></body>)",
                              noto_sans);
    REQUIRE(screen.ok());

    const rkui_element_layout name = screen.layout("name");
    CHECK(name.border_box.width == 206.0F);
    CHECK(name.border_box.height == 24.0F);
    CHECK(screen.layout("short").border_box.width == 126.0F);
    CHECK(screen.layout("empty").border_box.height == 24.0F);
    CHECK(screen.computed("name", "border-top-width") == "2px");
    CHECK(screen.computed("name", "padding-left") == "2px");
}

TEST_CASE("a text input shows its value in its content box, on one line") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input value="H  H H H H H" size="1"></body>)",
                              std::string(noto_sans) + "body { margin: 0 }");
    REQUIRE(screen.ok());

    // The content box starts at 4 px, and H has a left side bearing of 1 px.
    // An H is 9.84 px wide and a space 3.47 px, and the spaces stay.
    CHECK(rakit::test::same(glyph_lefts(screen.get()), "5 22 35 48 62 75"));
}

TEST_CASE("text input adds typed text to the focused text input, and is not used elsewhere") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input id="name"></body>)",
                              std::string(noto_sans) + "body { margin: 0 }");
    REQUIRE(screen.ok());
    std::uint32_t used = 7;
    CHECK(rkui_text_input(screen.get(), "H", 1, &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(glyph_lefts(screen.get()).empty());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(), "H ", 2, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(rkui_text_input(screen.get(), "H", 1, &used) == RKUI_OK);

    CHECK(rakit::test::same(glyph_lefts(screen.get()), "5 18"));
}

namespace {

// Writes a text and its zero into a text buffer of the host, as a game
// does.
template <std::size_t Size> void put_text(std::array<char, Size>& buffer, std::string_view text) {
    REQUIRE(text.size() < Size);
    std::ranges::copy(text, buffer.begin());
    buffer.at(text.size()) = '\0';
}

// Binds a text buffer of the host that the library can write.
void bind_text_buffer(rkui_context* context, rkui_model model, std::string_view name,
                      const char* text, std::size_t capacity,
                      std::uint32_t flags = RKUI_BINDING_WRITABLE) {
    rkui_binding binding = rakit::test::binding_of(RKUI_BINDING_STRING, text, flags);
    binding.capacity = capacity;
    CHECK(rkui_model_bind(context, model, name.data(), name.size(), &binding) == RKUI_OK);
}

} // namespace

TEST_CASE("typed text goes into the bound text at once, and stops when the buffer is full") {
    TestHost host;
    add_font(host);
    std::array<char, 6> name{'A', 'b', '\0'};
    const InputFixture screen(host,
                              R"(<body data-model="player"><input id="name" data-value="name">)"
                              R"(</body>)",
                              noto_sans, [&](rkui_context* context) {
                                  bind_text_buffer(context, model(context, "player"), "name",
                                                   name.data(), name.size());
                              });
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(), "c", 1, nullptr) == RKUI_OK);
    CHECK(std::string(name.data()) == "Abc");
    CHECK(rkui_text_input(screen.get(), "d\xc3\xa9", 3, nullptr) == RKUI_OK);
    CHECK(std::string(name.data()) == "Abcd");
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_text_input(screen.get(), "e", 1, nullptr) == RKUI_OK);
    CHECK(std::string(name.data()) == "Abcde");
    CHECK(rkui_text_input(screen.get(), "f", 1, nullptr) == RKUI_OK);
    CHECK(std::string(name.data()) == "Abcde");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("the value of a text input is not in the text of the elements, as in a browser") {
    TestHost host;
    const InputFixture screen(
        host, R"(<body><div id="row">A<input id="name" value="B"></div></body>)", "");
    REQUIRE(screen.ok());
    std::array<char, 16> buffer{};
    std::size_t length = 7;

    CHECK(rkui_element_get_text(screen.get(), screen.element("name"), buffer.data(), buffer.size(),
                                &length) == RKUI_OK);
    CHECK(length == 0);
    CHECK(rkui_element_get_text(screen.get(), screen.element("row"), buffer.data(), buffer.size(),
                                &length) == RKUI_OK);
    CHECK(std::string_view(buffer.data(), length) == "A");
}

TEST_CASE("edit keys remove characters and move the caret of the focused text input") {
    TestHost host;
    std::array<char, 16> name{"H\xc3\xa9llo"};
    const InputFixture screen(host,
                              R"(<body data-model="player"><input id="name" data-value="name">)"
                              R"(</body>)",
                              "", [&](rkui_context* context) {
                                  bind_text_buffer(context, model(context, "player"), "name",
                                                   name.data(), name.size());
                              });
    REQUIRE(screen.ok());
    std::uint32_t used = 7;
    CHECK(rkui_key(screen.get(), RKUI_KEY_BACKSPACE, &used) == RKUI_OK);
    CHECK(used == 0);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    const auto key = [&](rkui_key_id key_id) {
        CHECK(rkui_key(screen.get(), key_id, &used) == RKUI_OK);
        CHECK(used == 1);
    };
    const auto type = [&](std::string_view text) {
        CHECK(rkui_text_input(screen.get(), text.data(), text.size(), nullptr) == RKUI_OK);
    };

    key(RKUI_KEY_BACKSPACE);
    CHECK(std::string(name.data()) == "H\xc3\xa9ll");
    key(RKUI_KEY_LEFT);
    key(RKUI_KEY_LEFT);
    key(RKUI_KEY_BACKSPACE);
    CHECK(std::string(name.data()) == "Hll");
    type("e");
    key(RKUI_KEY_DELETE);
    CHECK(std::string(name.data()) == "Hel");
    key(RKUI_KEY_HOME);
    key(RKUI_KEY_LEFT);
    key(RKUI_KEY_BACKSPACE);
    type("<");
    key(RKUI_KEY_END);
    key(RKUI_KEY_RIGHT);
    key(RKUI_KEY_DELETE);
    type(">");
    CHECK(std::string(name.data()) == "<Hel>");
    key(RKUI_KEY_LEFT);
    key(RKUI_KEY_LEFT);
    key(RKUI_KEY_RIGHT);
    type("!");
    CHECK(std::string(name.data()) == "<Hel!>");
}

TEST_CASE("a text input gives input at each edit, and change at Enter or blur after a change") {
    TestHost host;
    std::array<char, 16> name{"A"};
    const InputFixture screen(
        host,
        R"html(<body data-model="player"><div data-on-input="input(name)" )html"
        R"html(data-on-change="changed(name)"><input id="name" data-value="name">)html"
        R"html(<button id="ok">OK</button></div></body>)html",
        "", [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "player"), "name", name.data(), name.size());
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("input", calls);
    screen.record("changed", calls);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_key(screen.get(), RKUI_KEY_ENTER, nullptr) == RKUI_OK);
    CHECK(rkui_text_input(screen.get(), "b", 1, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_DELETE, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_ENTER, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_ENTER, nullptr) == RKUI_OK);
    CHECK(rkui_text_input(screen.get(), "c", 1, nullptr) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), screen.element("ok")) == RKUI_OK);

    CHECK(rakit::test::same(joined(calls), "input('Ab') input('A') input('Ac') changed('Ac')"));
}

TEST_CASE("the accept key does not click a focused text input, so Space can type a space") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<body><div data-on-click="clicked()"><input id="name">)html"
                              R"html(</div></body>)html",
                              "");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("clicked", calls);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    std::uint32_t used = 7;

    CHECK(rkui_accept(screen.get(), 1, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(rkui_accept(screen.get(), 0, &used) == RKUI_OK);
    CHECK(used == 1);

    CHECK(calls.lines.empty());
}

TEST_CASE("a text input draws a caret while it has the focus") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input id="name"></body>)",
                              std::string(noto_sans) + "body { margin: 0 }");
    REQUIRE(screen.ok());
    // The background and the border are a rounded box, so only the caret
    // is a solid rectangle.
    CHECK(rakit::test::same(rectangles(screen.get()), ""));

    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rakit::test::same(rectangles(screen.get()), "4 3 1 18 000000ff\n"));
}

TEST_CASE("the caret of a text input is after the character before it, on whole px") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input id="name" value="HH"></body>)",
                              std::string(noto_sans) + "body { margin: 0 }");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    // An H is 9.84 px wide.
    CHECK(rectangles(screen.get()).ends_with("24 3 1 18 000000ff\n"));

    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, nullptr) == RKUI_OK);

    CHECK(rectangles(screen.get()).ends_with("14 3 1 18 000000ff\n"));
}

namespace {

// The scissor rectangle of each command with glyphs, "x y width height", or
// "none".
std::string glyph_scissors(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    std::string text;
    for (std::uint32_t command = 0; command < list.command_count; ++command) {
        const rkui_draw_command& draw = list.commands[command];
        if (draw.material != RKUI_MATERIAL_GLYPH && draw.material != RKUI_MATERIAL_GLYPH_COVERAGE) {
            continue;
        }
        std::array<char, 64> line{};
        if (draw.use_scissor == 0) {
            std::snprintf(line.data(), line.size(), "none\n");
        } else {
            std::snprintf(line.data(), line.size(), "%g %g %g %g\n",
                          static_cast<double>(draw.scissor.x), static_cast<double>(draw.scissor.y),
                          static_cast<double>(draw.scissor.width),
                          static_cast<double>(draw.scissor.height));
        }
        text += line.data();
    }
    return text;
}

} // namespace

TEST_CASE("a text input clips its text to its padding box") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input value="HHHHHHHHHH" size="1"><p>H</p></body>)",
                              std::string(noto_sans) + "body { margin: 0 } p { margin: 0 }");
    REQUIRE(screen.ok());

    CHECK(rakit::test::same(glyph_scissors(screen.get()), "2 2 50 20\nnone\n"));
}

TEST_CASE("a focused text input scrolls its text so that the caret shows") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input id="name" value="HHHHHHHHHH" size="1"></body>)",
                              std::string(noto_sans) + "body { margin: 0 }");
    REQUIRE(screen.ok());
    CHECK(glyph_lefts(screen.get()).starts_with("5 "));
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    // The text is 98.4 px wide, and the content box ends at 50 px.
    CHECK(rectangles(screen.get()).ends_with("50 3 1 18 000000ff\n"));
    CHECK(rkui_key(screen.get(), RKUI_KEY_HOME, nullptr) == RKUI_OK);
    CHECK(rectangles(screen.get()).ends_with("4 3 1 18 000000ff\n"));
    CHECK(glyph_lefts(screen.get()).starts_with("5 "));
}

TEST_CASE("a click on a label clicks and focuses its input, as in Chrome") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<body><label id="sub"><input id="box" type="checkbox"><span>Sub</span></label>)html"
        R"html(<label id="for" for="name">Name</label><input id="name"></body>)html",
        "body { display: flex; flex-direction: column; align-items: flex-start }\n"
        "label { display: block; width: 100px; height: 30px }\n"
        "input:checked { background-color: #fff }");
    REQUIRE(screen.ok());
    rkui_element focus = 0;

    screen.click(80.0F, 20.0F);
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");
    CHECK(rkui_get_focus(screen.get(), &focus) == RKUI_OK);
    CHECK(focus == screen.element("box"));

    screen.click(80.0F, 50.0F);
    CHECK(rkui_get_focus(screen.get(), &focus) == RKUI_OK);
    CHECK(focus == screen.element("name"));
    CHECK(screen.computed("box", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("accent-color gives the fill color of checkboxes and ranges, and inherits") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<body><input id="box" type="checkbox" checked>)"
        R"(<input id="volume" type="range" value="0"></body>)",
        "body { display: flex; align-items: flex-start; accent-color: #ff0000 }\n"
        "#volume { accent-color: auto }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "accent-color") == "rgb(255, 0, 0)");
    CHECK(screen.computed("volume", "accent-color") == "auto");

    CHECK(rakit::test::same(command_colors(screen.get()), "4 ff0000ff\n"
                                                          "4 00000000\n"
                                                          "4 efefefff\n"
                                                          "4 0075ffff\n"
                                                          "4 0075ffff\n"));
}

TEST_CASE("a text input on a line of text shows its value") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><div>H <input value="H"></div></body>)",
                              std::string(noto_sans) + "body { display: block; margin: 0 }");
    REQUIRE(screen.ok());

    // The body text is 16 px: "H " is 15.97 px wide.
    CHECK(rakit::test::same(glyph_lefts(screen.get()), "1 21"));
}

TEST_CASE("a text input shows the text of its data-value and of a {{ }} value") {
    TestHost host;
    add_font(host);
    std::array<char, 8> name{"H"};
    const InputFixture screen(
        host,
        R"(<body data-model="game"><input data-value="player">)"
        R"(<input value="{{player}}{{player}}"></body>)",
        std::string(noto_sans) + "body { margin: 0 }", [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "game"), "player", name.data(), name.size());
        });
    REQUIRE(screen.ok());

    // The second input starts at 206 px.
    CHECK(rakit::test::same(glyph_lefts(screen.get()), "5 211 221"));
}

TEST_CASE("the caret and the scroll of a text input count the place of the input") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host,
                              R"(<body><div style="padding-left: 50px">)"
                              R"(<input id="name" value="HH" size="1"></div></body>)",
                              std::string(noto_sans) + "body { display: block; margin: 0 }");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    // The content box starts at 54 px, and two H are 19.68 px wide.
    CHECK(rectangles(screen.get()).ends_with("74 3 1 18 000000ff\n"));

    CHECK(rkui_text_input(screen.get(), "HHHHHHHH", 8, nullptr) == RKUI_OK);

    // The content box ends at 100 px: the text scrolls to keep the caret
    // there.
    CHECK(rectangles(screen.get()).ends_with("100 3 1 18 000000ff\n"));
    CHECK(rkui_key(screen.get(), RKUI_KEY_HOME, nullptr) == RKUI_OK);
    CHECK(rectangles(screen.get()).ends_with("54 3 1 18 000000ff\n"));
}

namespace {

// Unloads the document of the event, for a listener that must not crash
// the call that gave the event.
struct Unloader {
    rkui_context* context = nullptr;
    rkui_document document = 0;

    static void unload(void* user_data, const rkui_event* /*event*/) {
        const auto* self = static_cast<const Unloader*>(user_data);
        CHECK(rkui_document_unload(self->context, self->document) == RKUI_OK);
    }
};

} // namespace

namespace {

// Clicks a checkbox, or toggles it with the accept key, while its change
// listener unloads the document.
void unload_in_change(bool with_accept) {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "body { display: flex }");
    REQUIRE(screen.ok());
    Unloader unloader{.context = screen.get(), .document = screen.document()};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("box"), RKUI_EVENT_CHANGE,
                                      &Unloader::unload, &unloader, &listener) == RKUI_OK);
    if (with_accept) {
        REQUIRE(rkui_set_focus(screen.get(), screen.element("box")) == RKUI_OK);
        CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
        CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);
    } else {
        screen.click(15.0F, 15.0F);
    }
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
}

} // namespace

TEST_CASE("a change listener of a checkbox can unload the document at a click") {
    unload_in_change(false);
}

TEST_CASE("a change listener of a checkbox can unload the document at the accept key") {
    unload_in_change(true);
}

namespace {

// Hides the first checkbox and updates, in a change listener.
struct Hider {
    rkui_context* context = nullptr;
    bool* show = nullptr;

    static void hide(void* user_data, const rkui_event* /*event*/) {
        const auto* self = static_cast<const Hider*>(user_data);
        *self->show = false;
        CHECK(rkui_update(self->context, 0.0F) == RKUI_OK);
    }
};

} // namespace

TEST_CASE("a change listener that removes the checkbox of a label click does not click another") {
    TestHost host;
    bool show = true;
    bool first = false;
    bool second = false;
    const InputFixture screen(
        host,
        R"(<body data-model="m"><label id="row"><input type="checkbox" data-if="show" )"
        R"(data-value="first"><span>Text</span><input type="checkbox" data-value="second">)"
        R"(</label></body>)",
        "body { display: flex }", [&](rkui_context* context) {
            const rkui_model made = model(context, "m");
            bind(context, made, "show", RKUI_BINDING_BOOLEAN, &show);
            bind(context, made, "first", RKUI_BINDING_BOOLEAN, &first, RKUI_BINDING_WRITABLE);
            bind(context, made, "second", RKUI_BINDING_BOOLEAN, &second, RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    Hider hider{.context = screen.get(), .show = &show};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("row"), RKUI_EVENT_CHANGE,
                                      &Hider::hide, &hider, &listener) == RKUI_OK);

    screen.click(15.0F, 15.0F);

    CHECK(first);
    CHECK(!second);
}

TEST_CASE("an edit keeps the text valid UTF-8 when the host gives a new text under the caret") {
    TestHost host;
    std::array<char, 16> name{"abc"};
    const InputFixture screen(
        host, R"(<body data-model="m"><input id="name" data-value="name"></body>)", "",
        [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "m"), "name", name.data(), name.size());
        });
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_HOME, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_RIGHT, nullptr) == RKUI_OK);
    put_text(name, "\xc3\xa9x");
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(), "Z", 1, nullptr) == RKUI_OK);

    CHECK(std::string(name.data()) == "Z\xc3\xa9x");
}

TEST_CASE("change at blur of a text input in a data-for copy calls data-on-change") {
    TestHost host;
    add_font(host);
    rakit::test::TextList items{.texts = {"one"}};
    const InputFixture screen(
        host,
        R"html(<body data-model="m"><div><input data-for="item in items" )html"
        R"html(data-on-change="changed(item)"></div><button id="ok">OK</button></body>)html",
        noto_sans, [&](rkui_context* context) {
            bind_list(context, model(context, "m"), "items", items.binding());
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("changed", calls);
    screen.click(20.0F, 20.0F);
    std::uint32_t used = 0;
    CHECK(rkui_text_input(screen.get(), "y", 1, &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(rkui_set_focus(screen.get(), screen.element("ok")) == RKUI_OK);

    CHECK(rakit::test::same(joined(calls), "changed('one')"));
}

TEST_CASE("a range that gets disabled during a drag stops there, as in Chrome") {
    TestHost host;
    double volume = 50.0;
    const InputFixture screen = range_screen(host, volume);
    REQUIRE(screen.ok());
    (void)screen.move(60.0F, 18.0F);
    (void)screen.press();
    CHECK(volume == 37.0);
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("volume"), "disabled", 8, "",
                                     0) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    (void)screen.move(110.0F, 18.0F);
    (void)screen.release();

    CHECK(volume == 37.0);
}

TEST_CASE("no memory for a typed text keeps the texts of the other inputs") {
    TestHost host;
    {
        add_font(host);
        const InputFixture screen(host, R"(<body><input id="a" value="x"><input id="b"></body>)",
                                  std::string(noto_sans) + "body { margin: 0 }");
        REQUIRE(screen.ok());
        REQUIRE(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
        CHECK(rkui_key(screen.get(), RKUI_KEY_BACKSPACE, nullptr) == RKUI_OK);
        REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);
        CHECK(rkui_text_input(screen.get(), "H", 1, nullptr) == RKUI_OK);
        CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
        REQUIRE(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
        CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

        host.allocator.fail_after(0);
        CHECK(rkui_text_input(screen.get(), "q", 1, nullptr) == RKUI_OK);
        host.allocator.fail_after(std::numeric_limits<std::size_t>::max());

        // The H of b still shows.
        CHECK(glyph_lefts(screen.get()).size() == 3);
    }
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("a control does not write a binding of another type, and warns once") {
    TestHost host;
    add_font(host);
    std::array<char, 16> text{"keep me"};
    std::int32_t volume = 70;
    const InputFixture screen(
        host,
        R"(<body data-model="m"><input id="box" type="checkbox" data-value="text">)"
        R"(<input id="level" data-value="volume"></body>)",
        std::string(noto_sans) + "body { margin: 8px }", [&](rkui_context* context) {
            const rkui_model made = model(context, "m");
            bind_text_buffer(context, made, "text", text.data(), text.size());
            bind(context, made, "volume", RKUI_BINDING_INT32, &volume, RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);
    screen.click(15.0F, 15.0F);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("level")) == RKUI_OK);
    CHECK(rkui_text_input(screen.get(), "5", 1, nullptr) == RKUI_OK);

    CHECK(std::string(text.data()) == "keep me");
    CHECK(volume == 70);
    CHECK(rakit::test::same(
        host.diagnostics.text(),
        "warning menu.html:1:105 the player cannot change 'text' in the model 'm': a checkbox "
        "needs a boolean or number binding\n"
        "warning menu.html:1:141 the player cannot change 'volume' in the model 'm': a text "
        "input needs a text binding\n"));
}

TEST_CASE("a range step that passes max goes down one step, and a step of 0 is 1") {
    TestHost host;
    double volume = 0.0;
    const InputFixture screen = range_screen(host, volume, R"(max="10" step="4")");
    REQUIRE(screen.ok());
    (void)screen.move(138.0F, 18.0F);
    (void)screen.press();
    (void)screen.release();
    CHECK(volume == 8.0);

    TestHost zero_host;
    double zero = 5.0;
    const InputFixture zero_screen = range_screen(zero_host, zero, R"(max="10" step="0")");
    REQUIRE(zero_screen.ok());
    REQUIRE(rkui_set_focus(zero_screen.get(), zero_screen.element("volume")) == RKUI_OK);
    CHECK(rkui_navigate(zero_screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);
    CHECK(zero == 6.0);
}

TEST_CASE("a range with max below min has max at min, so a step does not change it") {
    TestHost host;
    double volume = 60.0;
    const InputFixture screen = range_screen(host, volume, R"(min="50" max="10")");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);

    CHECK(volume == 60.0);
}

TEST_CASE("a range step of 0.1 gives the decimal values, as in Chrome") {
    TestHost host;
    double volume = 0.4;
    const InputFixture screen = range_screen(host, volume, R"(max="1" step="0.1")");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_LEFT, nullptr) == RKUI_OK);

    CHECK(volume == 0.3);
}

TEST_CASE("typed text with tabs and control characters keeps only the printable ones") {
    TestHost host;
    std::array<char, 16> name{};
    const InputFixture screen(
        host, R"(<body data-model="m"><input id="name" data-value="name"></body>)", "",
        [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "m"), "name", name.data(), name.size());
        });
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(),
                          "a\tb\x01\x7f"
                          "c\n",
                          7, nullptr) == RKUI_OK);

    CHECK(std::string(name.data()) == "abc");
}

TEST_CASE("a label for an element that is not a form control does not move the focus") {
    TestHost host;
    const InputFixture screen(
        host, R"(<body><label for="panel">Open</label><div id="panel" tabindex="0">P</div></body>)",
        "body { display: flex; flex-direction: column; align-items: flex-start }\n"
        "label, div { display: block; width: 100px; height: 30px }");
    REQUIRE(screen.ok());
    screen.click(20.0F, 20.0F);
    rkui_element focus = 7;

    CHECK(rkui_get_focus(screen.get(), &focus) == RKUI_OK);

    CHECK(focus == 0);
}

TEST_CASE("typed text in a bound text input still shows after the next update") {
    TestHost host;
    add_font(host);
    std::array<char, 16> name{"H"};
    const InputFixture screen(
        host, R"(<body data-model="m"><input id="name" data-value="name"></body>)",
        std::string(noto_sans) + "body { margin: 0 }", [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "m"), "name", name.data(), name.size());
        });
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(), "H", 1, nullptr) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(rakit::test::same(glyph_lefts(screen.get()), "5 15"));
}

TEST_CASE("a type attribute selector does not depend on case, as in an HTML document") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="box" type="checkbox"></body>)",
                              "input[type=CHECKBOX] { color: #f00 }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("box", "color") == "rgb(255, 0, 0)");
}

TEST_CASE("a key step of an int32 range that rounds back to the same value changes nothing") {
    TestHost host;
    std::int32_t level = 7;
    const InputFixture screen(
        host,
        R"html(<body data-model="m"><div data-on-input="input(level)">)html"
        R"html(<input id="level" type="range" max="10" step="any" data-value="level">)html"
        R"html(</div></body>)html",
        "", [&](rkui_context* context) {
            bind(context, model(context, "m"), "level", RKUI_BINDING_INT32, &level,
                 RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("input", calls);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("level")) == RKUI_OK);

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_RIGHT, nullptr) == RKUI_OK);

    CHECK(level == 7);
    CHECK(calls.lines.empty());
}

TEST_CASE("a range whose span is too large for a double writes no number that is not finite") {
    TestHost host;
    std::int32_t level = 0;
    const InputFixture screen(
        host,
        R"(<body data-model="m"><input type="range" min="-1.7e308" max="1.7e308" )"
        R"(data-value="level"></body>)",
        "body { display: flex }", [&](rkui_context* context) {
            bind(context, model(context, "m"), "level", RKUI_BINDING_INT32, &level,
                 RKUI_BINDING_WRITABLE);
        });
    REQUIRE(screen.ok());

    screen.click(12.0F, 18.0F);
    screen.click(138.0F, 18.0F);

    CHECK(level == std::numeric_limits<std::int32_t>::max());
}

TEST_CASE("a host change of a focused text gives no change event at Enter or blur") {
    TestHost host;
    std::array<char, 16> name{"A"};
    const InputFixture screen(
        host,
        R"html(<body data-model="m"><input id="name" data-value="name" )html"
        R"html(data-on-change="changed(name)"><button id="ok">OK</button></body>)html",
        "", [&](rkui_context* context) {
            bind_text_buffer(context, model(context, "m"), "name", name.data(), name.size());
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("changed", calls);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    put_text(name, "Host");
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(rkui_key(screen.get(), RKUI_KEY_ENTER, nullptr) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), screen.element("ok")) == RKUI_OK);

    CHECK(calls.lines.empty());
}

TEST_CASE("an input type that the library does not support warns, and hidden has no box") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body><input id="pin" type="number">)"
                              R"(<input id="secret" type="hidden"></body>)",
                              "");
    REQUIRE(screen.ok());

    CHECK(screen.computed("secret", "display") == "none");
    CHECK(rakit::test::same(host.diagnostics.text(),
                            "warning menu.html:1:68 the input type 'number' is not supported: "
                            "it acts as a text input\n"));
}

TEST_CASE("rkui_key and rkui_text_input reject an unknown key and text that is not UTF-8") {
    TestHost host;
    const InputFixture screen(host, R"(<body><input id="name"></body>)", "");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    std::uint32_t used = 7;

    CHECK(rkui_key(screen.get(), RKUI_KEY_ENTER + 1, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_text_input(screen.get(), "a\xff", 2, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_key(nullptr, RKUI_KEY_LEFT, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_text_input(screen.get(), nullptr, 1, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_text_input(screen.get(), nullptr, 0, &used) == RKUI_OK);
}

TEST_CASE("a checkbox whose data-value is not bound does not toggle") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<body data-model="m"><input id="box" type="checkbox" )"
                              R"(data-value="missing"></body>)",
                              "body { display: flex } input:checked { color: #f00 }",
                              [&](rkui_context* context) { (void)model(context, "m"); });
    REQUIRE(screen.ok());

    screen.click(15.0F, 15.0F);

    CHECK(screen.computed("box", "color") == "rgb(0, 0, 0)");
}

namespace {

// The bytes of a bullet, the mask of a password character.
constexpr std::string_view bullet = "\xE2\x80\xA2";

std::string bullets(std::size_t count) {
    std::string text;
    for (std::size_t index = 0; index < count; ++index) {
        text += bullet;
    }
    return text;
}

// Noto Sans Regular of the browser fixtures, which has no bullet, with its
// ellipsis (U+2026) at the place of the bullet (U+2022) in its character map.
std::string font_with_bullet() {
    std::string font = rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf");
    const auto replace = [&](std::string_view before, std::string_view after) {
        const std::size_t place = font.find(before);
        CHECK(place != std::string::npos);
        if (place != std::string::npos) {
            font.replace(place, before.size(), after);
        }
    };
    // The end, the start and the glyph offset of the segment, each with the
    // values of the segments around it.
    replace("\x20\x1D\x20\x26\xFF\xFD", "\x20\x1D\x20\x22\xFF\xFD");
    replace("\x20\x18\x20\x26\xFF\xFD", "\x20\x18\x20\x22\xFF\xFD");
    replace("\xE0\xB0\xE0\xA8", "\xE0\xB0\xE0\xAC");
    return font;
}

// The frame of a focused input with the type and the value, after `keys`, in
// a font with a bullet.
std::string input_frame(std::string_view type, std::string_view value,
                        std::initializer_list<rkui_key_id> keys = {}, std::string_view css = "") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf", font_with_bullet());
    const InputFixture screen(host,
                              R"(<body><input id="field" size="4" type=")" + std::string(type) +
                                  R"(" value=")" + std::string(value) + R"("></body>)",
                              std::string(noto_sans) + std::string(css));
    CHECK(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("field")) == RKUI_OK);
    for (const rkui_key_id key : keys) {
        CHECK(rkui_key(screen.get(), key, nullptr) == RKUI_OK);
    }
    CHECK(rakit::test::same(host.diagnostics.text(), ""));
    return frame_text(screen.get());
}

} // namespace

TEST_CASE("a password input draws one bullet for each character, and nothing of its text") {
    // The texture places are in the frame too, so no other glyph went into
    // the atlas.
    CHECK(rakit::test::same(input_frame("password", "Hi 5"), input_frame("text", bullets(4))));
    CHECK(rakit::test::same(input_frame("PassWord", "Hi 5"), input_frame("text", bullets(4))));
    // Characters of 2, 3 and 4 bytes, and one that the font does not have.
    CHECK(rakit::test::same(input_frame("password", "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"),
                            input_frame("text", bullets(3))));
    CHECK(rakit::test::same(input_frame("password", ""), input_frame("text", "")));
}

TEST_CASE("the spaces of a password show as bullets with each white-space and display") {
    for (const std::string_view css : {
             "input { white-space: normal }",
             "input { white-space: normal; display: flex }",
             "input { white-space: pre-line; display: inline }",
         }) {
        CHECK(rakit::test::same(input_frame("password", "  a  ", {}, css),
                                input_frame("text", bullets(5), {}, css)));
        CHECK(rakit::test::same(input_frame("password", "   ", {}, css),
                                input_frame("text", bullets(3), {}, css)));
    }
}

TEST_CASE("the caret and the scroll of a password input follow its bullets") {
    // The bullets are wider than the input.
    const std::string text = "a\xC3\xA9 iiiiiiiiiiiiiiiiiii";
    const std::string shown = bullets(22);
    CHECK(rakit::test::same(input_frame("password", text), input_frame("text", shown)));
    CHECK(rakit::test::same(
        input_frame("password", text, {RKUI_KEY_HOME, RKUI_KEY_RIGHT, RKUI_KEY_RIGHT}),
        input_frame("text", shown, {RKUI_KEY_HOME, RKUI_KEY_RIGHT, RKUI_KEY_RIGHT})));
    CHECK(rakit::test::same(input_frame("password", text, {RKUI_KEY_LEFT, RKUI_KEY_BACKSPACE}),
                            input_frame("text", shown, {RKUI_KEY_LEFT, RKUI_KEY_BACKSPACE})));
}

TEST_CASE("typed text in a password goes into the bound text, and shows as * with no bullet") {
    TestHost host;
    add_font(host);
    std::array<char, 16> secret{"ab"};
    const InputFixture screen(host,
                              R"(<body data-model="m"><input id="pin" type="password" )"
                              R"(data-value="secret"></body>)",
                              noto_sans, [&](rkui_context* context) {
                                  bind_text_buffer(context, model(context, "m"), "secret",
                                                   secret.data(), secret.size());
                              });
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("pin")) == RKUI_OK);
    const auto places = [](std::string_view value) {
        TestHost other;
        add_font(other);
        const InputFixture text(
            other, R"(<body><input value=")" + std::string(value) + R"("></body>)", noto_sans);
        CHECK(text.ok());
        return glyph_lefts(text.get());
    };
    CHECK(rakit::test::same(glyph_lefts(screen.get()), places("**")));

    CHECK(rkui_text_input(screen.get(), "\xC3\xA9 9", 4, nullptr) == RKUI_OK);
    CHECK(std::string(secret.data()) == "ab\xC3\xA9 9");
    CHECK(rakit::test::same(glyph_lefts(screen.get()), places("*****")));
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_BACKSPACE, nullptr) == RKUI_OK);

    CHECK(std::string(secret.data()) == "ab 9");
    CHECK(rakit::test::same(glyph_lefts(screen.get()), places("****")));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a change of the type from code hides and shows the text of an input") {
    TestHost host;
    add_font(host);
    const InputFixture screen(host, R"(<body><input id="pin" type="password" value="HiH"></body>)",
                              noto_sans);
    REQUIRE(screen.ok());
    const std::string hidden = glyph_lefts(screen.get());
    const auto set_type = [&](std::string_view type) {
        CHECK(rkui_element_set_attribute(screen.get(), screen.element("pin"), "type", 4,
                                         type.data(), type.size()) == RKUI_OK);
    };

    set_type("text");
    CHECK(glyph_lefts(screen.get()) != hidden);
    set_type("password");
    CHECK(rakit::test::same(glyph_lefts(screen.get()), hidden));
}

TEST_CASE("a password in a font with no bullet and no asterisk does not show its letters") {
    const auto frame = [](std::string_view type, std::string_view value) {
        TestHost host;
        host.files.add("letters.ttf", rakit::test::read_browser_file("fonts/Letters-Italic.ttf"));
        const InputFixture screen(host,
                                  R"(<body><input type=")" + std::string(type) + R"(" value=")" +
                                      std::string(value) + R"("></body>)",
                                  "@font-face { font-family: Letters; src: url(letters.ttf) }\n"
                                  "input { font-family: Letters }");
        CHECK(screen.ok());
        return frame_text(screen.get());
    };
    CHECK(rakit::test::same(frame("password", "abc"), frame("text", "***")));
}

TEST_CASE("disabled with one {{ }} expression follows its value at each update") {
    TestHost host;
    bool locked = false;
    const InputFixture screen(
        host,
        R"html(<body data-model="m"><button id="buy" disabled="{{locked}}" )html"
        R"html(data-on-click="buy()">Buy</button></body>)html",
        "body { margin: 0 } button { width: 100px; height: 30px; color: #00f }\n"
        "button:disabled { color: #f00 }",
        [&](rkui_context* context) {
            bind(context, model(context, "m"), "locked", RKUI_BINDING_BOOLEAN, &locked);
        });
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("buy", calls);
    const auto takes_focus = [&] {
        CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
        (void)rkui_set_focus(screen.get(), screen.element("buy"));
        rkui_element focused = 0;
        CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
        return focused != 0;
    };

    screen.click(50.0F, 15.0F);
    CHECK(calls.lines.size() == 1);
    CHECK(takes_focus());
    CHECK(screen.computed("buy", "color") == "rgb(0, 0, 255)");

    // The focused button gets disabled.
    locked = true;
    CHECK(screen.computed("buy", "color") == "rgb(255, 0, 0)");
    screen.click(50.0F, 15.0F);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);
    CHECK(calls.lines.size() == 1);
    CHECK(!takes_focus());

    locked = false;
    CHECK(screen.computed("buy", "color") == "rgb(0, 0, 255)");
    screen.click(50.0F, 15.0F);
    CHECK(calls.lines.size() == 2);
    CHECK(takes_focus());
}
