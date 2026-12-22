// Tests of the DOM functions of the C API: queries with selectors, changes of
// classes, attributes and text from native code, and event listeners.
#include "binding_fixture.hpp"
#include "browser_boxes.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::bind_list;
using rakit::test::bind_text;
using rakit::test::BindingFixture;
using rakit::test::InputFixture;
using rakit::test::messages;
using rakit::test::same;
using rakit::test::TestHost;
using rakit::test::TextList;

namespace {

// The first element of the first document that matches `selector`.
rkui_element query(const InputFixture& screen, std::string_view selector) {
    rkui_element found = 7;
    CHECK(rkui_document_query_selector(screen.get(), screen.document(), selector.data(),
                                       selector.size(), &found) == RKUI_OK);
    return found;
}

} // namespace

TEST_CASE("query selector gives the first element in document order that matches") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="a"></div><p class="item" id="b"></p>)x"
                              R"x(<span class="item" id="c"></span>)x",
                              "");
    REQUIRE(screen.ok());

    CHECK(query(screen, ".item") == screen.element("b"));
}

TEST_CASE("query selector gives invalid argument for a selector that the CSS files do not "
          "support") {
    TestHost host;
    const InputFixture screen(host, R"x(<p class="item" id="b"></p>)x", "");
    REQUIRE(screen.ok());

    for (const std::string_view selector : {
             "",
             "  ",
             "p || p",
             "p:has(b)",
             "p::-moz-any",
             "p::before b",
             "p::before, p:not()",
             ":host(p b)",
             ".item {",
             "p,",
             "#",
         }) {
        rkui_element found = 7;
        CHECK(rkui_document_query_selector(screen.get(), screen.document(), selector.data(),
                                           selector.size(), &found) == RKUI_ERROR_INVALID_ARGUMENT);
        CHECK(found == 0);
    }
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("query selector all gives each element that matches, in document order") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<ul><li id="a" class="item"></li><li id="b"></li></ul>)x"
                              R"x(<p id="c" class="item"><span id="d" class="item"></span></p>)x",
                              "");
    REQUIRE(screen.ok());
    std::array<rkui_element, 4> found{};
    std::size_t count = 0;

    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "span, .item", 11,
                                           found.data(), found.size(), &count) == RKUI_OK);

    CHECK(count == 3);
    CHECK(found[0] == screen.element("a"));
    CHECK(found[1] == screen.element("c"));
    CHECK(found[2] == screen.element("d"));
    CHECK(found[3] == 0);
}

TEST_CASE("query selector all with a small array writes nothing and gives the count") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a"></p><p id="b"></p><p id="c"></p>)x", "");
    REQUIRE(screen.ok());
    std::array<rkui_element, 2> found{5, 5};
    std::size_t count = 0;

    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "p", 1, found.data(),
                                           found.size(), &count) == RKUI_OK);
    CHECK(count == 3);
    CHECK(found[0] == 5);
    CHECK(found[1] == 5);

    count = 0;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "p", 1, nullptr, 0,
                                           &count) == RKUI_OK);
    CHECK(count == 3);
}

TEST_CASE("query selector matches :focus and :hover with the states of now") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button><button id="quit"></button>)x",
                              "body { margin: 0 }\n"
                              "button { display: block; width: 100px; height: 40px; border: 0 }");
    REQUIRE(screen.ok());
    CHECK(query(screen, ":focus") == 0);

    std::uint32_t used = 0;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_DOWN, &used) == RKUI_OK);
    (void)screen.move(10.0F, 50.0F);

    CHECK(query(screen, "button:focus") == screen.element("play"));
    CHECK(query(screen, "button:hover") == screen.element("quit"));
}

TEST_CASE("query selector finds the copies of data-for and the classes of data-class-NAME") {
    TestHost host;
    BindingFixture screen(host, R"(<ul data-model="m"><li data-for="name in names"
data-class-first="name == 'Ana'">{{name}}</li></ul>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList names{.texts = {"Ana", "Bo", "Cy"}};
    bind_list(screen.get(), menu, "names", names.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    std::array<rkui_element, 3> items{};
    std::size_t count = 0;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "ul > li", 7,
                                           items.data(), items.size(), &count) == RKUI_OK);
    REQUIRE(count == 3);
    std::array<char, 8> text{};
    std::size_t length = 0;
    CHECK(rkui_element_get_text(screen.get(), items[2], text.data(), text.size(), &length) ==
          RKUI_OK);
    CHECK(same(std::string(text.data(), length), "Cy"));

    rkui_element first = 0;
    CHECK(rkui_document_query_selector(screen.get(), screen.document(), ".first", 6, &first) ==
          RKUI_OK);
    CHECK(first == items[0]);
}

TEST_CASE("query selector finds the root element, and no element for a pseudo-element or :host, "
          "as in a browser") {
    TestHost host;
    const InputFixture screen(host, R"x(<html id="a"><body><p id="b"></p></body></html>)x", "");
    REQUIRE(screen.ok());

    CHECK(query(screen, ":root") == screen.element("a"));
    CHECK(query(screen, ":root p") == screen.element("b"));
    CHECK(query(screen, "p:root") == 0);
    CHECK(query(screen, "p::before") == 0);
    CHECK(query(screen, ":host") == 0);
    CHECK(query(screen, "p::before, :host, p") == screen.element("b"));
    std::size_t count = 7;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "*::before", 9, nullptr,
                                           0, &count) == RKUI_OK);
    CHECK(count == 0);
}

TEST_CASE("query selector gives invalid handle for a document that is not loaded") {
    TestHost host;
    const InputFixture screen(host, "<p></p>", "");
    REQUIRE(screen.ok());
    const rkui_document document = screen.document();
    REQUIRE(rkui_document_unload(screen.get(), document) == RKUI_OK);
    rkui_element found = 7;
    std::size_t count = 7;

    CHECK(rkui_document_query_selector(screen.get(), document, "p", 1, &found) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(found == 0);
    CHECK(rkui_document_query_selector_all(screen.get(), document, "p", 1, nullptr, 0, &count) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(count == 0);
    CHECK(rkui_document_query_selector(nullptr, document, "p", 1, &found) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_document_query_selector(screen.get(), document, "p", 1, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_document_query_selector_all(screen.get(), document, "p", 1, nullptr, 1, &count) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("query selector all with * gives the elements only, into an array of the exact size") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a">A<b id="b">B</b>C</p>)x", "");
    REQUIRE(screen.ok());
    std::size_t count = 0;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "p *, p", 6, nullptr, 0,
                                           &count) == RKUI_OK);
    REQUIRE(count == 2);
    std::array<rkui_element, 2> found{};

    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "p *, p", 6,
                                           found.data(), found.size(), &count) == RKUI_OK);

    CHECK(count == 2);
    CHECK(found[0] == screen.element("a"));
    CHECK(found[1] == screen.element("b"));
}

TEST_CASE("query selector gives invalid argument for a selector that is not UTF-8") {
    TestHost host;
    const InputFixture screen(host, R"x(<p class="item"></p>)x", "");
    REQUIRE(screen.ok());
    rkui_element found = 7;

    CHECK(rkui_document_query_selector(screen.get(), screen.document(), "p\xFF", 2, &found) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(found == 0);
}

namespace {

// The value of an attribute of an element, or "(none)" when the element does
// not have it.
std::string attribute_of(const InputFixture& screen, rkui_element element, std::string_view name) {
    std::size_t length = 0;
    std::uint32_t has = 7;
    CHECK(rkui_element_get_attribute(screen.get(), element, name.data(), name.size(), nullptr, 0,
                                     &length, &has) == RKUI_OK);
    if (has == 0) {
        return "(none)";
    }
    std::string value(length, '\0');
    CHECK(rkui_element_get_attribute(screen.get(), element, name.data(), name.size(), value.data(),
                                     value.size(), &length, &has) == RKUI_OK);
    return value;
}

rkui_result add_class(const InputFixture& screen, rkui_element element, std::string_view name) {
    return rkui_element_add_class(screen.get(), element, name.data(), name.size());
}

} // namespace

TEST_CASE("add class from code shows in the class attribute and in the style after the next "
          "update") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" class="item"></p>)x",
                              "p { width: 10px } .selected { width: 20px }");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    CHECK(add_class(screen, element, "selected") == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "class"), "item"));

    CHECK(screen.computed("a", "width") == "20px");
    CHECK(same(attribute_of(screen, element, "class"), "item selected"));
}

TEST_CASE("add class makes the class attribute of an element that has none") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    CHECK(add_class(screen, element, "on") == RKUI_OK);
    CHECK(add_class(screen, element, "big") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(same(attribute_of(screen, element, "class"), "on big"));
}

TEST_CASE("remove class takes a class away, also one of data-class-NAME, because code wins") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a" class="item big"
data-class-on="true"></p></div>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "class"), "item big on"));
    const rkui_element element = screen.element("a");

    CHECK(rkui_element_remove_class(screen.get(), element, "on", 2) == RKUI_OK);
    CHECK(rkui_element_remove_class(screen.get(), element, "item", 4) == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.attribute("a", "class"), "big"));
}

TEST_CASE("add and remove class give invalid argument for an empty name or a name with white "
          "space, and change nothing") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" class="x"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    for (const std::string_view name : {"", "a b", " a", "a\t", "a\n", "a\f", "a\r", "a\xFF"}) {
        CHECK(add_class(screen, element, name) == RKUI_ERROR_INVALID_ARGUMENT);
        CHECK(rkui_element_remove_class(screen.get(), element, name.data(), name.size()) ==
              RKUI_ERROR_INVALID_ARGUMENT);
    }
    CHECK(rkui_element_add_class(screen.get(), element, nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_add_class(nullptr, element, "b", 1) == RKUI_ERROR_INVALID_ARGUMENT);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "class"), "x"));
}

TEST_CASE("a change of an element in a data-for copy gives invalid argument") {
    TestHost host;
    BindingFixture screen(
        host, R"(<ul id="list" data-model="m"><li data-for="name in names">{{name}}</li></ul>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList names{.texts = {"Ana"}};
    bind_list(screen.get(), menu, "names", names.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    rkui_element item = 0;
    CHECK(rkui_document_query_selector(screen.get(), screen.document(), "li", 2, &item) == RKUI_OK);
    REQUIRE(item != 0);

    CHECK(rkui_element_add_class(screen.get(), item, "on", 2) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_remove_class(screen.get(), item, "on", 2) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_add_class(screen.get(), screen.element("list"), "on", 2) == RKUI_OK);
}

namespace {

rkui_result set_attribute(rkui_context* context, rkui_element element, std::string_view name,
                          std::string_view value) {
    return rkui_element_set_attribute(context, element, name.data(), name.size(), value.data(),
                                      value.size());
}

} // namespace

TEST_CASE("set attribute adds or changes an attribute, with the name in lower case") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" title="old"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    CHECK(set_attribute(screen.get(), element, "title", "new") == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "Data-Level", "3") == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "data-level"), "(none)"));
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(same(attribute_of(screen, element, "title"), "new"));
    CHECK(same(attribute_of(screen, element, "data-level"), "3"));
}

TEST_CASE("set attribute replaces the {{ }} binding of the attribute for good") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a" title="{{name}}"
data-tip="{{missing}}"></p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::array<char, 8> name{"Ana"};
    bind_text(screen.get(), menu, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "title"), "Ana"));
    const std::string first_messages = messages(host);
    const rkui_element element = screen.element("a");

    CHECK(set_attribute(screen.get(), element, "title", "fixed") == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "data-tip", "tip") == RKUI_OK);
    std::snprintf(name.data(), name.size(), "Bo");
    REQUIRE(screen.update());

    CHECK(same(screen.attribute("a", "title"), "fixed"));
    CHECK(same(screen.attribute("a", "data-tip"), "tip"));
    CHECK(same(messages(host), first_messages));
}

TEST_CASE("set attribute gives invalid argument for a binding attribute, a name that is not "
          "valid and a value that is not UTF-8") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    for (const std::string_view name : {
             "data-model",
             "data-if",
             "DATA-FOR",
             "data-class-on",
             "data-on-click",
             "data-on-back",
             "",
             "a b",
             "a\"",
             "a'",
             "a>",
             "a/",
             "a=",
             "a\x01",
             "a\x7F",
             "a\xFF",
         }) {
        CHECK(set_attribute(screen.get(), element, name, "x") == RKUI_ERROR_INVALID_ARGUMENT);
    }
    CHECK(set_attribute(screen.get(), element, "title", "\xFF") == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_attribute(screen.get(), element, "title", 5, nullptr, 1) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_attribute(screen.get(), element, "title", 5, nullptr, 0) == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "data-classy", "x") == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "data-iffy", "x") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "title"), ""));
}

TEST_CASE("set attribute of class replaces the class changes before it, and later ones apply") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a" class="old"
data-class-on="true"></p></div>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    const rkui_element element = screen.element("a");

    CHECK(rkui_element_add_class(screen.get(), element, "x", 1) == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "CLASS", "b  a b") == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "class"), "b  a b on"));
    CHECK(rkui_element_add_class(screen.get(), element, "c", 1) == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.attribute("a", "class"), "b a on c"));
}

TEST_CASE("remove attribute takes an attribute away, also one that set attribute added") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" title="old" class="x" style="width: 5px"></p>)x",
                              "p { width: 10px }");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    CHECK(screen.computed("a", "width") == "5px");

    CHECK(set_attribute(screen.get(), element, "data-level", "3") == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), element, "data-level", 10) == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), element, "Title", 5) == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), element, "style", 5) == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), element, "missing", 7) == RKUI_OK);

    CHECK(screen.computed("a", "width") == "10px");
    CHECK(same(attribute_of(screen, element, "title"), "(none)"));
    CHECK(same(attribute_of(screen, element, "data-level"), "(none)"));
    CHECK(same(attribute_of(screen, element, "class"), "x"));
    CHECK(rkui_element_remove_attribute(screen.get(), element, "data-if", 7) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_remove_attribute(screen.get(), element, "", 0) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("changes of id, disabled and tabindex work as in HTML") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button><div id="panel"></div>)x",
                              "body { margin: 0 }\n"
                              "button, div { display: block; width: 100px; height: 40px;"
                              " border: 0; padding: 0 }\n"
                              "button:disabled { width: 50px }");
    REQUIRE(screen.ok());
    const rkui_element play = screen.element("play");
    const rkui_element panel = screen.element("panel");

    CHECK(set_attribute(screen.get(), play, "id", "start") == RKUI_OK);
    CHECK(set_attribute(screen.get(), play, "disabled", "") == RKUI_OK);
    CHECK(set_attribute(screen.get(), panel, "tabindex", "0") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.element("play") == 0);
    CHECK(screen.element("start") == play);
    CHECK(screen.computed("start", "width") == "50px");
    std::uint32_t used = 0;
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, &used) == RKUI_OK);
    rkui_element focused = 0;
    CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
    CHECK(focused == panel);
}

namespace {

std::string text_of(rkui_context* context, rkui_element element) {
    std::size_t length = 0;
    CHECK(rkui_element_get_text(context, element, nullptr, 0, &length) == RKUI_OK);
    std::string text(length, '\0');
    CHECK(rkui_element_get_text(context, element, text.data(), text.size(), &length) == RKUI_OK);
    return text;
}

rkui_result set_text(rkui_context* context, rkui_element element, std::string_view text) {
    return rkui_element_set_text(context, element, text.data(), text.size());
}

} // namespace

TEST_CASE("set text replaces all children of an element with one text, and the old children "
          "are gone for good") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a">Old <b id="b">bold</b> text</p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    const rkui_element bold = screen.element("b");

    CHECK(set_text(screen.get(), element, "New text") == RKUI_OK);
    CHECK(same(text_of(screen.get(), element), "Old bold text"));
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(same(text_of(screen.get(), element), "New text"));
    std::size_t length = 7;
    CHECK(rkui_element_get_text(screen.get(), bold, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(screen.element("b") == 0);
}

TEST_CASE("set text changes the width of a box and of its parents that comes from the content") {
    TestHost host;
    host.files.add("font.ttf", rakit::test::read_browser_file("fonts/NotoSans-Regular.ttf"));
    const InputFixture screen(host,
                              R"x(<div id="a"><p id="b">Old</p></div><p id="c">Old</p>)x"
                              R"x(<div id="d"><p id="e">Old</p></div>)x",
                              "@font-face { font-family: F; src: url(font.ttf) } "
                              "body { font-family: F } "
                              "#a { width: fit-content } #c { min-width: max-content; width: 1px } "
                              "#d { width: 500px; max-width: min-content }");
    REQUIRE(screen.ok());
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    const std::array ids = {"a", "b", "c", "d", "e"};
    std::array<std::string, ids.size()> before;
    for (std::size_t index = 0; index < ids.size(); ++index) {
        before.at(index) = screen.computed(ids.at(index), "width");
    }

    for (const char* changed : {"b", "c", "e"}) {
        CHECK(set_text(screen.get(), screen.element(changed), "New") == RKUI_OK);
    }
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    for (std::size_t index = 0; index < ids.size(); ++index) {
        CHECK(screen.computed(ids.at(index), "width") != before.at(index));
    }
}

TEST_CASE("after set text, the changes of the old children give invalid handle at once") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="a"><p id="b"><b id="c"></b></p></div>)x", "");
    REQUIRE(screen.ok());
    const rkui_element bold = screen.element("c");
    CHECK(add_class(screen, bold, "x") == RKUI_OK);

    CHECK(set_text(screen.get(), screen.element("a"), "") == RKUI_OK);

    CHECK(add_class(screen, bold, "y") == RKUI_ERROR_INVALID_HANDLE);
    CHECK(set_text(screen.get(), screen.element("b"), "z") == RKUI_ERROR_INVALID_HANDLE);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(text_of(screen.get(), screen.element("a")), ""));
    CHECK(screen.computed("a", "height") == "0px");
    CHECK(host.diagnostics.text().empty());
    std::size_t count = 7;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), "div *", 5, nullptr, 0,
                                           &count) == RKUI_OK);
    CHECK(count == 0);
}

TEST_CASE("set text replaces the {{ }} text of an element, and the element keeps its own "
          "bindings") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a" title="{{name}}">Hi {{name}}<b
data-if="name == 'Ana'">!</b></p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::array<char, 8> name{"Ana"};
    bind_text(screen.get(), menu, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "Hi Ana!"));

    CHECK(set_text(screen.get(), screen.element("a"), "Fixed") == RKUI_OK);
    std::snprintf(name.data(), name.size(), "Bo");
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "Fixed"));
    CHECK(same(screen.attribute("a", "title"), "Bo"));
    CHECK(set_text(screen.get(), screen.element("a"), "\xFF") == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_set_text(screen.get(), screen.element("a"), nullptr, 1) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(messages(host).empty());
}

TEST_CASE("the same change again and again does not grow the memory of the document") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    const std::string long_text(200, 'x');
    CHECK(set_text(screen.get(), element, long_text) == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "title", long_text) == RKUI_OK);
    CHECK(add_class(screen, element, "on") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    const std::size_t bytes = host.allocator.live_bytes();

    // Two texts in turn, so that each change replaces the one before.
    const std::string other_text(200, 'y');
    bool all_ok = true;
    for (int round = 0; round < 2000; ++round) {
        const std::string& text = round % 2 == 0 ? other_text : long_text;
        all_ok = all_ok && set_text(screen.get(), element, text) == RKUI_OK &&
                 set_attribute(screen.get(), element, "title", text) == RKUI_OK &&
                 add_class(screen, element, "on") == RKUI_OK &&
                 rkui_element_remove_class(screen.get(), element, "on", 2) == RKUI_OK;
    }
    CHECK(all_ok);
    CHECK(add_class(screen, element, "on") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(host.allocator.live_bytes() < bytes + 16384);
    CHECK(same(attribute_of(screen, element, "class"), "on"));
}

namespace {

// A host function for a binding that tries each change function on an
// element, and keeps the results.
struct ChangeDuringRead {
    rkui_element element = 0;
    std::array<rkui_result, 7> results{};

    static void call(void* user_data, const rkui_call* call) {
        auto* self = static_cast<ChangeDuringRead*>(user_data);
        rkui_context* context = self->context;
        self->results = {
            rkui_element_add_class(context, self->element, "x", 1),
            rkui_element_remove_class(context, self->element, "x", 1),
            rkui_element_set_attribute(context, self->element, "title", 5, "x", 1),
            rkui_element_remove_attribute(context, self->element, "title", 5),
            rkui_element_set_text(context, self->element, "x", 1),
            rkui_element_add_listener(context, self->element, RKUI_EVENT_CLICK, &ignore, nullptr,
                                      &self->listener),
            rkui_listener_remove(context, 1),
        };
        call->result->type = RKUI_VALUE_STRING;
        call->result->string = "read";
        call->result->string_length = 4;
    }

    static void ignore(void* /*user_data*/, const rkui_event* /*event*/) {}

    rkui_context* context = nullptr;
    rkui_listener listener = 0;
};

} // namespace

TEST_CASE("the change and listener functions give busy in a host function that reads a value") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{read()}}</p></div>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    ChangeDuringRead change{.context = screen.get()};
    REQUIRE(rkui_register_function(screen.get(), "read", 4, &ChangeDuringRead::call, &change) ==
            RKUI_OK);
    REQUIRE(screen.load());
    change.element = screen.element("a");
    REQUIRE(screen.update());

    for (const rkui_result result : change.results) {
        CHECK(result == RKUI_ERROR_BUSY);
    }
    CHECK(same(screen.text("a"), "read"));
}

TEST_CASE("the last change of a text wins, and an update after it with no change allocates "
          "nothing") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a">Old</p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");

    CHECK(set_text(screen.get(), element, "First") == RKUI_OK);
    CHECK(set_text(screen.get(), element, "Second") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(text_of(screen.get(), element), "Second"));
    const std::size_t allocations = host.allocator.total_allocations();

    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(host.allocator.total_allocations() == allocations);
}

namespace {

// Records each call of a listener as one line, such as
// "click on=panel target=play", with the ids of the elements.
struct EventRecorder {
    const InputFixture* screen = nullptr;
    std::vector<std::string> lines;
    rkui_document document = 0;

    [[nodiscard]] std::string id_of(rkui_element element) const {
        if (element == 0) {
            return "0";
        }
        std::array<char, 32> buffer{};
        std::size_t length = 0;
        std::uint32_t has = 0;
        if (rkui_element_get_attribute(screen->get(), element, "id", 2, buffer.data(),
                                       buffer.size(), &length, &has) != RKUI_OK) {
            return "(stale)";
        }
        return has != 0 ? std::string(buffer.data(), length) : "(no id)";
    }

    static void record(void* user_data, const rkui_event* event) {
        auto* self = static_cast<EventRecorder*>(user_data);
        constexpr std::array<std::string_view, 4> names{"click", "back", "focus", "blur"};
        std::string line(event->type < names.size() ? names.at(event->type) : "?");
        line += " on=" + self->id_of(event->current_element);
        line += " target=" + self->id_of(event->target);
        self->lines.push_back(line);
        self->document = event->document;
    }
};

rkui_listener listen(const InputFixture& screen, std::string_view element_id, rkui_event_type type,
                     EventRecorder& events) {
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element(element_id), type,
                                    &EventRecorder::record, &events, &listener) == RKUI_OK);
    return listener;
}

// Buttons of 100 x 40 px in a column, with no gaps.
constexpr std::string_view column_css = "body { margin: 0 }\n"
                                        "button { display: block; width: 100px; height: 40px;"
                                        " border: 0; padding: 0 }";

} // namespace

TEST_CASE("a click listener gets the click with its user data, the target and its own element, "
          "and stops after its removal") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="panel"><button id="play"></button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    const rkui_listener listener = listen(screen, "panel", RKUI_EVENT_CLICK, events);
    REQUIRE(listener != 0);

    screen.click(10.0F, 10.0F);

    REQUIRE(events.lines.size() == 1);
    CHECK(same(events.lines[0], "click on=panel target=play"));
    CHECK(events.document == screen.document());
    CHECK(rkui_listener_remove(screen.get(), listener) == RKUI_OK);
    screen.click(10.0F, 10.0F);
    CHECK(events.lines.size() == 1);
    CHECK(rkui_listener_remove(screen.get(), listener) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("after a hot reload of the HTML file, the document of an event is the loaded document") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button>)x", column_css);
    REQUIRE(screen.ok());
    host.files.add("menu.html", R"x(<link rel="stylesheet" href="menu.css"><button id="play">)x"
                                R"x(</button><button id="quit"></button>)x");
    REQUIRE(rkui_file_changed(screen.get(), "menu.html", 9) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    (void)listen(screen, "play", RKUI_EVENT_CLICK, events);

    screen.click(50.0F, 20.0F);

    CHECK((events.lines == std::vector<std::string>{"click on=play target=play"}));
    CHECK(events.document == screen.document());
}

TEST_CASE("click listeners run from the target up, each in the order of its adds, and before "
          "the data-on-click function") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="panel" data-on-click="start()">)x"
                              R"x(<button id="play"></button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    struct Order {
        EventRecorder* events;
        static void record(void* user_data, const rkui_call* /*call*/) {
            static_cast<Order*>(user_data)->events->lines.emplace_back("start()");
        }
    } order{&events};
    REQUIRE(rkui_register_function(screen.get(), "start", 5, &Order::record, &order) == RKUI_OK);
    (void)listen(screen, "panel", RKUI_EVENT_CLICK, events);
    (void)listen(screen, "play", RKUI_EVENT_CLICK, events);
    (void)listen(screen, "panel", RKUI_EVENT_CLICK, events);

    screen.click(10.0F, 10.0F);

    REQUIRE(events.lines.size() == 4);
    CHECK(same(events.lines[0], "click on=play target=play"));
    CHECK(same(events.lines[1], "click on=panel target=play"));
    CHECK(same(events.lines[2], "click on=panel target=play"));
    CHECK(same(events.lines[3], "start()"));
}

TEST_CASE("a listener on a list parent gets the clicks of the data-for copies, and a copy "
          "cannot have a listener") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="list" data-model="m"><button class="item")x"
                              R"x( data-for="name in names">{{name}}</button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(screen.get(), "m", 1, &menu) == RKUI_OK);
    TextList names{.texts = {"Ana", "Bo"}};
    bind_list(screen.get(), menu, "names", names.binding());
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    std::array<rkui_element, 2> items{};
    std::size_t count = 0;
    CHECK(rkui_document_query_selector_all(screen.get(), screen.document(), ".item", 5,
                                           items.data(), items.size(), &count) == RKUI_OK);
    REQUIRE(count == 2);
    rkui_element target = 0;
    struct Target {
        static void keep(void* user_data, const rkui_event* event) {
            *static_cast<rkui_element*>(user_data) = event->target;
        }
    };
    rkui_listener listener = 7;
    CHECK(rkui_element_add_listener(screen.get(), items[1], RKUI_EVENT_CLICK, &Target::keep,
                                    &target, &listener) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(listener == 0);
    CHECK(rkui_element_add_listener(screen.get(), screen.element("list"), RKUI_EVENT_CLICK,
                                    &Target::keep, &target, &listener) == RKUI_OK);

    screen.click(10.0F, 50.0F);

    CHECK(target == items[1]);
}

TEST_CASE("a listener goes with its element: at the unload of its document, and when set text "
          "removes the element") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="panel"><button id="play"></button></div>)x"
                              R"x(<button id="quit"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    const rkui_listener on_play = listen(screen, "play", RKUI_EVENT_CLICK, events);
    const rkui_listener on_panel = listen(screen, "panel", RKUI_EVENT_CLICK, events);
    const rkui_listener on_quit = listen(screen, "quit", RKUI_EVENT_CLICK, events);

    CHECK(set_text(screen.get(), screen.element("panel"), "Play") == RKUI_OK);

    CHECK(rkui_listener_remove(screen.get(), on_play) == RKUI_ERROR_INVALID_HANDLE);
    rkui_listener refused = 7;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("play"), RKUI_EVENT_CLICK,
                                    &EventRecorder::record, &events,
                                    &refused) == RKUI_ERROR_INVALID_HANDLE);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    CHECK(rkui_listener_remove(screen.get(), on_panel) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_listener_remove(screen.get(), on_quit) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(events.lines.empty());
}

TEST_CASE("a listener can unload its document, and then no other listener or function of the "
          "click runs") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="panel" data-on-click="start()">)x"
                              R"x(<button id="play"></button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    rakit::test::CallRecorder calls;
    screen.record("start", calls);
    struct Unload {
        rkui_context* context;
        rkui_document document;
        static void run(void* user_data, const rkui_event* /*event*/) {
            const auto* self = static_cast<Unload*>(user_data);
            CHECK(rkui_document_unload(self->context, self->document) == RKUI_OK);
        }
    } unload{.context = screen.get(), .document = screen.document()};
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("play"), RKUI_EVENT_CLICK,
                                    &Unload::run, &unload, &listener) == RKUI_OK);
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    (void)listen(screen, "play", RKUI_EVENT_CLICK, events);
    (void)listen(screen, "panel", RKUI_EVENT_CLICK, events);

    screen.click(10.0F, 10.0F);

    CHECK(events.lines.empty());
    CHECK(calls.lines.empty());
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
}

TEST_CASE("a listener that a listener removes gets no call, and one that it adds gets only the "
          "next events") {
    TestHost host;
    const InputFixture screen(host, R"x(<div id="panel"><button id="play"></button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    struct Change {
        const InputFixture* screen;
        EventRecorder* events;
        rkui_listener remove;
        static void run(void* user_data, const rkui_event* /*event*/) {
            auto* self = static_cast<Change*>(user_data);
            CHECK(rkui_listener_remove(self->screen->get(), self->remove) == RKUI_OK);
            self->remove = 0;
            (void)listen(*self->screen, "panel", RKUI_EVENT_CLICK, *self->events);
            (void)listen(*self->screen, "play", RKUI_EVENT_CLICK, *self->events);
        }
    } change{.screen = &screen, .events = &events, .remove = 0};
    rkui_listener first = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("play"), RKUI_EVENT_CLICK,
                                    &Change::run, &change, &first) == RKUI_OK);
    change.remove = listen(screen, "play", RKUI_EVENT_CLICK, events);

    screen.click(10.0F, 10.0F);
    CHECK(events.lines.empty());
    CHECK(rkui_listener_remove(screen.get(), first) == RKUI_OK);
    screen.click(10.0F, 10.0F);

    REQUIRE(events.lines.size() == 2);
    CHECK(same(events.lines[0], "click on=play target=play"));
    CHECK(same(events.lines[1], "click on=panel target=play"));
}

TEST_CASE("a back listener gets the back button from the focused element up, and then the UI "
          "uses the event") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="menu"><button id="play"></button></div>)x"
                              R"x(<button id="quit"></button>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    (void)listen(screen, "menu", RKUI_EVENT_BACK, events);
    std::uint32_t used = 7;

    // With no focus and no body, back goes to the top-level elements.
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);
    CHECK(used == 1);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("quit")) == RKUI_OK);
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);
    CHECK(used == 0);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("play")) == RKUI_OK);
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);

    CHECK(used == 1);
    REQUIRE(events.lines.size() == 2);
    CHECK(same(events.lines[0], "back on=menu target=menu"));
    CHECK(same(events.lines[1], "back on=menu target=play"));
}

TEST_CASE("focus and blur listeners get each focus move after the call that moves it") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="menu"><button id="play"></button>)x"
                              R"x(<button id="quit"></button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    (void)listen(screen, "menu", RKUI_EVENT_FOCUS, events);
    (void)listen(screen, "menu", RKUI_EVENT_BLUR, events);
    (void)listen(screen, "play", RKUI_EVENT_BLUR, events);
    std::uint32_t used = 0;

    CHECK(rkui_navigate(screen.get(), RKUI_NAV_DOWN, &used) == RKUI_OK);
    CHECK(events.lines.size() == 1);
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_DOWN, &used) == RKUI_OK);
    CHECK(events.lines.size() == 4);
    (void)screen.move(10.0F, 10.0F);
    (void)screen.press();
    CHECK(events.lines.size() == 6);
    (void)screen.release();
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);

    REQUIRE(events.lines.size() == 8);
    CHECK(same(events.lines[0], "focus on=menu target=play"));
    CHECK(same(events.lines[1], "blur on=play target=play"));
    CHECK(same(events.lines[2], "blur on=menu target=play"));
    CHECK(same(events.lines[3], "focus on=menu target=quit"));
    CHECK(same(events.lines[4], "blur on=menu target=quit"));
    CHECK(same(events.lines[5], "focus on=menu target=play"));
    CHECK(same(events.lines[6], "blur on=play target=play"));
    CHECK(same(events.lines[7], "blur on=menu target=play"));
}

namespace {

// A menu of buttons in a model "m" whose value "show" keeps the button
// "gone", with a blur listener on the menu.
class BlurFixture {
  public:
    explicit BlurFixture(TestHost& host)
        : screen_(host,
                  R"x(<div id="menu" data-model="m"><button id="a"></button>)x"
                  R"x(<button id="gone" data-if="show"></button></div>)x",
                  std::string(column_css) + "\n.hidden { display: none }") {
        REQUIRE(screen_.ok());
        rkui_model menu = 0;
        REQUIRE(rkui_model_create(screen_.get(), "m", 1, &menu) == RKUI_OK);
        const rkui_binding binding{
            .struct_size = sizeof(rkui_binding),
            .type = RKUI_BINDING_BOOLEAN,
            .flags = 0,
            .data = &show_,
            .list = {},
            .capacity = 0,
        };
        REQUIRE(rkui_model_bind(screen_.get(), menu, "show", 4, &binding) == RKUI_OK);
        REQUIRE(rkui_update(screen_.get(), 0.0F) == RKUI_OK);
        events_.screen = &screen_;
        (void)listen(screen_, "menu", RKUI_EVENT_BLUR, events_);
    }

    [[nodiscard]] const InputFixture& screen() const noexcept { return screen_; }
    [[nodiscard]] const std::vector<std::string>& lines() const noexcept { return events_.lines; }
    void hide_gone() noexcept { show_ = false; }

    // Gives the focus to an element, then updates after `change`.
    template <class Change> void focus_then_update(std::string_view element_id, Change change) {
        REQUIRE(rkui_set_focus(screen_.get(), screen_.element(element_id)) == RKUI_OK);
        change();
        CHECK(events_.lines.empty());
        REQUIRE(rkui_update(screen_.get(), 0.0F) == RKUI_OK);
        rkui_element focused = 7;
        CHECK(rkui_get_focus(screen_.get(), &focused) == RKUI_OK);
        CHECK(focused == 0);
    }

  private:
    InputFixture screen_;
    bool show_ = true;
    EventRecorder events_;
};

} // namespace

TEST_CASE("blur listeners run at the end of the update that hides the focused element, as in "
          "Chrome") {
    TestHost host;
    BlurFixture menu(host);

    menu.focus_then_update("a", [&] noexcept {
        CHECK(add_class(menu.screen(), menu.screen().element("a"), "hidden") == RKUI_OK);
    });

    REQUIRE(menu.lines().size() == 1);
    CHECK(same(menu.lines()[0], "blur on=menu target=a"));
}

TEST_CASE("blur listeners run at the end of the update that disables the focused element") {
    TestHost host;
    BlurFixture menu(host);

    menu.focus_then_update("a", [&] noexcept {
        CHECK(set_attribute(menu.screen().get(), menu.screen().element("a"), "disabled", "") ==
              RKUI_OK);
    });

    REQUIRE(menu.lines().size() == 1);
    CHECK(same(menu.lines()[0], "blur on=menu target=a"));
}

TEST_CASE("blur listeners run at the end of the update whose bindings remove the focused "
          "element") {
    TestHost host;
    BlurFixture menu(host);

    menu.focus_then_update("gone", [&] noexcept { menu.hide_gone(); });

    // The target is not in the tree any more, so its handle gives no id.
    REQUIRE(menu.lines().size() == 1);
    CHECK(same(menu.lines()[0], "blur on=menu target=(stale)"));
}

TEST_CASE("add listener checks its arguments") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a"></p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    EventRecorder events{.screen = &screen, .lines = {}, .document = 0};
    rkui_listener listener = 7;

    CHECK(rkui_element_add_listener(screen.get(), element, RKUI_EVENT_TRANSITION_END + 1,
                                    &EventRecorder::record, &events,
                                    &listener) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(listener == 0);
    CHECK(rkui_element_add_listener(screen.get(), element, RKUI_EVENT_CLICK, nullptr, &events,
                                    &listener) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_add_listener(nullptr, element, RKUI_EVENT_CLICK, &EventRecorder::record,
                                    &events, &listener) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_add_listener(screen.get(), element, RKUI_EVENT_CLICK, &EventRecorder::record,
                                    &events, nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_add_listener(screen.get(), element + 1, RKUI_EVENT_CLICK,
                                    &EventRecorder::record, &events,
                                    &listener) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_listener_remove(screen.get(), 0) == RKUI_OK);
    CHECK(rkui_listener_remove(nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_listener_remove(screen.get(), element) == RKUI_ERROR_INVALID_HANDLE);
}

namespace {

// A listener that writes its own name to a shared log.
struct NamedListener {
    std::vector<std::string>* log;
    std::string name;

    static void record(void* user_data, const rkui_event* /*event*/) {
        const auto* self = static_cast<NamedListener*>(user_data);
        self->log->push_back(self->name);
    }
};

} // namespace

TEST_CASE("the listeners of one element run in the order of their adds") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button>)x", column_css);
    REQUIRE(screen.ok());
    std::vector<std::string> log;
    NamedListener first{.log = &log, .name = "first"};
    NamedListener second{.log = &log, .name = "second"};
    NamedListener third{.log = &log, .name = "third"};
    rkui_listener handle = 0;
    const rkui_element play = screen.element("play");
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &first, &handle) == RKUI_OK);
    rkui_listener removed = 0;
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &second, &removed) == RKUI_OK);
    CHECK(rkui_listener_remove(screen.get(), removed) == RKUI_OK);
    // The free entry of the removed listener gets the third one.
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &third, &handle) == RKUI_OK);
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &second, &handle) == RKUI_OK);

    screen.click(10.0F, 10.0F);

    REQUIRE(log.size() == 3);
    CHECK(same(log[0], "first"));
    CHECK(same(log[1], "third"));
    CHECK(same(log[2], "second"));
    CHECK(rkui_listener_remove(screen.get(), removed) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("a context can add and remove listeners again and again, more than the most that it "
          "holds at one time") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button>)x", column_css);
    REQUIRE(screen.ok());
    std::vector<std::string> log;
    NamedListener named{.log = &log, .name = "last"};
    const rkui_element play = screen.element("play");
    rkui_listener handle = 0;
    bool all_ok = true;
    const std::size_t bytes = host.allocator.live_bytes();

    for (int round = 0; round < 70000 && all_ok; ++round) {
        all_ok = rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK,
                                           &NamedListener::record, &named, &handle) == RKUI_OK &&
                 rkui_listener_remove(screen.get(), handle) == RKUI_OK;
    }
    CHECK(all_ok);
    CHECK(host.allocator.live_bytes() < bytes + 1024);
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &named, &handle) == RKUI_OK);
    screen.click(10.0F, 10.0F);

    CHECK(log.size() == 1);
}

TEST_CASE("the blur of a focused data-for copy has the handle of the copy after the nodes "
          "changed") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="list" data-model="m"><button class="item")x"
                              R"x( data-for="name in names">{{name}}</button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(screen.get(), "m", 1, &menu) == RKUI_OK);
    TextList names{.texts = {"Ana", "Bo"}};
    bind_list(screen.get(), menu, "names", names.binding());
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_element first = 0;
    CHECK(rkui_document_query_selector(screen.get(), screen.document(), ".item", 5, &first) ==
          RKUI_OK);
    REQUIRE(rkui_set_focus(screen.get(), first) == RKUI_OK);
    rkui_element target = 0;
    struct Target {
        static void keep(void* user_data, const rkui_event* event) {
            *static_cast<rkui_element*>(user_data) = event->target;
        }
    };
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("list"), RKUI_EVENT_BLUR,
                                    &Target::keep, &target, &listener) == RKUI_OK);
    names.texts.emplace_back("Cy");
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    rkui_element focused = 0;
    CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
    CHECK(focused != first);

    REQUIRE(rkui_set_focus(screen.get(), 0) == RKUI_OK);

    CHECK(target == focused);
    CHECK(same(text_of(screen.get(), target), "Ana"));
}

namespace {

// A document with a status text, an empty paragraph and a data-for list of
// "Ana" and "Bo", after its first update.
class StatusAndList {
  public:
    explicit StatusAndList(TestHost& host)
        : screen_(host, R"(<div data-model="m"><p id="status">ready</p><p id="empty"></p>
<ul><li data-for="name in names">{{name}}</li></ul></div>)") {
        REQUIRE(screen_.ok());
        const rkui_model menu = screen_.model("m");
        bind_list(screen_.get(), menu, "names", names_.binding());
        REQUIRE(screen_.load());
        REQUIRE(screen_.update());
        std::size_t count = 0;
        CHECK(rkui_document_query_selector_all(screen_.get(), screen_.document(), "li", 2,
                                               items_.data(), items_.size(), &count) == RKUI_OK);
        CHECK(count == 2);
    }

    [[nodiscard]] BindingFixture& screen() noexcept { return screen_; }
    // The handle of the second list item after the first update.
    [[nodiscard]] rkui_element second_item() const noexcept { return items_[1]; }

  private:
    BindingFixture screen_;
    TextList names_{.texts = {"Ana", "Bo"}};
    std::array<rkui_element, 2> items_{};
};

} // namespace

TEST_CASE("set text of an element with one text keeps the handles of data-for copies, as a "
          "change of text does") {
    TestHost host;
    StatusAndList page(host);
    BindingFixture& screen = page.screen();

    CHECK(set_text(screen.get(), screen.element("status"), "one") == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(text_of(screen.get(), page.second_item()), "Bo"));
    CHECK(set_text(screen.get(), screen.element("status"), "") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(text_of(screen.get(), page.second_item()), "Bo"));
    CHECK(same(screen.text("status"), ""));
}

TEST_CASE("set text of an empty element adds a node, so the handles of data-for copies stop, as "
          "after a change of the list") {
    TestHost host;
    StatusAndList page(host);
    BindingFixture& screen = page.screen();

    CHECK(set_text(screen.get(), screen.element("empty"), "new") == RKUI_OK);
    REQUIRE(screen.update());

    std::size_t length = 0;
    CHECK(rkui_element_get_text(screen.get(), page.second_item(), nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(same(screen.text("empty"), "new"));
}

TEST_CASE("the same change again does not bind the document again") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" class="x">Old</p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    CHECK(set_text(screen.get(), element, "Score: 10") == RKUI_OK);
    CHECK(add_class(screen, element, "on") == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "Title", "tip") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    const std::size_t allocations = host.allocator.total_allocations();

    CHECK(set_text(screen.get(), element, "Score: 10") == RKUI_OK);
    CHECK(add_class(screen, element, "on") == RKUI_OK);
    CHECK(set_attribute(screen.get(), element, "title", "tip") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(host.allocator.total_allocations() == allocations);
    CHECK(set_text(screen.get(), element, "Score: 11") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(text_of(screen.get(), element), "Score: 11"));
}

TEST_CASE("the same change of the class attribute again drops the class changes after the "
          "first one") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a">p</p><p id="b" class="x">p</p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element first = screen.element("a");
    const rkui_element second = screen.element("b");
    CHECK(set_attribute(screen.get(), first, "class", "z") == RKUI_OK);
    CHECK(add_class(screen, first, "c") == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), second, "class", 5) == RKUI_OK);
    CHECK(add_class(screen, second, "q") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(attribute_of(screen, first, "class"), "z c"));

    CHECK(set_attribute(screen.get(), first, "class", "z") == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), second, "class", 5) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(same(attribute_of(screen, first, "class"), "z"));
    CHECK(same(attribute_of(screen, second, "class"), "(none)"));
}

TEST_CASE("a class that code removed and then adds again goes to the end, as with classList") {
    TestHost host;
    const InputFixture screen(host, R"x(<p id="a" class="x y">p</p>)x", "");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    CHECK(rkui_element_remove_class(screen.get(), element, "x", 1) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "class"), "y"));

    CHECK(add_class(screen, element, "x") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(attribute_of(screen, element, "class"), "y x"));
    CHECK(add_class(screen, element, "x") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(same(attribute_of(screen, element, "class"), "y x"));
}

namespace {

// A list of the buttons "Ana" and "Bo" in a div with data-on-click and
// data-on-back, with the attributes `item_attributes` on the buttons, and a
// listener of `type` on the div that adds a node and updates, so that the
// handles of the copies stop during the event.
class UpdatingListener {
  public:
    UpdatingListener(TestHost& host, std::string_view item_attributes, rkui_event_type type)
        : screen_(host,
                  R"x(<div id="list" data-model="m" data-on-click="start()")x"
                  R"x( data-on-back="leave()"><p id="empty"></p><button class="item")x"
                  R"x( data-for="name in names" )x" +
                      std::string(item_attributes) + R"x(>{{name}}</button></div>)x",
                  column_css) {
        REQUIRE(screen_.ok());
        rkui_model menu = 0;
        REQUIRE(rkui_model_create(screen_.get(), "m", 1, &menu) == RKUI_OK);
        bind_list(screen_.get(), menu, "names", names_.binding());
        for (const std::string_view name : {"start", "leave", "pick", "back"}) {
            screen_.record(name, calls_);
        }
        REQUIRE(rkui_update(screen_.get(), 0.0F) == RKUI_OK);
        rkui_listener listener = 0;
        CHECK(rkui_element_add_listener(screen_.get(), screen_.element("list"), type, &run, this,
                                        &listener) == RKUI_OK);
    }

    [[nodiscard]] const InputFixture& screen() const noexcept { return screen_; }
    [[nodiscard]] const std::vector<std::string>& calls() const noexcept { return calls_.lines; }

    // Gives the focus to the second button and presses back.
    void back_on_second() const {
        rkui_element second = 0;
        std::array<rkui_element, 2> items{};
        std::size_t count = 0;
        CHECK(rkui_document_query_selector_all(screen_.get(), screen_.document(), ".item", 5,
                                               items.data(), items.size(), &count) == RKUI_OK);
        second = items[1];
        REQUIRE(rkui_set_focus(screen_.get(), second) == RKUI_OK);
        std::uint32_t used = 0;
        CHECK(rkui_back(screen_.get(), &used) == RKUI_OK);
        CHECK(used == 1);
    }

  private:
    static void run(void* user_data, const rkui_event* /*event*/) {
        const auto* self = static_cast<UpdatingListener*>(user_data);
        CHECK(set_text(self->screen_.get(), self->screen_.element("empty"), "new") == RKUI_OK);
        CHECK(rkui_update(self->screen_.get(), 0.0F) == RKUI_OK);
    }

    InputFixture screen_;
    TextList names_{.texts = {"Ana", "Bo"}};
    rakit::test::CallRecorder calls_;
};

} // namespace

TEST_CASE("the data-on-click function of a parent runs also when a click listener changed the "
          "nodes and updated") {
    TestHost host;
    const UpdatingListener page(host, "", RKUI_EVENT_CLICK);

    page.screen().click(10.0F, 50.0F);

    REQUIRE(page.calls().size() == 1);
    CHECK(same(page.calls()[0], "start()"));
}

TEST_CASE("the data-on-click function of a data-for copy runs with its item also when a click "
          "listener changed the nodes and updated") {
    TestHost host;
    const UpdatingListener page(host, R"x(data-on-click="pick(name)")x", RKUI_EVENT_CLICK);

    // The margins of the empty paragraph put "Bo" from 56 to 96 px.
    page.screen().click(10.0F, 70.0F);

    REQUIRE(page.calls().size() == 1);
    CHECK(same(page.calls()[0], "pick('Bo')"));
}

TEST_CASE("the data-on-back functions of a data-for copy and of a parent run also when a back "
          "listener changed the nodes and updated") {
    TestHost host;
    const UpdatingListener own(host, R"x(data-on-back="back(name)")x", RKUI_EVENT_BACK);
    own.back_on_second();
    TestHost parent_host;
    const UpdatingListener parent(parent_host, "", RKUI_EVENT_BACK);
    parent.back_on_second();

    REQUIRE(own.calls().size() == 1);
    CHECK(same(own.calls()[0], "back('Bo')"));
    REQUIRE(parent.calls().size() == 1);
    CHECK(same(parent.calls()[0], "leave()"));
}

TEST_CASE("a context holds at most 65535 listeners, and a removed one makes room") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="play"></button>)x", column_css);
    REQUIRE(screen.ok());
    std::vector<std::string> log;
    NamedListener named{.log = &log, .name = "last"};
    const rkui_element play = screen.element("play");
    std::vector<rkui_listener> handles(65535);
    bool all_ok = true;
    for (rkui_listener& handle : handles) {
        all_ok =
            all_ok && rkui_element_add_listener(screen.get(), play, RKUI_EVENT_FOCUS,
                                                &NamedListener::record, &named, &handle) == RKUI_OK;
    }
    REQUIRE(all_ok);
    rkui_listener extra = 7;

    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &named, &extra) == RKUI_ERROR_OUT_OF_MEMORY);
    CHECK(extra == 0);
    CHECK(rkui_listener_remove(screen.get(), handles[100]) == RKUI_OK);
    CHECK(rkui_element_add_listener(screen.get(), play, RKUI_EVENT_CLICK, &NamedListener::record,
                                    &named, &extra) == RKUI_OK);
    screen.click(10.0F, 10.0F);
    CHECK(log.size() == 65535);
}

TEST_CASE("when a click listener removes the clicked copy and updates, the data-on-click "
          "function of the nearest parent that is still there runs") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="outer" data-on-click="start()"><div data-model="m">)x"
                              R"x(<div id="list" data-if="names_shown"><button class="item")x"
                              R"x( data-for="name in names">{{name}}</button></div></div></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(screen.get(), "m", 1, &menu) == RKUI_OK);
    TextList names{.texts = {"Ana", "Bo"}};
    bind_list(screen.get(), menu, "names", names.binding());
    bool shown = true;
    const rkui_binding binding{
        .struct_size = sizeof(rkui_binding),
        .type = RKUI_BINDING_BOOLEAN,
        .flags = 0,
        .data = &shown,
        .list = {},
        .capacity = 0,
    };
    REQUIRE(rkui_model_bind(screen.get(), menu, "names_shown", 11, &binding) == RKUI_OK);
    rakit::test::CallRecorder calls;
    screen.record("start", calls);
    screen.record("pick", calls);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    struct HideAndUpdate {
        rkui_context* context;
        bool* shown;
        static void run(void* user_data, const rkui_event* /*event*/) {
            const auto* self = static_cast<HideAndUpdate*>(user_data);
            *self->shown = false;
            CHECK(rkui_update(self->context, 0.0F) == RKUI_OK);
        }
    } hide{.context = screen.get(), .shown = &shown};
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("outer"), RKUI_EVENT_CLICK,
                                    &HideAndUpdate::run, &hide, &listener) == RKUI_OK);

    screen.click(10.0F, 10.0F);

    REQUIRE(calls.lines.size() == 1);
    CHECK(same(calls.lines[0], "start()"));
}

TEST_CASE("when a click listener changes the number of copies and updates, a copy with its own "
          "data-on-click runs nothing, because its place can show another item") {
    TestHost host;
    const InputFixture screen(host,
                              R"x(<div id="list" data-model="m" data-on-click="start()">)x"
                              R"x(<button class="item" data-for="name in names")x"
                              R"x( data-on-click="pick(name)">{{name}}</button></div>)x",
                              column_css);
    REQUIRE(screen.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(screen.get(), "m", 1, &menu) == RKUI_OK);
    TextList names{.texts = {"Ana", "Bo"}};
    bind_list(screen.get(), menu, "names", names.binding());
    rakit::test::CallRecorder calls;
    screen.record("start", calls);
    screen.record("pick", calls);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    struct Prepend {
        rkui_context* context;
        TextList* names;
        static void run(void* user_data, const rkui_event* /*event*/) {
            const auto* self = static_cast<Prepend*>(user_data);
            self->names->texts.insert(self->names->texts.begin(), "Zed");
            CHECK(rkui_update(self->context, 0.0F) == RKUI_OK);
        }
    } prepend{.context = screen.get(), .names = &names};
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("list"), RKUI_EVENT_CLICK,
                                    &Prepend::run, &prepend, &listener) == RKUI_OK);

    screen.click(10.0F, 10.0F);

    CHECK(calls.lines.empty());
    CHECK(names.texts.size() == 3);
}

namespace {

// Two lists: "first" with a data-on-click on each copy, and "second", with a
// click listener on the first list that runs `change` and updates.
class TwoLists {
  public:
    explicit TwoLists(TestHost& host)
        : screen_(host,
                  R"x(<div data-model="m"><div id="first" data-on-click="start()">)x"
                  R"x(<button class="item" data-for="name in names" data-on-click="pick(name)">)x"
                  R"x({{name}}</button></div><div><button class="other")x"
                  R"x( data-for="line in lines">{{line}}</button></div></div>)x",
                  column_css) {
        REQUIRE(screen_.ok());
        rkui_model menu = 0;
        REQUIRE(rkui_model_create(screen_.get(), "m", 1, &menu) == RKUI_OK);
        bind_list(screen_.get(), menu, "names", names_.binding());
        bind_list(screen_.get(), menu, "lines", lines_.binding());
        screen_.record("start", calls_);
        screen_.record("pick", calls_);
        REQUIRE(rkui_update(screen_.get(), 0.0F) == RKUI_OK);
        rkui_listener listener = 0;
        CHECK(rkui_element_add_listener(screen_.get(), screen_.element("first"), RKUI_EVENT_CLICK,
                                        &run, this, &listener) == RKUI_OK);
    }

    // Clicks "Bo", the second item of the first list, while the listener
    // removes `removed` items of the first list from its start and adds
    // `added` lines to the second list.
    std::vector<std::string> click_bo(std::size_t removed, std::size_t added) {
        removed_ = removed;
        added_ = added;
        screen_.click(10.0F, 50.0F);
        return calls_.lines;
    }

  private:
    static void run(void* user_data, const rkui_event* /*event*/) {
        auto* self = static_cast<TwoLists*>(user_data);
        self->names_.texts.erase(self->names_.texts.begin(),
                                 self->names_.texts.begin() +
                                     static_cast<std::ptrdiff_t>(self->removed_));
        for (std::size_t line = 0; line < self->added_; ++line) {
            self->lines_.texts.emplace_back("line");
        }
        CHECK(rkui_update(self->screen_.get(), 0.0F) == RKUI_OK);
    }

    InputFixture screen_;
    TextList names_{.texts = {"Ana", "Bo", "Cy"}};
    TextList lines_{.texts = {"one"}};
    rakit::test::CallRecorder calls_;
    std::size_t removed_ = 0;
    std::size_t added_ = 0;
};

} // namespace

TEST_CASE("a click on a copy runs no function when its own list changes its count, also when "
          "another list changes the other way") {
    TestHost host;
    TwoLists page(host);

    CHECK(page.click_bo(1, 2).empty());
}

TEST_CASE("a click on a copy runs its own function when only another list changes its count") {
    TestHost host;
    TwoLists page(host);

    const std::vector<std::string> calls = page.click_bo(0, 2);

    REQUIRE(calls.size() == 1);
    CHECK(same(calls[0], "pick('Bo')"));
}
