#include "rakit_test.hpp"
#include "rakit_ui.h"

TEST_CASE("library reports the version of its header") {
    CHECK(rkui_get_version() == RKUI_VERSION);
}

TEST_CASE("version packs major, minor and patch into 10, 10 and 12 bits") {
    CHECK(RKUI_MAKE_VERSION(3, 25, 1027) == 0x00C19403u);
    CHECK(RKUI_MAKE_VERSION(1, 0, 0) == 0x00400000u);
    CHECK(RKUI_MAKE_VERSION(0, 1, 0) == 0x00001000u);
    CHECK(RKUI_MAKE_VERSION(0, 0, 1) == 0x00000001u);
    CHECK(RKUI_MAKE_VERSION(1023, 1023, 4095) == 0xFFFFFFFFu);
}

TEST_CASE("version unpacks major, minor and patch") {
    const uint32_t version = RKUI_MAKE_VERSION(3, 25, 1027);
    CHECK(RKUI_VERSION_GET_MAJOR(version) == 3);
    CHECK(RKUI_VERSION_GET_MINOR(version) == 25);
    CHECK(RKUI_VERSION_GET_PATCH(version) == 1027);
    CHECK(RKUI_VERSION_GET_MAJOR(0xFFFFFFFFu) == 1023);
    CHECK(RKUI_VERSION_GET_MINOR(0xFFFFFFFFu) == 1023);
    CHECK(RKUI_VERSION_GET_PATCH(0xFFFFFFFFu) == 4095);
}
