#include "rakit_test.hpp"
#include "rakit_ui.h"

TEST_CASE("library reports the version of its header") {
    CHECK(rkui_get_version() == RKUI_VERSION);
}

TEST_CASE("version packs major, minor and patch") {
    const uint32_t version = RKUI_MAKE_VERSION(3, 25, 1027);
    CHECK(RKUI_VERSION_GET_MAJOR(version) == 3);
    CHECK(RKUI_VERSION_GET_MINOR(version) == 25);
    CHECK(RKUI_VERSION_GET_PATCH(version) == 1027);
}
