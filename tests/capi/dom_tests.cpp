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
#include <string>
#include <string_view>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::BindingFixture;
using rakit::test::InputFixture;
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
