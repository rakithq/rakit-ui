#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

using rakit::test::TestHost;

namespace {

// A context of a test host, destroyed at the end of the test.
class TestContext {
  public:
    explicit TestContext(TestHost& host) {
        const rkui_context_desc desc = host.context_desc();
        result_ = rkui_context_create(&desc, &context_);
    }
    ~TestContext() { rkui_context_destroy(context_); }
    TestContext(const TestContext&) = delete;
    TestContext& operator=(const TestContext&) = delete;
    TestContext(TestContext&&) = delete;
    TestContext& operator=(TestContext&&) = delete;

    [[nodiscard]] bool ok() const { return result_ == RKUI_OK && context_ != nullptr; }
    [[nodiscard]] rkui_context* get() const { return context_; }

  private:
    rkui_context* context_ = nullptr;
    rkui_result result_ = RKUI_ERROR_INVALID_ARGUMENT;
};

rkui_result load(rkui_context* context, std::string_view path, rkui_document* out_document) {
    return rkui_document_load(context, path.data(), path.size(), out_document);
}

} // namespace

TEST_CASE("document load gives a document, and unload releases its memory and its file") {
    TestHost host;
    host.files.add("menu.html", "<div style=\"width: 10px\"></div>");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 0;

        REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
        CHECK(document != 0);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) > 0);
        CHECK(host.files.live_files() == 0);

        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(host.files.errors() == 0);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("document load reports a file that the file interface cannot give") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "missing.html", &document) == RKUI_ERROR_FILE_READ);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() ==
          "error missing.html:0:0 the file interface could not give the file\n");
}

TEST_CASE("document load reports an HTML error with its file, line and column") {
    TestHost host;
    host.files.add("ui/menu.html", "<div>\n  <p>Play</div>");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 7;

        CHECK(load(context.get(), "ui/menu.html", &document) == RKUI_ERROR_PARSE);
        CHECK(document == 0);
        CHECK(host.diagnostics.text() ==
              "error ui/menu.html:2:10 expected '</p>', but found '</div>'\n");
        CHECK(host.files.live_files() == 0);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.files.errors() == 0);
}

TEST_CASE("document load reports a script element as an error") {
    TestHost host;
    host.files.add("menu.html", "<div></div>\n<script src=\"menu.js\"></script>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_PARSE);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() == "error menu.html:2:1 the element 'script' is not supported: "
                                     "Rakit UI runs no scripts\n");
}

TEST_CASE("document load gives warnings and loads the document") {
    TestHost host;
    host.files.add("menu.html", "<div>\n<marquee>Hi</marquee></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(document != 0);
    CHECK(host.diagnostics.text() == "warning menu.html:2:1 unknown element 'marquee'\n");
}

TEST_CASE("document load with no diagnostic callback loads the document with no report") {
    TestHost host;
    host.files.add("menu.html", "<marquee>Hi</marquee>");
    rkui_context_desc desc = host.context_desc();
    desc.diagnostics = rkui_diagnostic_callback{};
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document document = 0;

    CHECK(load(context, "menu.html", &document) == RKUI_OK);
    CHECK(document != 0);
    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("document load with no file interface reports the missing interface") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.files = rkui_file_interface{};
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document document = 7;

    CHECK(load(context, "menu.html", &document) == RKUI_ERROR_FILE_READ);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() == "error menu.html:0:0 the context has no file interface\n");
    CHECK(rkui_context_destroy(context) == RKUI_OK);
}

TEST_CASE("document load rejects a null context, path or output") {
    TestHost host;
    host.files.add("menu.html", "<div></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(rkui_document_load(nullptr, "menu.html", 9, &document) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(document == 0);
    document = 7;
    CHECK(rkui_document_load(context.get(), nullptr, 9, &document) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(document == 0);
    CHECK(rkui_document_load(context.get(), "menu.html", 9, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(host.files.live_files() == 0);
}

TEST_CASE("document load reports out of memory, and keeps no memory and no file") {
    TestHost host;
    host.files.add("menu.html", "<div id=\"a\"><p>Play</p><p>Quit</p></div>");
    for (std::size_t allowed = 0; allowed < 12; ++allowed) {
        const TestContext context(host);
        REQUIRE(context.ok());
        host.allocator.fail_after(allowed);
        rkui_document document = 7;

        const rkui_result result = load(context.get(), "menu.html", &document);

        CHECK(result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY);
        CHECK((result == RKUI_OK) == (document != 0));
        CHECK(host.files.live_files() == 0);
        if (result != RKUI_OK) {
            CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
        }
        host.allocator.fail_after(SIZE_MAX);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
}

TEST_CASE("document unload rejects the handle of a document that is unloaded") {
    TestHost host;
    host.files.add("menu.html", "<div></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document first = 0;
    REQUIRE(load(context.get(), "menu.html", &first) == RKUI_OK);
    REQUIRE(rkui_document_unload(context.get(), first) == RKUI_OK);

    // The new document can use the same place as the first one.
    rkui_document second = 0;
    REQUIRE(load(context.get(), "menu.html", &second) == RKUI_OK);

    CHECK(second != first);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_document_unload(context.get(), second) == RKUI_OK);
    CHECK(rkui_document_unload(context.get(), second) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("document unload rejects a handle that the context did not give") {
    TestHost host;
    host.files.add("menu.html", "<div></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

    CHECK(rkui_document_unload(context.get(), document + 1) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_document_unload(context.get(), document + (rkui_document{1} << 32U)) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
}

TEST_CASE("document unload of zero does nothing, and a null context is an error") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    CHECK(rkui_document_unload(context.get(), 0) == RKUI_OK);
    CHECK(rkui_document_unload(nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("context destroy unloads the documents that are still loaded") {
    TestHost host;
    host.files.add("a.html", "<div></div>");
    host.files.add("b.html", "<p>b</p>");
    const rkui_context_desc desc = host.context_desc();
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document first = 0;
    rkui_document second = 0;
    REQUIRE(load(context, "a.html", &first) == RKUI_OK);
    REQUIRE(load(context, "b.html", &second) == RKUI_OK);

    CHECK(rkui_context_destroy(context) == RKUI_OK);

    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
}
