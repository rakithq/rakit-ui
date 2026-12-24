// Tests of the copy of a draw list of the backends (backends/common).
#include "frame.h"
#include "rakit_test.hpp"
#include "rakit_ui.h"

#include <initializer_list>
#include <limits>

namespace {

bool same_rect(const rkui_rect& rect, const rkui_rect& expected) {
    return rect.x == expected.x && rect.y == expected.y && rect.width == expected.width &&
           rect.height == expected.height;
}

} // namespace

TEST_CASE("the scale of a frame changes the scissors and the bounds of the groups") {
    rkui_draw_command command{};
    command.use_scissor = 1;
    command.scissor = {.x = 1.0F, .y = 2.0F, .width = 3.5F, .height = 4.0F};
    rkui_draw_group group{};
    group.bounds = {.x = 0.5F, .y = 1.0F, .width = 10.5F, .height = 20.0F};
    rkui_backend_frame frame{};
    frame.commands = &command;
    frame.command_count = 1;
    frame.groups = &group;
    frame.group_count = 1;
    rkui_backend_frame_scale(&frame, 2.0F);
    CHECK(same_rect(command.scissor, {.x = 2.0F, .y = 4.0F, .width = 7.0F, .height = 8.0F}));
    CHECK(same_rect(group.bounds, {.x = 1.0F, .y = 2.0F, .width = 21.0F, .height = 40.0F}));
}

TEST_CASE("the bounds of a group come back to whole pixels at each pixel ratio") {
    // The library divides whole pixels by the ratio.
    for (const float ratio : {0.75F, 1.1F, 1.25F, 1.5F, 1.75F, 2.625F, 3.0F}) {
        for (int edge = 0; edge < 4000; edge += 7) {
            const auto left = static_cast<float>(edge);
            const auto width = static_cast<float>(edge % 1000);
            rkui_draw_group group{};
            group.bounds = {
                .x = left / ratio,
                .y = width / ratio,
                .width = width / ratio,
                .height = left / ratio,
            };
            rkui_backend_frame frame{};
            frame.groups = &group;
            frame.group_count = 1;
            rkui_backend_frame_scale(&frame, ratio);
            REQUIRE(
                same_rect(group.bounds, {.x = left, .y = width, .width = width, .height = left}));
        }
    }
}

TEST_CASE("a pixel ratio that is too large gives bounds that no texture has") {
    rkui_draw_group group{};
    group.bounds = {.x = 0.0F, .y = 1.0F, .width = 100.0F, .height = 1.0F};
    rkui_backend_frame frame{};
    frame.groups = &group;
    frame.group_count = 1;
    rkui_backend_frame_scale(&frame, std::numeric_limits<float>::max());
    constexpr float largest = 16777216.0F;
    CHECK(same_rect(group.bounds, {.x = 0.0F, .y = largest, .width = largest, .height = 0.0F}));
}
