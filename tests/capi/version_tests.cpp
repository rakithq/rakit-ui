#include "rakit_test.hpp"
#include "rakit_ui.h"

#include <cstdint>

TEST_CASE("library reports the version of its header") {
    CHECK(rkui_get_version() == RKUI_VERSION);
}

TEST_CASE("version packs major, minor and patch into 10, 10 and 12 bits") {
    CHECK(RKUI_MAKE_VERSION(3, 25, 1027) == 0x00C19403U);
    CHECK(RKUI_MAKE_VERSION(1, 0, 0) == 0x00400000U);
    CHECK(RKUI_MAKE_VERSION(0, 1, 0) == 0x00001000U);
    CHECK(RKUI_MAKE_VERSION(0, 0, 1) == 0x00000001U);
    CHECK(RKUI_MAKE_VERSION(1023, 1023, 4095) == 0xFFFFFFFFU);
}

TEST_CASE("version unpacks major, minor and patch") {
    const std::uint32_t version = RKUI_MAKE_VERSION(3, 25, 1027);
    CHECK(RKUI_VERSION_GET_MAJOR(version) == 3);
    CHECK(RKUI_VERSION_GET_MINOR(version) == 25);
    CHECK(RKUI_VERSION_GET_PATCH(version) == 1027);
    CHECK(RKUI_VERSION_GET_MAJOR(0xFFFFFFFFU) == 1023);
    CHECK(RKUI_VERSION_GET_MINOR(0xFFFFFFFFU) == 1023);
    CHECK(RKUI_VERSION_GET_PATCH(0xFFFFFFFFU) == 4095);
}
