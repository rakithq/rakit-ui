// Tests of the pictures of the opacity groups of the backends
// (backends/common).
#include "frame.h"
#include "pictures.h"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "scissor.h"

#include <cstdint>
#include <vector>

namespace {

// Gives the pictures a frame with groups of these widths.
bool match(rkui_backend_pictures& pictures, const std::vector<float>& widths) {
    std::vector<rkui_draw_group> groups;
    for (const float width : widths) {
        rkui_draw_group group{};
        group.bounds.width = width;
        group.bounds.height = 100.0F;
        groups.push_back(group);
    }
    rkui_backend_frame frame{};
    frame.groups = groups.data();
    frame.group_count = static_cast<std::uint32_t>(groups.size());
    return rkui_backend_pictures_match(&pictures, &frame) != 0;
}

} // namespace

TEST_CASE("a new group has no picture yet, but its size") {
    rkui_backend_pictures pictures{};
    REQUIRE(match(pictures, {100.0F, 300.0F}));
    REQUIRE(pictures.count == 2);
    CHECK(pictures.old_count == 0);
    CHECK(pictures.items[0].width == rkui_backend_picture_size(100.0F));
    CHECK(pictures.items[1].width == rkui_backend_picture_size(300.0F));
    CHECK(pictures.items[1].height == rkui_backend_picture_size(100.0F));
    CHECK(pictures.items[0].texture == 0);
    CHECK(pictures.items[1].texture == 0);
    rkui_backend_pictures_release(&pictures);
    CHECK(pictures.items == nullptr);
}

TEST_CASE("one group gets the last picture of its size, and the others are left over") {
    rkui_backend_pictures pictures{};
    REQUIRE(match(pictures, {100.0F, 300.0F}));
    pictures.items[0].texture = 7;
    pictures.items[1].texture = 8;
    REQUIRE(match(pictures, {300.0F, 300.0F}));
    REQUIRE(pictures.count == 2);
    CHECK(pictures.items[0].texture == 8);
    CHECK(pictures.items[1].texture == 0);
    REQUIRE(pictures.old_count == 2);
    CHECK(pictures.old_items[0].texture == 7);
    CHECK(pictures.old_items[1].texture == 0);
    rkui_backend_pictures_release(&pictures);
}

TEST_CASE("a frame with no groups leaves all pictures over") {
    rkui_backend_pictures pictures{};
    REQUIRE(match(pictures, {100.0F}));
    pictures.items[0].texture = 7;
    REQUIRE(match(pictures, {}));
    CHECK(pictures.count == 0);
    REQUIRE(pictures.old_count == 1);
    CHECK(pictures.old_items[0].texture == 7);
    rkui_backend_pictures_release(&pictures);
}
