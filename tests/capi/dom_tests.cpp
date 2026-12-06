// Tests of the DOM functions of the C API: queries with selectors, changes of
// classes, attributes and text from native code, and event listeners.
#include "binding_fixture.hpp"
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

    for (const std::string_view selector : {"", "  ", "p + p", "p::before", ".item {", "p,", "#"}) {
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

    for (int round = 0; round < 2000; ++round) {
        CHECK(set_text(screen.get(), element, long_text) == RKUI_OK);
        CHECK(set_attribute(screen.get(), element, "title", long_text) == RKUI_OK);
        CHECK(add_class(screen, element, "on") == RKUI_OK);
        CHECK(rkui_element_remove_class(screen.get(), element, "on", 2) == RKUI_OK);
    }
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
    std::array<rkui_result, 5> results{};

    static void call(void* user_data, const rkui_call* call) {
        auto* self = static_cast<ChangeDuringRead*>(user_data);
        rkui_context* context = self->context;
        self->results = {
            rkui_element_add_class(context, self->element, "x", 1),
            rkui_element_remove_class(context, self->element, "x", 1),
            rkui_element_set_attribute(context, self->element, "title", 5, "x", 1),
            rkui_element_remove_attribute(context, self->element, "title", 5),
            rkui_element_set_text(context, self->element, "x", 1),
        };
        call->result->type = RKUI_VALUE_STRING;
        call->result->string = "read";
        call->result->string_length = 4;
    }

    rkui_context* context = nullptr;
};

} // namespace

TEST_CASE("the change functions give busy in a host function that reads a value") {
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
