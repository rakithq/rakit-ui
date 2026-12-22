#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

using rakit::test::draw_list_text;
using rakit::test::matches_golden;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

rkui_result load(rkui_context* context, std::string_view path, rkui_document* out_document) {
    return rkui_document_load(context, path.data(), path.size(), out_document);
}

rkui_element find(rkui_context* context, rkui_document document, std::string_view element_id) {
    rkui_element element = 7;
    CHECK(rkui_document_find_element_by_id(context, document, element_id.data(), element_id.size(),
                                           &element) == RKUI_OK);
    return element;
}

// The computed value of `property` of the element with the id `element_id`.
std::string computed(rkui_context* context, rkui_document document, std::string_view element_id,
                     std::string_view property) {
    const rkui_element element = find(context, document, element_id);
    std::array<char, 256> buffer{};
    std::size_t length = 0;
    CHECK(rkui_element_get_computed_style(context, element, property.data(), property.size(),
                                          buffer.data(), buffer.size(), &length) == RKUI_OK);
    CHECK(length <= buffer.size());
    return {buffer.data(), length <= buffer.size() ? length : 0};
}

} // namespace

TEST_CASE("a stylesheet link loads its file through the file interface and styles the document") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"menu.css\">"
                                "<div id=\"play\" class=\"button\"></div>");
    host.files.add("menu.css", ".button { width: 100px; height: 50px; background-color: #ff8000 }");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 0;
        REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

        CHECK(computed(context.get(), document, "play", "width") == "100px");
        CHECK(computed(context.get(), document, "play", "background-color") == "rgb(255, 128, 0)");
        CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
        rkui_draw_list draw_list{};
        draw_list.struct_size = sizeof(rkui_draw_list);
        CHECK(rkui_render(context.get(), &draw_list) == RKUI_OK);
        CHECK(matches_golden("one_box", draw_list_text(draw_list)));
        CHECK(host.files.live_files() == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(host.files.errors() == 0);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("stylesheet links apply in document order, with paths relative to the HTML file") {
    TestHost host;
    host.files.add("ui/menu.html", "<head><link rel=\"stylesheet\" href=\"base.css\">"
                                   "<link rel=\"icon stylesheet\" href=\"themes/dark.css\"></head>"
                                   "<body><div id=\"a\" style=\"height: 3px\"></div>"
                                   "<link REL=\"StyleSheet\" href=\"last.css\"></body>");
    host.files.add("ui/base.css", "div { width: 1px; height: 1px; background-color: #111 }");
    host.files.add("ui/themes/dark.css", "div { width: 2px; background-color: #222 }");
    host.files.add("ui/last.css", "div { background-color: #333 }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "ui/menu.html", &document) == RKUI_OK);

    CHECK(computed(context.get(), document, "a", "width") == "2px");
    CHECK(computed(context.get(), document, "a", "height") == "3px");
    CHECK(computed(context.get(), document, "a", "background-color") == "rgb(51, 51, 51)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a link that is not a stylesheet, an alternate one or one with no path loads no file") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"icon\" href=\"icon.css\">"
                                "<link rel=\"alternate stylesheet\" href=\"other.css\">"
                                "<link rel=\"stylesheet\"><link rel=\"stylesheet\" href=\"\">"
                                "<div id=\"a\"></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(computed(context.get(), document, "a", "width") == "auto");
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:84 the stylesheet link has no path: it loads no file\n"
          "warning menu.html:1:136 the stylesheet link has no path: it loads no file\n");
}

TEST_CASE("a stylesheet link that the file interface cannot give is an error at the link") {
    TestHost host;
    host.files.add("menu.html", "<div></div>\n  <link rel=\"stylesheet\" href=\"missing.css\">");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 7;

        CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_FILE_READ);
        CHECK(document == 0);
        CHECK(host.files.live_files() == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.diagnostics.text() == "error menu.html:2:3 the file interface could not give the "
                                     "style sheet 'missing.css'\n");
}

TEST_CASE("each stylesheet link that the file interface cannot give is an error in one load") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"a.css\">\n"
                                "<link rel=\"stylesheet\" href=\"b.css\">\n"
                                "<link rel=\"stylesheet\" href=\"c.css\">");
    host.files.add("b.css", "div { width: 1px }");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 7;

        CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_FILE_READ);
        CHECK(document == 0);
        CHECK(host.files.live_files() == 0);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.diagnostics.text() ==
          "error menu.html:1:1 the file interface could not give the style sheet 'a.css'\n"
          "error menu.html:3:1 the file interface could not give the style sheet 'c.css'\n");
}

TEST_CASE("a load with more than one bad style sheet gives the result of the first error") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"a.css\">\n"
                                "<link rel=\"stylesheet\" href=\"b.css\">");
    host.files.add("b.css", "\xFF");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_FILE_READ);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() ==
          "error menu.html:1:1 the file interface could not give the style sheet 'a.css'\n"
          "error b.css:1:1 the file is not valid UTF-8\n");
}

TEST_CASE("a stylesheet link with a URL or a path from a root gives a warning and loads no file") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"/menu.css\">\n"
                                "<link rel=\"stylesheet\" href=\"https://example.com/a.css\">");
    host.files.add("/menu.css", "div { width: 1px }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:30 the style sheet '/menu.css' is not loaded: use a path relative "
          "to the HTML file\n"
          "warning menu.html:2:30 the style sheet 'https://example.com/a.css' is not loaded: use "
          "a path relative to the HTML file\n");
}

TEST_CASE("style sheet warnings give the file, line and column in the style sheet") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><div id="a"></div>)");
    host.files.add("menu.css", "div {\n  width: 10deg;\n  float: top;\n}\np:has(b) { width: 1px }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:2:10 the value '10deg' of 'width' is not supported: use auto, "
          "min-content, "
          "max-content, fit-content, or a length or percentage of 0 or more\n"
          "warning menu.css:3:3 the property 'float' is not supported\n"
          "warning menu.css:5:1 the selector 'p:has(b)' is not supported: the rule has no "
          "effect\n");
}

TEST_CASE("a style sheet that is not UTF-8 is an error, and the document does not load") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css", "div { width: 1px }\n\xC3(");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 7;

        CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_PARSE);
        CHECK(document == 0);
        CHECK(host.files.live_files() == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.diagnostics.text() == "error menu.css:2:1 the file is not valid UTF-8\n");
}

TEST_CASE("document load with style sheets reports out of memory, and keeps no memory and no "
          "file") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"a.css\">"
                                "<link rel=\"stylesheet\" href=\"b.css\">"
                                "<div id=\"a\" style=\"--y: 2px\"><p></p></div>");
    host.files.add("a.css", "div { --x: 1px; width: var(--x) }");
    host.files.add("b.css", "div p { height: var(--y) }");
    std::size_t failures = 0;
    for (std::size_t allowed = 0; allowed < 100; ++allowed) {
        const TestContext context(host);
        REQUIRE(context.ok());
        host.allocator.fail_after(allowed);
        rkui_document document = 7;

        const rkui_result result = load(context.get(), "menu.html", &document);

        host.allocator.fail_after(SIZE_MAX);
        CHECK(result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY);
        CHECK(host.files.live_files() == 0);
        if (result == RKUI_OK) {
            break;
        }
        CHECK(document == 0);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
        ++failures;
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(failures > 10);
}

TEST_CASE("find element by id gives the first element with the id, or zero") {
    TestHost host;
    host.files.add("menu.html", "<div id=\"Play\"></div><div id=\"play\" style=\"width: 1px\">"
                                "</div><div id=\"play\" style=\"width: 2px\"></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

    CHECK(computed(context.get(), document, "play", "width") == "1px");
    CHECK(find(context.get(), document, "quit") == 0);
    CHECK(find(context.get(), document, "") == 0);
    CHECK(find(context.get(), document, "Play") != find(context.get(), document, "play"));
}

TEST_CASE("find element by id rejects a null context, id or output, and a bad document") {
    TestHost host;
    host.files.add("menu.html", "<div id=\"a\"></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    rkui_element element = 7;

    CHECK(rkui_document_find_element_by_id(nullptr, document, "a", 1, &element) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(element == 0);
    element = 7;
    CHECK(rkui_document_find_element_by_id(context.get(), document, nullptr, 1, &element) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(element == 0);
    CHECK(rkui_document_find_element_by_id(context.get(), document, "a", 1, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    element = 7;
    CHECK(rkui_document_find_element_by_id(context.get(), document + 1, "a", 1, &element) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(element == 0);
    CHECK(rkui_document_find_element_by_id(context.get(), 0, "a", 1, &element) ==
          RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("computed style gives the length first, and writes nothing to a buffer too small") {
    TestHost host;
    host.files.add("menu.html", R"(<div id="a" style="background-color: #ff8000"></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    const rkui_element element = find(context.get(), document, "a");
    std::size_t length = 0;

    CHECK(rkui_element_get_computed_style(context.get(), element, "background-color", 16, nullptr,
                                          0, &length) == RKUI_OK);
    CHECK(length == std::string_view("rgb(255, 128, 0)").size());
    std::array<char, 8> small{'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};
    CHECK(rkui_element_get_computed_style(context.get(), element, "background-color", 16,
                                          small.data(), small.size(), &length) == RKUI_OK);
    CHECK(length == 16);
    CHECK(std::string_view(small.data(), small.size()) == "xxxxxxxx");
    std::array<char, 16> exact{};
    CHECK(rkui_element_get_computed_style(context.get(), element, "background-color", 16,
                                          exact.data(), exact.size(), &length) == RKUI_OK);
    CHECK(std::string_view(exact.data(), length) == "rgb(255, 128, 0)");
}

TEST_CASE("computed style gives custom properties, and an empty value for one that is not set") {
    TestHost host;
    host.files.add("menu.html", R"(<div style="--accent: #f80"><p id="a"></p></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

    CHECK(computed(context.get(), document, "a", "--accent") == "#f80");
    CHECK(computed(context.get(), document, "a", "--other").empty());
    CHECK(computed(context.get(), document, "a", "WIDTH") == "auto");
}

TEST_CASE("computed style rejects a property that the library does not support and bad "
          "arguments") {
    TestHost host;
    host.files.add("menu.html", "<div id=\"a\"></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    const rkui_element element = find(context.get(), document, "a");
    std::array<char, 16> buffer{};
    std::size_t length = 7;

    CHECK(rkui_element_get_computed_style(context.get(), element, "float", 5, buffer.data(),
                                          buffer.size(), &length) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(length == 0);
    CHECK(rkui_element_get_computed_style(nullptr, element, "width", 5, buffer.data(),
                                          buffer.size(), &length) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_computed_style(context.get(), element, nullptr, 5, buffer.data(),
                                          buffer.size(), &length) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_computed_style(context.get(), element, "width", 5, nullptr, 4,
                                          &length) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_computed_style(context.get(), element, "width", 5, buffer.data(),
                                          buffer.size(), nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("computed style rejects a shorthand, also with a logical name") {
    TestHost host;
    host.files.add("menu.html", R"(<div id="a" style="border: 1px solid; margin: 1px"></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    const rkui_element element = find(context.get(), document, "a");
    std::array<char, 32> buffer{};

    for (const std::string_view name : {
             "margin",
             "border-left",
             "margin-inline",
             "border-inline",
             "border-inline-start",
             "border-block-end",
         }) {
        std::size_t length = 7;
        CHECK(rkui_element_get_computed_style(context.get(), element, name.data(), name.size(),
                                              buffer.data(), buffer.size(),
                                              &length) == RKUI_ERROR_INVALID_ARGUMENT);
        CHECK(length == 0);
    }
}

TEST_CASE("computed style rejects a handle of an unloaded document or of no element") {
    TestHost host;
    host.files.add("menu.html", R"(<div id="a">text</div><p id="b"></p>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    const rkui_element element = find(context.get(), document, "a");
    const rkui_element last = find(context.get(), document, "b");
    std::array<char, 16> buffer{};
    std::size_t length = 7;
    const auto style_of = [&](rkui_element handle) {
        return rkui_element_get_computed_style(context.get(), handle, "width", 5, buffer.data(),
                                               buffer.size(), &length);
    };

    CHECK(style_of(0) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(length == 0);
    // The node after "a" is its text, and the node after the last element
    // does not exist.
    CHECK(style_of(element + 1) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(style_of(last + 1) == RKUI_ERROR_INVALID_HANDLE);
    // Another document slot.
    CHECK(style_of(element + (std::uint64_t{1} << 32U)) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(style_of(element ^ (std::uint64_t{1} << 48U)) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
    CHECK(style_of(element) == RKUI_ERROR_INVALID_HANDLE);
    // A new document in the same slot does not accept the old handle.
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(style_of(element) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(style_of(find(context.get(), document, "a")) == RKUI_OK);
}

TEST_CASE("a stylesheet link in a template loads no file, as in a browser") {
    TestHost host;
    host.files.add("menu.html",
                   R"(<template id="menu-panel"><link rel="stylesheet" href="missing.css">)"
                   R"(<div></div></template><div id="a"></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() == "warning menu.html:1:27 a link in a template is not used: "
                                     "put it in the head of the document\n");
}

TEST_CASE("a stylesheet link uses its href with no white space, query or fragment") {
    TestHost host;
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\" a.css?v=2 \">"
                                "<link rel=\"stylesheet\" href=\"\tb.css#top\">\n"
                                "<link rel=\"stylesheet\" href=\"  \"><div id=\"a\"></div>");
    host.files.add("a.css", "div { width: 1px }");
    host.files.add("b.css", "div { height: 2px }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(computed(context.get(), document, "a", "width") == "1px");
    CHECK(computed(context.get(), document, "a", "height") == "2px");
    CHECK(host.diagnostics.text() ==
          "warning menu.html:2:30 the stylesheet link has no path: it loads no file\n");
}

TEST_CASE("find element by id with an empty id finds no element, as in a browser") {
    TestHost host;
    host.files.add("menu.html", R"(<div id=""></div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    rkui_element element = 7;

    CHECK(find(context.get(), document, "") == 0);
    CHECK(rkui_document_find_element_by_id(context.get(), document, nullptr, 0, &element) ==
          RKUI_OK);
    CHECK(element == 0);
}

TEST_CASE("an element handle stays invalid after its document slot is used 65535 more times") {
    TestHost host;
    host.files.add("menu.html", R"(<p id="a"></p>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    const rkui_element stale = find(context.get(), document, "a");
    std::array<char, 16> buffer{};
    std::size_t length = 0;
    bool valid_again = false;

    for (int cycle = 0; cycle < 65536 && !valid_again; ++cycle) {
        REQUIRE(rkui_document_unload(context.get(), document) == RKUI_OK);
        REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
        valid_again =
            rkui_element_get_computed_style(context.get(), stale, "width", 5, buffer.data(),
                                            buffer.size(), &length) != RKUI_ERROR_INVALID_HANDLE;
    }

    CHECK(!valid_again);
    CHECK(computed(context.get(), document, "a", "width") == "auto");
}

TEST_CASE("stylesheet links that a browser does not apply to a screen load no file") {
    TestHost host;
    host.files.add("menu.html",
                   R"(<link rel="stylesheet" href="print.css" media="print">)"
                   R"(<link rel="stylesheet" href="off.css" disabled>)"
                   R"(<link rel="stylesheet" href="text.css" type="text/plain">)"
                   "\n"
                   R"(<link rel="stylesheet" href="a.css" media=" Screen " type="TEXT/CSS">)"
                   R"(<link rel="stylesheet" href="b.css" media="all" type="">)"
                   R"(<div id="a"></div>)");
    host.files.add("a.css", "div { width: 1px }");
    host.files.add("b.css", "div { height: 2px }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(computed(context.get(), document, "a", "width") == "1px");
    CHECK(computed(context.get(), document, "a", "height") == "2px");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("the layers and @property rules of a stylesheet link whose media query is false have "
          "no effect") {
    TestHost host;
    host.files.add("menu.html",
                   R"html(<link rel="stylesheet" href="off.css" media="(min-width: 99999px)">)html"
                   R"(<link rel="stylesheet" href="a.css"><div id="a"></div>)");
    host.files.add("off.css", "@layer late, early;"
                              "@property --x { syntax: '*'; inherits: false; initial-value: 9px }");
    host.files.add("a.css", "@layer early { div { width: 1px } } @layer late { div { width: 2px } }"
                            "div { height: var(--x, 5px) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(computed(context.get(), document, "a", "width") == "2px");
    CHECK(computed(context.get(), document, "a", "height") == "5px");
}

TEST_CASE("a stylesheet link with a media query loads its file, and a bad query is false") {
    TestHost host;
    host.files.add("menu.html",
                   R"html(<link rel="stylesheet" href="a.css" media="(min-width: 0px)">)html"
                   "\n"
                   R"html(<link rel="stylesheet" href="b.css" media="(orientation: portrait)">)html"
                   R"(<div id="a"></div>)");
    host.files.add("a.css", "div { width: 1px }");
    host.files.add("b.css", "div { height: 2px }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(computed(context.get(), document, "a", "width") == "1px");
    CHECK(computed(context.get(), document, "a", "height") == "auto");
    CHECK(host.files.live_files() == 0);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:2:44 the media feature 'orientation' is not supported: it never "
          "matches\n");
}

TEST_CASE("the user agent sheet makes block and inline elements as in a browser") {
    TestHost host;
    host.files.add("menu.html",
                   "<div id=\"div\"><p id=\"p\"><span id=\"span\"></span><b id=\"b\"></b></p>"
                   "<h2 id=\"h2\"></h2><ul id=\"ul\"><li id=\"li\"></li></ul>"
                   "<button id=\"button\"></button><menu-item id=\"custom\"></menu-item>"
                   "<pre id=\"pre\"></pre></div>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

    CHECK(computed(context.get(), document, "div", "display") == "block");
    CHECK(computed(context.get(), document, "p", "display") == "block");
    CHECK(computed(context.get(), document, "span", "display") == "inline");
    CHECK(computed(context.get(), document, "b", "display") == "inline");
    CHECK(computed(context.get(), document, "h2", "display") == "block");
    CHECK(computed(context.get(), document, "h2", "font-weight") == "700");
    CHECK(computed(context.get(), document, "ul", "display") == "block");
    CHECK(computed(context.get(), document, "li", "display") == "block");
    CHECK(computed(context.get(), document, "button", "display") == "inline-block");
    CHECK(computed(context.get(), document, "custom", "display") == "inline");
    CHECK(computed(context.get(), document, "pre", "white-space") == "pre");
}

TEST_CASE("the user agent sheet makes b and strong bolder than their parent, as Chrome does") {
    TestHost host;
    host.files.add("menu.html", R"(<p><b id="b">a <b id="inner">b</b></b></p>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);

    CHECK(computed(context.get(), document, "b", "font-weight") == "700");
    CHECK(computed(context.get(), document, "inner", "font-weight") == "900");
}
