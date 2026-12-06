// Tests of text through the C API: fonts, inline layout and glyphs.
#include "browser_boxes.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

rkui_result load(rkui_context* context, std::string_view path, rkui_document* out_document) {
    return rkui_document_load(context, path.data(), path.size(), out_document);
}

// Adds the Noto Sans fonts of the browser fixtures to the files of a host.
void add_fonts(TestHost& host) {
    for (const char* name : {
             "NotoSans-Regular.ttf",
             "NotoSans-Bold.ttf",
             "NotoSans-Italic.ttf",
             "Letters-Italic.ttf",
         }) {
        host.files.add(std::string("fonts/") + name,
                       read_browser_file(std::string("fonts/") + name));
    }
}

constexpr std::string_view noto_face =
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }\n";

} // namespace

TEST_CASE("a document loads the font of each @font-face rule through the file interface") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font-family: Noto Sans }");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 0;

        CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
        CHECK(host.diagnostics.text().empty());
        CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 1);
        CHECK(host.files.live_files() == 0);
        const std::size_t with_font = host.allocator.live_allocations(RKUI_MEMORY_TAG_TEXT);
        CHECK(with_font > 0);

        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        // The last document that uses a font releases it. The text engine
        // stays with the context.
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_TEXT) < with_font);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(host.files.errors() == 0);
}

TEST_CASE("two documents with the same font file share one copy of it") {
    TestHost host;
    add_fonts(host);
    host.files.add("a.html", R"(<link rel="stylesheet" href="ui/a.css">)");
    host.files.add("b.html", R"(<link rel="stylesheet" href="b.css">)");
    // The url is relative to the CSS file.
    host.files.add("ui/a.css",
                   "@font-face { font-family: A; src: url(../fonts/NotoSans-Regular.ttf) }");
    host.files.add("b.css", "@font-face { font-family: B; src: url(fonts/NotoSans-Regular.ttf) }");
    host.files.add("ui/../fonts/NotoSans-Regular.ttf",
                   read_browser_file("fonts/NotoSans-Regular.ttf"));
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document first = 0;
    rkui_document second = 0;
    rkui_document third = 0;

    CHECK(load(context.get(), "b.html", &first) == RKUI_OK);
    CHECK(load(context.get(), "b.html", &second) == RKUI_OK);
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 1);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_OK);
    CHECK(rkui_document_unload(context.get(), second) == RKUI_OK);
    // With no user, the font goes, so a new load reads the file again.
    CHECK(load(context.get(), "b.html", &third) == RKUI_OK);
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 2);
    rkui_document other = 0;
    CHECK(load(context.get(), "a.html", &other) == RKUI_OK);
    CHECK(host.files.loads("ui/../fonts/NotoSans-Regular.ttf") == 1);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a face uses its first source that loads, with a warning for each source before it") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css",
                   "@font-face { font-family: A;\n"
                   "  src: url(a.woff2) format('woff2'), url(missing.ttf), url(menu.html),\n"
                   "       url(/fonts/a.ttf), url(fonts/NotoSans-Bold.ttf) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:2:38 the file interface could not give the font 'missing.ttf'\n"
          "warning menu.css:2:56 the file is not a TTF or OTF font that the library can use: "
          "'menu.html'\n"
          "warning menu.css:3:8 the font '/fonts/a.ttf' is not loaded: use a path relative to "
          "the CSS file\n");
    CHECK(host.files.live_files() == 0);
}

TEST_CASE("a face with no source that loads stops the document load with an error") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css", "@font-face { font-family: A; src: url(missing.ttf) }\n"
                               "@font-face { font-family: B; src: url(b.woff2) format(woff2) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_FILE_READ);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1:35 the file interface could not give the font 'missing.ttf'\n"
          "error menu.css:1:1 no source of the @font-face rule loads\n"
          "error menu.css:2:1 the @font-face rule has no source that the library can use: give "
          "a TTF or OTF file with url()\n");
    CHECK(host.files.live_files() == 0);
}

TEST_CASE("a face whose only source is not a font gives a parse error") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css", "@font-face { font-family: A; src: url(menu.css) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_PARSE);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1:35 the file is not a TTF or OTF font that the library can use: "
          "'menu.css'\n"
          "error menu.css:1:1 no source of the @font-face rule loads\n");
}

TEST_CASE("a document with fonts reports out of memory, and keeps no memory, at each allocation") {
    bool loaded = false;
    for (std::size_t allowed = 0; !loaded && allowed < 2000; ++allowed) {
        TestHost host;
        add_fonts(host);
        host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
        host.files.add("menu.css", std::string(noto_face));
        {
            const TestContext context(host);
            REQUIRE(context.ok());
            host.allocator.fail_after(allowed);
            rkui_document document = 0;
            const rkui_result result = load(context.get(), "menu.html", &document);
            loaded = result == RKUI_OK;
            CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
            host.allocator.fail_after(SIZE_MAX);
        }
        CHECK(host.allocator.live_allocations() == 0);
        CHECK(host.allocator.errors() == 0);
        CHECK(host.files.live_files() == 0);
    }
    CHECK(loaded);
}

TEST_CASE("text with no font gives one warning and has no size") {
    TestHost host;
    host.files.add("menu.html", R"(<div id="a">Play</div><div id="b">Quit</div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:13 the text has no font: add an @font-face rule for its "
          "font-family; the text is not drawn\n");
}

TEST_CASE("text with a family that has no face uses the first face, with one warning") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p><p>Quit</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font-family: Missing, serif }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:43 no @font-face rule matches the font-family 'Missing, serif': "
          "the text uses the font of the first @font-face rule\n");
}

TEST_CASE("white space between blocks makes no line and no height") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html",
                   "<link rel=\"stylesheet\" href=\"menu.css\">"
                   "<div id=\"a\">\n  <div id=\"b\"></div>\n  <div id=\"c\"></div>\n</div>");
    host.files.add("menu.css", std::string(noto_face) + "div { font-family: Noto Sans }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    REQUIRE(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_element element = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "a", 1, &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    REQUIRE(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
    CHECK(layout.border_box.height == 0.0F);
}
