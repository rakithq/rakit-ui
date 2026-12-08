#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "rakit_ui_debug.h"
#include "test_host.hpp"

#include <array>

using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

constexpr std::array<rkui_memory_tag, 6> all_tags = {
    RKUI_MEMORY_TAG_CONTEXT, RKUI_MEMORY_TAG_DOCUMENT, RKUI_MEMORY_TAG_DRAW_LIST,
    RKUI_MEMORY_TAG_TEXT,    RKUI_MEMORY_TAG_BINDING,  RKUI_MEMORY_TAG_IMAGE,
};

rkui_memory_stats memory_stats(const rkui_context* context, rkui_memory_tag tag) {
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    CHECK(rkui_get_memory_stats(context, tag, &stats) == RKUI_OK);
    return stats;
}

} // namespace

TEST_CASE("memory stats give the current bytes of each tag that the host allocator counts") {
    TestHost host;
    host.files.add("menu.html", "<div class=\"panel\">Play</div>");
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "menu.html", 9, &document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    for (const rkui_memory_tag tag : all_tags) {
        CHECK(memory_stats(context.get(), tag).current_bytes == host.allocator.live_bytes(tag));
    }
    CHECK(memory_stats(context.get(), RKUI_MEMORY_TAG_DOCUMENT).current_bytes > 0);
}

TEST_CASE("memory stats keep the peak bytes of each tag after the memory goes back") {
    TestHost host;
    host.files.add("menu.html", "<div class=\"panel\">Play</div>");
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "menu.html", 9, &document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    REQUIRE(rkui_document_unload(context.get(), document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    for (const rkui_memory_tag tag : all_tags) {
        CHECK(memory_stats(context.get(), tag).peak_bytes == host.allocator.peak_bytes(tag));
    }
    const rkui_memory_stats document_stats = memory_stats(context.get(), RKUI_MEMORY_TAG_DOCUMENT);
    CHECK(document_stats.peak_bytes > document_stats.current_bytes);
}

TEST_CASE("memory stats reject a tag that is not a memory tag and write zero values") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    stats.current_bytes = 1;
    stats.peak_bytes = 1;

    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_IMAGE + 1, &stats) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(stats.current_bytes == 0);
    CHECK(stats.peak_bytes == 0);
}

TEST_CASE("memory stats reject a null context or a null output") {
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    stats.current_bytes = 1;

    CHECK(rkui_get_memory_stats(nullptr, RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(stats.current_bytes == 0);

    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("memory stats reject a struct_size outside the known range") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_memory_stats stats{};

    stats.struct_size = sizeof(rkui_memory_stats) - 1;
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_STRUCT_SIZE);
    stats.struct_size = sizeof(rkui_memory_stats) + 1;
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_STRUCT_SIZE);
}
