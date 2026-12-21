// Tests of the --scale option of the text sample through the C API: the code
// of the sample (scaled_list.c) scales a draw list, and the CPU copy of the
// reference shaders draws it.
#include "draw_list_image.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "scaled_list.h"
#include "test_host.hpp"

#include <cstdint>

using rakit::test::draw_image;
using rakit::test::GrayImage;
using rakit::test::InputFixture;
using rakit::test::largest_difference;
using rakit::test::TestHost;

namespace {

constexpr const char* panel_html = R"(<div id="panel"><div id="item"></div></div>)";

// Runs a frame and gives its draw list.
rkui_draw_list next_list(const InputFixture& screen) {
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    return list;
}

} // namespace

TEST_CASE("a scaled draw list has the pixels of a page with larger round clips") {
    // The panels are not at the origin, so a wrong offset of the clip shows.
    TestHost small_host;
    const InputFixture small_screen(small_host, panel_html,
                                    "body { margin: 0 }\n"
                                    "#panel { margin: 10px; width: 40px; height: 40px; "
                                    "border-radius: 20px; overflow: hidden }\n"
                                    "#item { height: 40px; background-color: #000 }");
    TestHost large_host;
    const InputFixture large_screen(large_host, panel_html,
                                    "body { margin: 0 }\n"
                                    "#panel { margin: 20px; width: 80px; height: 80px; "
                                    "border-radius: 40px; overflow: hidden }\n"
                                    "#item { height: 80px; background-color: #000 }");
    REQUIRE(small_screen.ok());
    REQUIRE(large_screen.ok());
    constexpr std::uint32_t size = 120;
    const rkui_draw_list small_list = next_list(small_screen);
    const rkui_draw_list large_list = next_list(large_screen);

    scaled_list copy{};
    rkui_draw_list scaled{};
    REQUIRE(scaled_list_fill(&copy, &small_list, 2.0F, &scaled) == 1);
    const GrayImage image = draw_image(scaled, small_host.textures, size, size);
    scaled_list_free(&copy);

    const GrayImage expected = draw_image(large_list, large_host.textures, size, size);
    // The center of the panel is black, and its corner stays white.
    CHECK(expected.pixels[(60 * size) + 60] == 0);
    CHECK(expected.pixels[(21 * size) + 21] == 255);
    CHECK(largest_difference(image, expected, 0, 0, size, size) <= 1);
}