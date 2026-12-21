#include "global_new_counter.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstddef>

using rakit::test::TestHost;

TEST_CASE("context create gives a context, and destroy releases all of its memory") {
    TestHost host;
    const rkui_context_desc desc = host.context_desc();
    rkui_context* context = nullptr;

    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    CHECK(context != nullptr);
    CHECK(host.allocator.live_allocations() > 0);

    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
}

namespace {

// Calls rkui_context_create with `desc` and checks that it fails with
// `expected`, writes null to the output, and keeps no memory.
void check_create_fails(TestHost& host, const rkui_context_desc& desc, rkui_result expected) {
    auto* context = reinterpret_cast<rkui_context*>(&host);
    CHECK(rkui_context_create(&desc, &context) == expected);
    CHECK(context == nullptr);
    CHECK(host.allocator.live_allocations() == 0);
}

} // namespace

// The size of rkui_context_desc in the first version, which had only the
// allocator.
constexpr std::size_t first_desc_size = offsetof(rkui_context_desc, files);

TEST_CASE("context create rejects a struct_size that is too small") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.struct_size = first_desc_size - 1;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_STRUCT_SIZE);
}

TEST_CASE("context create accepts the description of the first version and reads no newer field") {
    TestHost host;
    host.files.add("menu.html", "<div></div>");
    rkui_context_desc desc = host.context_desc();
    desc.struct_size = first_desc_size;
    rkui_context* context = nullptr;

    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);

    // The fields after the allocator are outside the size, so the context
    // has no file interface.
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "menu.html", 9, &document) == RKUI_ERROR_FILE_READ);
    CHECK(host.diagnostics.text().empty());
    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("context create rejects a file interface with load and no release") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.files.release = nullptr;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("context create rejects a file interface with release and no load") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.files.load = nullptr;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("context create rejects a texture interface with only some functions") {
    {
        TestHost host;
        rkui_context_desc desc = host.context_desc();
        desc.textures.create = nullptr;
        check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
    }
    {
        TestHost host;
        rkui_context_desc desc = host.context_desc();
        desc.textures.update = nullptr;
        check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
    }
    {
        TestHost host;
        rkui_context_desc desc = host.context_desc();
        desc.textures.destroy = nullptr;
        check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
    }
}

TEST_CASE("context create accepts a description with no texture interface") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.textures = rkui_texture_interface{};
    rkui_context* context = nullptr;
    CHECK(rkui_context_create(&desc, &context) == RKUI_OK);
    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("context create rejects a struct_size larger than the library knows") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.struct_size = sizeof(rkui_context_desc) + 8;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_STRUCT_SIZE);
}

TEST_CASE("context create rejects a host built for another major version") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.version = RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR + 1, RKUI_VERSION_MINOR, 0);
    check_create_fails(host, desc, RKUI_ERROR_VERSION_MISMATCH);
}

TEST_CASE("context create rejects a host built for a newer minor version before 1.0") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.version = RKUI_MAKE_VERSION(0, RKUI_VERSION_MINOR + 1, 0);
    check_create_fails(host, desc, RKUI_ERROR_VERSION_MISMATCH);
}

TEST_CASE("context create rejects a host built for an older minor version before 1.0") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.version = RKUI_MAKE_VERSION(0, RKUI_VERSION_MINOR - 1, 0);
    check_create_fails(host, desc, RKUI_ERROR_VERSION_MISMATCH);
}

TEST_CASE("context create accepts a host built for another patch version") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.version =
        RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR, RKUI_VERSION_MINOR, RKUI_VERSION_PATCH + 7);
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("a newer host with a larger description gets a version error, not a size error") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.version = RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR, RKUI_VERSION_MINOR + 1, 0);
    desc.struct_size = sizeof(rkui_context_desc) + 16;
    check_create_fails(host, desc, RKUI_ERROR_VERSION_MISMATCH);
}

TEST_CASE("context create rejects a struct_size of zero before it reads the version") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.struct_size = 0;
    desc.version = 0;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_STRUCT_SIZE);
}

TEST_CASE("context create rejects a null description") {
    int marker = 0;
    auto* context = reinterpret_cast<rkui_context*>(&marker);
    CHECK(rkui_context_create(nullptr, &context) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(context == nullptr);
}

TEST_CASE("context create rejects a null output pointer") {
    TestHost host;
    const rkui_context_desc desc = host.context_desc();
    CHECK(rkui_context_create(&desc, nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("context create rejects an allocator with no allocate function") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.allocator.allocate = nullptr;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("context create rejects an allocator with no deallocate function") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.allocator.deallocate = nullptr;
    check_create_fails(host, desc, RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("context create reports out of memory when the host allocator returns null") {
    TestHost host;
    host.allocator.fail_after(0);
    check_create_fails(host, host.context_desc(), RKUI_ERROR_OUT_OF_MEMORY);
}

TEST_CASE("context create reports out of memory, and keeps no memory, at each allocation") {
    // The context and then its built-in style sheet get memory, so each
    // failure point after the first one runs another release path.
    for (std::size_t allowed = 1; allowed < 40; ++allowed) {
        TestHost host;
        host.allocator.fail_after(allowed);
        rkui_context* context = nullptr;
        const rkui_context_desc desc = host.context_desc();
        const rkui_result result = rkui_context_create(&desc, &context);
        CHECK((result == RKUI_ERROR_OUT_OF_MEMORY && context == nullptr) ||
              (result == RKUI_OK && context != nullptr));
        rkui_context_destroy(context);
        CHECK(host.allocator.live_allocations() == 0);
        CHECK(host.allocator.errors() == 0);
    }
}

TEST_CASE("context destroy with a null context does nothing") {
    CHECK(rkui_context_destroy(nullptr) == RKUI_OK);
}

TEST_CASE("two contexts can exist at the same time, each with its own allocator") {
    TestHost first_host;
    TestHost second_host;
    const rkui_context_desc first_desc = first_host.context_desc();
    const rkui_context_desc second_desc = second_host.context_desc();
    rkui_context* first = nullptr;
    rkui_context* second = nullptr;

    REQUIRE(rkui_context_create(&first_desc, &first) == RKUI_OK);
    REQUIRE(rkui_context_create(&second_desc, &second) == RKUI_OK);
    CHECK(first != second);
    CHECK(first_host.allocator.live_allocations() > 0);
    CHECK(second_host.allocator.live_allocations() > 0);

    CHECK(rkui_context_destroy(first) == RKUI_OK);
    CHECK(first_host.allocator.live_allocations() == 0);
    CHECK(second_host.allocator.live_allocations() > 0);

    CHECK(rkui_context_destroy(second) == RKUI_OK);
    CHECK(second_host.allocator.live_allocations() == 0);
    CHECK(first_host.allocator.errors() == 0);
    CHECK(second_host.allocator.errors() == 0);
}

TEST_CASE("context create and destroy get all memory from the host allocator") {
    TestHost host;
    const rkui_context_desc desc = host.context_desc();
    rkui_context* context = nullptr;
    const std::size_t new_calls_before = rakit::test::global_new_calls();

    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    CHECK(rkui_context_destroy(context) == RKUI_OK);

    CHECK(rakit::test::global_new_calls() == new_calls_before);
    CHECK(host.allocator.total_allocations() > 0);
}
