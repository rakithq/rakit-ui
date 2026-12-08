#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstdint>
#include <string>

using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The red channel of the first vertex of each quad of a new frame, in draw
// order, such as "2 1": the tests give each box its own red value.
std::string paint_order(const InputFixture& screen) {
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    std::string order;
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        const rkui_draw_command& command = list.commands[index];
        for (std::uint32_t quad = 0; quad < command.index_count / 6; ++quad) {
            if (!order.empty()) {
                order += ' ';
            }
            order += std::to_string(list.vertices[command.vertex_offset + (quad * 4)].color[0]);
        }
    }
    return order;
}

// Boxes of 50 x 50 px that overlap: each class sets a red value (1 to 4).
constexpr const char* boxes_css = "body { margin: 0 }\n"
                                  "div { width: 50px; height: 50px }\n"
                                  ".r1 { background-color: #010000 }\n"
                                  ".r2 { background-color: #020000 }\n"
                                  ".r3 { background-color: #030000 }\n"
                                  ".r4 { background-color: #040000 }\n"
                                  ".up { margin-top: -50px }\n"
                                  ".rel { position: relative }\n";

} // namespace

TEST_CASE("stacking: a positioned box with a higher z-index paints over a later positioned box") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div class="r1 rel" style="z-index: 2"></div>)"
                              R"(<div class="r2 rel up" style="z-index: 1"></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(paint_order(screen) == "2 1");
}

TEST_CASE("stacking: the pointer hits the positioned box with the higher z-index") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="high" class="r1 rel" style="z-index: 2"></div>)"
                              R"(<div id="low" class="r2 rel up" style="z-index: 1"></div>)",
                              std::string(boxes_css) + "div:hover { background-color: #00ff00 }");
    REQUIRE(screen.ok());

    CHECK(screen.move(25.0F, 25.0F) == 1);

    CHECK(screen.computed("high", "background-color") == "rgb(0, 255, 0)");
    CHECK(screen.computed("low", "background-color") == "rgb(2, 0, 0)");
}

TEST_CASE("stacking: a positioned box paints over a later box in the flow") {
    TestHost host;
    const InputFixture screen(host, R"(<div class="r1 rel"></div><div class="r2 up"></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(paint_order(screen) == "2 1");
}

TEST_CASE("stacking: a negative z-index paints over the box of its context and under its flow") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div class="r1 rel" style="z-index: 0"><div class="r2"></div>)"
                              R"(<div class="r3 rel up" style="z-index: -1"></div></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(paint_order(screen) == "1 3 2");
}

TEST_CASE("stacking: a transformed box paints over the next box in the flow, as in Chrome") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<div class="r1" style="transform: scale(1.1)"></div><div class="r2 up"></div>)html",
        boxes_css);
    REQUIRE(screen.ok());

    CHECK(paint_order(screen) == "2 1");
}

TEST_CASE("stacking: z-index sorts layers only in their stacking context") {
    TestHost host;
    // r1 makes a context with z-index 1: its child with z-index 9 stays in
    // it, under r3 with z-index 2.
    const InputFixture screen(host,
                              R"(<div class="r1 rel" style="z-index: 1">)"
                              R"(<div class="r2 rel" style="z-index: 9"></div></div>)"
                              R"(<div class="r3 rel up" style="z-index: 2"></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(paint_order(screen) == "1 2 3");
}

TEST_CASE("stacking: top and left of a positioned box move with a transition, as in Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="tip" class="r1"></div>)",
                              std::string(boxes_css) +
                                  "#tip { position: absolute; top: 0; left: -40px; "
                                  "transition: top 1s linear, left 1s linear }\n"
                                  "#tip:hover { top: 20px; left: 0 }");
    REQUIRE(screen.ok());
    CHECK(screen.move(5.0F, 5.0F) == 1);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(rkui_update(screen.get(), 0.5F) == RKUI_OK);

    CHECK(screen.computed("tip", "top") == "10px");
    CHECK(screen.computed("tip", "left") == "-20px");
}

TEST_CASE("stacking: z-index computes auto or an integer, and other values warn") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="a"></div><div id="b" style="z-index: -3"></div>)"
                              R"(<div id="c" style="z-index: 99999999999"></div>)"
                              R"(<div id="d" style="z-index: 1.5"></div>)",
                              "");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "z-index") == "auto");
    CHECK(screen.computed("b", "z-index") == "-3");
    CHECK(screen.computed("c", "z-index") == "2147483647");
    CHECK(screen.computed("d", "z-index") == "auto");
    CHECK(host.diagnostics.text().contains("z-index"));
}

TEST_CASE("stacking: a top-level absolute box goes to its insets and takes no place in the flow") {
    TestHost host;
    // The page has no html or body element: the boxes are top-level.
    const InputFixture screen(host,
                              R"(<div id="first" class="r1"></div>)"
                              R"(<div id="over" class="r2" style="position: absolute; top: 5px; )"
                              R"(left: 7px"></div><div id="after" class="r3"></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(screen.layout("over").border_box.x == 7.0F);
    CHECK(screen.layout("over").border_box.y == 5.0F);
    CHECK(screen.layout("after").border_box.y == 50.0F);
}

TEST_CASE("stacking: z-index has no effect on a box that is not positioned or a flex item") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div class="r1" style="transform: scale(1); )html"
                              R"html(z-index: 5"></div><div class="r2 rel up"></div>)html",
                              boxes_css);
    REQUIRE(screen.ok());

    // Both are layers with z-index 0 in tree order, as in Chrome.
    CHECK(paint_order(screen) == "1 2");
}

TEST_CASE("stacking: a top-level absolute box with no insets stays at its place in the flow") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div class="r1"></div>)"
                              R"(<div id="over" class="r2" style="position: absolute"></div>)",
                              boxes_css);
    REQUIRE(screen.ok());

    CHECK(screen.layout("over").border_box.y == 50.0F);
}
