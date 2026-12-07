#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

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
