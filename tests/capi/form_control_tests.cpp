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
#include <string>
#include <string_view>

using rakit::test::bind;
using rakit::test::bind_list;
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

// Makes a model with the name `name`.
rkui_model model(rkui_context* context, std::string_view name) {
    rkui_model made = 0;
    CHECK(rkui_model_create(context, name.data(), name.size(), &made) == RKUI_OK);
    return made;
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
