// Tests of the scissor rules and the picture sizes of the SDL3 GPU backend
// (backends/sdl3_gpu).
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "scissor.h"

#include <initializer_list>
#include <limits>

TEST_CASE("a scissor edge in the target goes to the nearest pixel") {
    CHECK(rkui_sdl3_gpu_scissor_edge(0.0F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(0.4F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(0.5F, 100) == 1);
    CHECK(rkui_sdl3_gpu_scissor_edge(12.0F, 100) == 12);
    CHECK(rkui_sdl3_gpu_scissor_edge(12.6F, 100) == 13);
    CHECK(rkui_sdl3_gpu_scissor_edge(99.4F, 100) == 99);
}

TEST_CASE("a scissor edge out of the target goes to the edge of the target") {
    CHECK(rkui_sdl3_gpu_scissor_edge(-0.6F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(-40.0F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(99.5F, 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(140.0F, 100) == 100);
}

TEST_CASE("a scissor edge that does not fit in an int stays in the target") {
    // An axis that does not clip has edges at 1e9 px, before a transform.
    CHECK(rkui_sdl3_gpu_scissor_edge(-1.0e9F, 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(1.0e12F, 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(std::numeric_limits<float>::infinity(), 100) == 100);
    CHECK(rkui_sdl3_gpu_scissor_edge(-std::numeric_limits<float>::infinity(), 100) == 0);
    CHECK(rkui_sdl3_gpu_scissor_edge(std::numeric_limits<float>::quiet_NaN(), 100) == 0);
}

namespace {

rkui_draw_command clipped_command(float left, float top, float width, float height) {
    rkui_draw_command command{};
    command.use_scissor = 1;
    command.scissor = {.x = left, .y = top, .width = width, .height = height};
    return command;
}

bool same_area(const rkui_sdl3_gpu_area& area, const rkui_sdl3_gpu_area& expected) {
    return area.left == expected.left && area.top == expected.top && area.right == expected.right &&
           area.bottom == expected.bottom;
}

} // namespace

TEST_CASE("the scissor of a command starts at the corner of the picture") {
    // The picture shows the pixels (100, 40) to (300, 140) of the screen.
    const rkui_sdl3_gpu_area area = {.left = 100, .top = 40, .right = 300, .bottom = 140};
    rkui_sdl3_gpu_area out{};
    const rkui_draw_command open{};
    REQUIRE(rkui_sdl3_gpu_scissor(&open, &area, &out) == 1);
    CHECK(same_area(out, {.left = 0, .top = 0, .right = 200, .bottom = 100}));
    const rkui_draw_command inside = clipped_command(120.0F, 50.0F, 30.0F, 20.0F);
    REQUIRE(rkui_sdl3_gpu_scissor(&inside, &area, &out) == 1);
    CHECK(same_area(out, {.left = 20, .top = 10, .right = 50, .bottom = 30}));
    const rkui_draw_command larger = clipped_command(0.0F, 0.0F, 1000.0F, 1000.0F);
    REQUIRE(rkui_sdl3_gpu_scissor(&larger, &area, &out) == 1);
    CHECK(same_area(out, {.left = 0, .top = 0, .right = 200, .bottom = 100}));
}

TEST_CASE("a command with its scissor out of the picture draws nothing") {
    const rkui_sdl3_gpu_area area = {.left = 100, .top = 40, .right = 300, .bottom = 140};
    rkui_sdl3_gpu_area out{};
    for (const rkui_draw_command& command : {
             clipped_command(0.0F, 0.0F, 100.0F, 200.0F),
             clipped_command(300.0F, 40.0F, 50.0F, 50.0F),
             clipped_command(100.0F, 0.0F, 50.0F, 40.0F),
             clipped_command(100.0F, 140.0F, 50.0F, 9.0F),
             clipped_command(120.0F, 50.0F, 0.0F, 20.0F),
         }) {
        CHECK(rkui_sdl3_gpu_scissor(&command, &area, &out) == 0);
    }
}

TEST_CASE("the texture of a picture has a size in steps of 64 pixels") {
    CHECK(rkui_sdl3_gpu_picture_size(0.0F) == 64);
    CHECK(rkui_sdl3_gpu_picture_size(64.0F) == 64);
    CHECK(rkui_sdl3_gpu_picture_size(64.25F) == 128);
    CHECK(rkui_sdl3_gpu_picture_size(1920.0F) == 1920);
    CHECK(rkui_sdl3_gpu_picture_size(1921.0F) == 1984);
}
