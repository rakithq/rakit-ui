#include "draw_list_image.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The draw command of the first vertex with the color `red`, from a new
// frame.
std::optional<rkui_draw_command> command_of_color(const InputFixture& screen, std::uint8_t red) {
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        const rkui_draw_command& command = list.commands[index];
        if (command.index_count != 0 && list.vertices[command.vertex_offset].color[0] == red) {
            return command;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("the content of an overflow hidden box gets the scissor of its padding box") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { margin: 10px; width: 100px; height: 50px; padding: 4px; "
                              "border: 3px solid #000; overflow: hidden }\n"
                              "#item { height: 200px; background-color: #fe0000 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_draw_command> item = command_of_color(screen, 0xfe);

    REQUIRE(item.has_value());
    CHECK(item->use_scissor == 1);
    CHECK(item->scissor.x == 13.0F);
    CHECK(item->scissor.y == 13.0F);
    CHECK(item->scissor.width == 108.0F);
    CHECK(item->scissor.height == 58.0F);
}

namespace {

// A panel of 100 x 50 px at (0, 0) with 3 items of 40 px: a scroll height of
// 120 px, so the content can move 70 px.
constexpr const char* list_html = R"(<div id="panel"><div id="a" class="item"></div>)"
                                  R"(<div class="item"></div><div class="item"></div></div>)";

std::string list_css(std::string_view overflow) {
    return "body { margin: 0 }\n#panel { width: 100px; height: 50px; overflow: " +
           std::string(overflow) + " }\n.item { height: 40px }";
}

// Sends a wheel event and gives the used flag.
std::uint32_t wheel(const InputFixture& screen, float x_delta, float y_delta) {
    std::uint32_t used = 7;
    CHECK(rkui_pointer_wheel(screen.get(), x_delta, y_delta, &used) == RKUI_OK);
    return used;
}

} // namespace

TEST_CASE("a wheel over a scroll panel scrolls it, and the next update moves its content") {
    TestHost host;
    const InputFixture screen(host, list_html, list_css("scroll"));
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 0.0F, 30.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 30.0F);
    CHECK(screen.layout("a").border_box.y == -30.0F);
}

TEST_CASE("two wheel events before an update scroll by both deltas") {
    TestHost host;
    const InputFixture screen(host, list_html, list_css("auto"));
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 0.0F, 30.0F) == 1);
    CHECK(wheel(screen, 0.0F, 25.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 55.0F);
}

TEST_CASE("a wheel over an overflow hidden panel does not scroll it") {
    TestHost host;
    const InputFixture screen(host, list_html, list_css("hidden"));
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 0.0F, 30.0F) == 0);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 0.0F);
}

TEST_CASE("a wheel over a panel at the end of its scroll scrolls the panel around it") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="outer"><div id="panel"><div class="item"></div>)"
                              R"(<div class="item"></div></div><div class="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#outer { width: 200px; height: 60px; overflow: auto }\n"
                              "#panel { width: 100px; height: 50px; overflow: auto }\n"
                              ".item { height: 40px }");
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 0.0F, 100.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(screen.layout("panel").scroll_y == 30.0F);
    CHECK(screen.layout("outer").scroll_y == 0.0F);

    CHECK(wheel(screen, 0.0F, 100.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(screen.layout("outer").scroll_y == 30.0F);
}

TEST_CASE("a wheel with the pointer out of the viewport scrolls around the focused element") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="panel"><button id="first" class="item"></button>)"
                              R"(<div class="item"></div><div class="item"></div></div>)",
                              list_css("auto") + "\nbutton { display: block }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("first")) == RKUI_OK);
    std::uint32_t used = 7;
    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);

    CHECK(wheel(screen, 0.0F, 20.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 20.0F);
}

TEST_CASE("a wheel that no scroll container can take is not used") {
    TestHost host;
    const InputFixture screen(host, list_html, list_css("auto"));
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 0.0F, -10.0F) == 0);
    CHECK(wheel(screen, 15.0F, 0.0F) == 0);
    (void)screen.move(300.0F, 300.0F);
    CHECK(wheel(screen, 0.0F, 10.0F) == 0);
}

TEST_CASE("after a wheel scroll, the element that comes under a still pointer gets the hover") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="panel"><div id="a" class="item"></div>)"
                              R"(<div id="b" class="item"></div><div class="item"></div></div>)",
                              list_css("auto") + "\n.item:hover { background-color: #00ff00 }");
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);
    CHECK(screen.computed("a", "background-color") == "rgb(0, 255, 0)");

    CHECK(wheel(screen, 0.0F, 40.0F) == 1);

    CHECK(screen.computed("a", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed("b", "background-color") == "rgb(0, 255, 0)");
}

namespace {

// A panel of 100 x 50 px at (0, 0) with 4 buttons of 30 px, b1 to b4.
constexpr const char* menu_html =
    R"(<div id="panel"><button id="b1"></button><button id="b2"></button>)"
    R"(<button id="b3"></button><button id="b4"></button></div>)";
constexpr const char* menu_css = "body { margin: 0 }\n"
                                 "#panel { width: 100px; height: 50px; overflow: hidden }\n"
                                 "button { display: block; width: 100px; height: 30px; "
                                 "padding: 0; border: 0 }";

std::uint32_t navigate(const InputFixture& screen, rkui_nav_direction direction) {
    std::uint32_t used = 7;
    CHECK(rkui_navigate(screen.get(), direction, &used) == RKUI_OK);
    return used;
}

} // namespace

TEST_CASE("a focus move to an element out of its scroll panel scrolls the least to show it") {
    TestHost host;
    const InputFixture screen(host, menu_html, menu_css);
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("b1")) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    // b2 is at 30 to 60: its bottom comes to the bottom of the panel.
    CHECK(screen.layout("panel").scroll_y == 10.0F);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(screen.layout("panel").scroll_y == 70.0F);

    CHECK(navigate(screen, RKUI_NAV_UP) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    // b3 is at 60 to 90: its top comes to the top of the panel.
    CHECK(screen.layout("panel").scroll_y == 60.0F);
}

TEST_CASE("the pointer does not hit content that a scroll panel clips") {
    TestHost host;
    const InputFixture screen(host, list_html,
                              list_css("hidden") + "\n.item:hover { background-color: #00ff00 }");
    REQUIRE(screen.ok());

    // The third item is at y 80 to 120, under the panel, which ends at 50.
    CHECK(screen.move(50.0F, 90.0F) == 0);
    CHECK(screen.move(50.0F, 45.0F) == 1);
}

TEST_CASE("an absolute box held outside an overflow box is not in its clip, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="holder"><div id="panel">)"
                              R"(<div id="badge"></div></div></div>)",
                              "body { margin: 0 }\n"
                              "#holder { position: relative; width: 200px; height: 200px }\n"
                              "#panel { width: 50px; height: 50px; overflow: hidden }\n"
                              "#badge { position: absolute; left: 100px; top: 100px; "
                              "width: 20px; height: 20px; background-color: #fd0000 }\n"
                              "#badge:hover { background-color: #00ff00 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_draw_command> badge = command_of_color(screen, 0xfd);
    REQUIRE(badge.has_value());
    CHECK(badge->use_scissor == 0);
    CHECK(screen.move(110.0F, 110.0F) == 1);
    CHECK(screen.computed("badge", "background-color") == "rgb(0, 255, 0)");
}

namespace {

// The clip of the draw command of the first vertex with the color `red`.
std::optional<rkui_command_clip> clip_of_color(const InputFixture& screen, std::uint8_t red) {
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        const rkui_draw_command& command = list.commands[index];
        if (command.index_count != 0 && list.vertices[command.vertex_offset].color[0] == red) {
            return list.clips[index];
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("an overflow hidden box with round corners clips its children to its round padding "
          "box") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 50px; border: 3px solid #000; "
                              "border-radius: 10px; overflow: hidden }\n"
                              "#item { height: 200px; background-color: #fe0000 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_command_clip> clip = clip_of_color(screen, 0xfe);

    REQUIRE(clip.has_value());
    CHECK(clip->kind == RKUI_CLIP_ROUNDED_RECT);
    CHECK(clip->shape.rect.x == 3.0F);
    CHECK(clip->shape.rect.y == 3.0F);
    CHECK(clip->shape.rect.width == 100.0F);
    CHECK(clip->shape.rect.height == 50.0F);
    for (const float radius : clip->shape.radii) {
        CHECK(radius == 7.0F);
    }
    const std::array<float, 6> identity = {1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F};
    CHECK(std::ranges::equal(clip->to_shape, identity));
}

TEST_CASE("an overflow hidden box with square corners and no turn gives only a scissor") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 50px; overflow: hidden }\n"
                              "#item { height: 200px; background-color: #fe0000 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_command_clip> clip = clip_of_color(screen, 0xfe);

    REQUIRE(clip.has_value());
    CHECK(clip->kind == RKUI_CLIP_NONE);
}

TEST_CASE("pixels of a child in the round corner of its overflow hidden parent stay empty") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 40px; height: 40px; border-radius: 20px; "
                              "overflow: hidden }\n"
                              "#item { height: 40px; background-color: #000 }");
    REQUIRE(screen.ok());
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);

    const rakit::test::GrayImage image = rakit::test::draw_image(list, host.textures, 40, 40);

    // The background is white: the corner pixel is out of the circle, the
    // center is black.
    CHECK(image.pixels[0] == 255);
    CHECK(image.pixels[(20 * 40) + 20] == 0);
    CHECK(image.pixels[(20 * 40) + 0] < 128);
}

namespace {

// A scroll panel of 100 x 100 px in a positioned holder, with a tall child
// and an absolute box that the holder holds, outside the panel.
constexpr const char* escape_html = R"(<div id="holder"><div id="panel"><div id="tall"></div>)"
                                    R"(<div id="esc" tabindex="0"></div></div></div>)";
constexpr const char* escape_css =
    "body { margin: 0 }\n"
    "#holder { position: relative; width: 400px; height: 400px }\n"
    "#panel { width: 100px; height: 100px; overflow: auto }\n"
    "#tall { height: 300px }\n"
    "#esc { position: absolute; left: 200px; top: 150px; width: 50px; height: 50px }";

} // namespace

TEST_CASE("a wheel over an absolute box that a scroll panel does not hold does not scroll it") {
    TestHost host;
    const InputFixture screen(host, escape_html, escape_css);
    REQUIRE(screen.ok());
    (void)screen.move(220.0F, 170.0F);

    CHECK(wheel(screen, 0.0F, 40.0F) == 0);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 0.0F);
}

TEST_CASE("a focus on an absolute box that a scroll panel does not hold does not scroll it") {
    TestHost host;
    const InputFixture screen(host, escape_html, escape_css);
    REQUIRE(screen.ok());

    CHECK(rkui_set_focus(screen.get(), screen.element("esc")) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 0.0F);
}

TEST_CASE("a focus right after a scroll from code shows the element at the next update") {
    TestHost host;
    const InputFixture screen(host, menu_html, menu_css);
    REQUIRE(screen.ok());
    CHECK(rkui_element_set_scroll(screen.get(), screen.element("panel"), 0.0F, 70.0F) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    // b4 is at 90 to 120 in the content: it shows now. The new scroll to 0
    // would hide it, so the focus keeps the bottom of b4 at the bottom.
    CHECK(rkui_element_set_scroll(screen.get(), screen.element("panel"), 0.0F, 0.0F) == RKUI_OK);
    CHECK(rkui_set_focus(screen.get(), screen.element("b4")) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 70.0F);
}

TEST_CASE("rkui_set_focus on an element larger than its panel shows its top left corner") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="panel"><div id="pad"></div>)"
                              R"(<button id="big"></button></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 50px; overflow: hidden }\n"
                              "#pad { height: 100px }\n"
                              "#big { display: block; width: 100px; height: 80px; padding: 0; "
                              "border: 0 }");
    REQUIRE(screen.ok());

    CHECK(rkui_set_focus(screen.get(), screen.element("big")) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 100.0F);
}

TEST_CASE("the pointer does not hit a child in the cut round corner of its overflow parent") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="round"><div id="inside"></div></div>)",
                              "body { margin: 0 }\n"
                              "#round { width: 100px; height: 100px; border-radius: 50px; "
                              "overflow: hidden }\n"
                              "#inside { height: 100px }\n"
                              "#inside:hover { background-color: #00ff00 }");
    REQUIRE(screen.ok());

    CHECK(screen.move(3.0F, 3.0F) == 1);
    CHECK(screen.computed("inside", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.move(50.0F, 50.0F) == 1);
    CHECK(screen.computed("inside", "background-color") == "rgb(0, 255, 0)");
}

TEST_CASE("children of two round panels with other clips get draw commands of their own") {
    TestHost host;
    // The panels have the same padding box, so the same scissor, but other
    // radii.
    const InputFixture screen(host,
                              R"(<div class="panel"><div class="item"></div></div>)"
                              R"(<div class="panel second"><div class="item"></div></div>)",
                              "body { margin: 0 }\n"
                              ".panel { width: 50px; height: 50px; border-radius: 10px; "
                              "overflow: hidden }\n"
                              ".second { position: absolute; left: 0; top: 0; "
                              "border-radius: 20px }\n"
                              ".item { height: 50px; background-color: #fe0000 }");
    REQUIRE(screen.ok());
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);

    std::vector<float> radii;
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        if (list.clips[index].kind == RKUI_CLIP_ROUNDED_RECT) {
            radii.push_back(list.clips[index].shape.radii[0]);
        }
    }

    CHECK((radii == std::vector<float>{10.0F, 20.0F}));
}

TEST_CASE("an overflow hidden box that a transform turns gives its children a turned clip") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="item"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 100px; overflow: hidden; "
                              "transform: rotate(30deg) }\n"
                              "#item { height: 200px; background-color: #fe0000 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_command_clip> clip = clip_of_color(screen, 0xfe);

    REQUIRE(clip.has_value());
    CHECK(clip->kind == RKUI_CLIP_ROUNDED_RECT);
    // rotate(30deg) around the center (50, 50) puts the top left corner of
    // the box at this draw list point; the matrix takes it back to (0, 0).
    const double angle = 30.0 * std::numbers::pi / 180.0;
    const auto corner_x =
        static_cast<float>(50.0 - (50.0 * std::cos(angle)) + (50.0 * std::sin(angle)));
    const auto corner_y =
        static_cast<float>(50.0 - (50.0 * std::sin(angle)) - (50.0 * std::cos(angle)));
    const float box_x =
        (clip->to_shape[0] * corner_x) + (clip->to_shape[2] * corner_y) + clip->to_shape[4];
    const float box_y =
        (clip->to_shape[1] * corner_x) + (clip->to_shape[3] * corner_y) + clip->to_shape[5];
    CHECK(std::fabs(box_x) < 1e-3F);
    CHECK(std::fabs(box_y) < 1e-3F);
}

TEST_CASE("an absolute box in a transformed overflow box is in its clip, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="badge"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 100px; overflow: hidden; "
                              "transform: translate(10px, 0) }\n"
                              "#badge { position: absolute; right: -30px; top: 0; width: 40px; "
                              "height: 20px; background-color: #fe0000 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_draw_command> badge = command_of_color(screen, 0xfe);

    REQUIRE(badge.has_value());
    CHECK(badge->use_scissor == 1);
    CHECK(badge->scissor.x == 10.0F);
    CHECK(badge->scissor.width == 100.0F);
}

TEST_CASE("overflow hidden on an inline span does not clip or hide its line, as in Chrome") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div><span style="overflow: hidden">x)"
                              R"(<button id="press" style="display: inline-block; height: 60px; )"
                              R"(width: 40px; background-color: #fe0000"></button></span></div>)",
                              "body { margin: 0 }\n#press:hover { color: #00ff00 }");
    REQUIRE(screen.ok());

    const std::optional<rkui_draw_command> press = command_of_color(screen, 0xfe);
    REQUIRE(press.has_value());
    CHECK(press->use_scissor == 0);
    const rkui_element_layout box = screen.layout("press");
    CHECK(screen.move(box.border_box.x + 20.0F, box.border_box.y + 30.0F) == 1);
    CHECK(screen.computed("press", "color") == "rgb(0, 255, 0)");
}

TEST_CASE("a gamepad move down reaches the next row of a panel at the bottom of the viewport") {
    TestHost host;
    // The viewport is 600 px high. The panel is at 300 to 600, so b4 at 600
    // to 700 is out of the viewport until the panel scrolls.
    const InputFixture screen(
        host,
        R"(<div id="panel"><button id="b1"></button><button id="b2">)"
        R"(</button><button id="b3"></button><button id="b4"></button></div>)",
        "body { margin: 0 }\n"
        "#panel { margin-top: 300px; width: 100px; height: 300px; "
        "overflow: hidden }\n"
        "button { display: block; width: 100px; height: 100px; "
        "padding: 0; border: 0 }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("b3")) == RKUI_OK);

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_y == 100.0F);
}

TEST_CASE("a focus style that makes the element taller still shows all of it after the focus") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="panel"><button id="b1"></button><button id="b2">)"
                              R"(</button><button id="b3"></button><button id="b4"></button>)"
                              R"(<button id="b5"></button></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 100px; overflow: hidden }\n"
                              "button { display: block; width: 100px; height: 30px; "
                              "padding: 0; border: 0 }\n"
                              "button:focus { height: 60px }");
    REQUIRE(screen.ok());

    CHECK(rkui_set_focus(screen.get(), screen.element("b3")) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    // b3 is at 60 to 120 with its focus style: the panel shows 20 to 120.
    CHECK(screen.layout("panel").scroll_y == 20.0F);
    CHECK(screen.layout("b3").border_box.y == 40.0F);
}

TEST_CASE("wheel and set scroll reject a null context, values that are not finite and bad "
          "handles") {
    TestHost host;
    const InputFixture screen(host, list_html, list_css("auto"));
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);
    const float not_a_number = std::numeric_limits<float>::quiet_NaN();
    const float infinite = std::numeric_limits<float>::infinity();
    std::uint32_t used = 7;

    CHECK(rkui_pointer_wheel(nullptr, 0.0F, 10.0F, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    used = 7;
    CHECK(rkui_pointer_wheel(screen.get(), not_a_number, 10.0F, &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_pointer_wheel(screen.get(), 0.0F, infinite, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_pointer_wheel(screen.get(), 0.0F, 10.0F, nullptr) == RKUI_OK);
    const rkui_element panel = screen.element("panel");
    CHECK(rkui_element_set_scroll(nullptr, panel, 0.0F, 1.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_scroll(screen.get(), panel, 0.0F, not_a_number) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_scroll(screen.get(), panel, -infinite, 0.0F) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_scroll(screen.get(), panel ^ (std::uint64_t{1} << 63U), 0.0F, 1.0F) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    // Only the valid wheel scrolled.
    CHECK(screen.layout("panel").scroll_y == 10.0F);
}

TEST_CASE("a wheel to the side scrolls a wide panel to the left") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="panel"><div id="wide"></div></div>)",
                              "body { margin: 0 }\n"
                              "#panel { width: 100px; height: 50px; overflow-x: auto }\n"
                              "#wide { width: 300px; height: 20px }");
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 25.0F);

    CHECK(wheel(screen, 500.0F, 0.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.layout("panel").scroll_x == 200.0F);
    CHECK(screen.layout("wide").border_box.x == -200.0F);
}
