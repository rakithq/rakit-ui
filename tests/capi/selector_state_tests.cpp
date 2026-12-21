// Tests of the C API: styles follow the changes that the selectors test, also
// for elements after the one that changed, and for text and lists.

#include "binding_fixture.hpp"
#include "input_fixture.hpp"
#include "query.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

using rakit::test::bind_text;
using rakit::test::binding_of;
using rakit::test::BindingFixture;
using rakit::test::InputFixture;
using rakit::test::matches_of;
using rakit::test::same;
using rakit::test::SlotList;
using rakit::test::TestHost;

namespace {

void add_class(const InputFixture& screen, std::string_view element_id, std::string_view name) {
    CHECK(rkui_element_add_class(screen.get(), screen.element(element_id), name.data(),
                                 name.size()) == RKUI_OK);
}

void type_text(const InputFixture& screen, std::string_view text) {
    CHECK(rkui_text_input(screen.get(), text.data(), text.size(), nullptr) == RKUI_OK);
}

void press_key(const InputFixture& screen, rkui_key_id key) {
    CHECK(rkui_key(screen.get(), key, nullptr) == RKUI_OK);
}

void navigate(const InputFixture& screen, rkui_nav_direction direction) {
    CHECK(rkui_navigate(screen.get(), direction, nullptr) == RKUI_OK);
}

// Binds the list as "slots".
void bind_list(rkui_context* context, rkui_model model, SlotList& slots) {
    const rkui_binding binding = slots.binding();
    CHECK(rkui_model_bind(context, model, "slots", 5, &binding) == RKUI_OK);
}

std::string matches_of(const InputFixture& screen, std::string_view selector) {
    return matches_of(screen.get(), screen.document(), selector);
}

} // namespace

TEST_CASE("the hover of an element gives styles to the elements after it, and takes them away") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="a"></div><div id="b"></div><div id="c"><p id="d"></p>)"
                              R"(</div><div id="e"></div>)",
                              "div { width: 10px; height: 10px }\n"
                              "#a:hover + #b { width: 20px } #a:hover ~ #c > p { width: 30px }\n"
                              "#a:not(:hover) ~ #e { width: 40px }");
    REQUIRE(screen.ok());
    // Two times: the second one needs the tests that the first restyle
    // noted.
    for (int time = 0; time < 2; ++time) {
        CHECK(same(screen.computed("e", "width"), "40px"));
        (void)screen.move(5.0F, 5.0F);
        CHECK(same(screen.computed("b", "width"), "20px"));
        CHECK(same(screen.computed("d", "width"), "30px"));
        CHECK(same(screen.computed("e", "width"), "10px"));
        (void)screen.move(300.0F, 300.0F);
        CHECK(same(screen.computed("b", "width"), "10px"));
        CHECK(same(screen.computed("d", "width"), "10px"));
    }
}

TEST_CASE("the check of a checkbox gives styles to its label") {
    TestHost host;
    const InputFixture screen(
        host, R"(<input id="box" type="checkbox" required><label id="name">x</label>)",
        "input { display: block; margin: 0 } label { display: block; width: 10px }\n"
        "input:checked + label { width: 20px } input:invalid ~ label { height: 30px }");
    REQUIRE(screen.ok());
    CHECK(same(screen.computed("name", "width"), "10px"));
    CHECK(same(screen.computed("name", "height"), "30px"));
    screen.click(5.0F, 5.0F);
    CHECK(same(screen.computed("name", "width"), "20px"));
    CHECK(same(screen.computed("name", "height"), "0px"));
    screen.click(5.0F, 5.0F);
    CHECK(same(screen.computed("name", "width"), "10px"));
}

TEST_CASE(":focus-visible matches a focus from keys, and a text input also after a click") {
    TestHost host;
    const InputFixture screen(
        host, R"(<button id="a">x</button><button id="b">x</button><input id="c">)",
        "button, input { display: block; margin: 0; padding: 0; border: 0; width: 50px; "
        "height: 20px }\n"
        ":focus-visible { width: 60px } :focus:not(:focus-visible) { height: 30px }");
    REQUIRE(screen.ok());
    navigate(screen, RKUI_NAV_NEXT);
    CHECK(same(screen.computed("a", "width"), "60px"));
    CHECK(same(screen.computed("a", "height"), "20px"));
    // The click moves the focus, and a click is not a key.
    screen.click(5.0F, 30.0F);
    CHECK(same(screen.computed("a", "width"), "50px"));
    CHECK(same(screen.computed("b", "width"), "50px"));
    CHECK(same(screen.computed("b", "height"), "30px"));
    // The next key shows the focus, as in Chrome.
    press_key(screen, RKUI_KEY_LEFT);
    CHECK(same(screen.computed("b", "width"), "60px"));
    CHECK(same(screen.computed("b", "height"), "20px"));
    screen.click(5.0F, 45.0F);
    CHECK(same(matches_of(screen, ":focus"), "c"));
    CHECK(same(screen.computed("c", "width"), "60px"));
    CHECK(same(screen.computed("b", "width"), "50px"));
}

TEST_CASE(":focus-within matches the element with the focus and the elements around it") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="one"><p id="row"><button id="a">x</button></p></div>)"
        R"(<div id="two"><button id="b">x</button></div>)",
        "div { width: 10px } div:focus-within { width: 20px } #one:focus-within ~ #two "
        "{ height: 30px }");
    REQUIRE(screen.ok());
    CHECK(matches_of(screen, ":focus-within").empty());
    navigate(screen, RKUI_NAV_NEXT);
    CHECK(same(matches_of(screen, ":focus-within"), "one row a"));
    CHECK(same(screen.computed("one", "width"), "20px"));
    CHECK(same(screen.computed("two", "width"), "10px"));
    CHECK(same(screen.computed("two", "height"), "30px"));
    navigate(screen, RKUI_NAV_NEXT);
    CHECK(same(matches_of(screen, ":focus-within"), "two b"));
    CHECK(same(screen.computed("one", "width"), "10px"));
    CHECK(same(screen.computed("two", "width"), "20px"));
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    CHECK(matches_of(screen, ":focus-within").empty());
    CHECK(same(screen.computed("two", "width"), "10px"));
}

TEST_CASE("a text input matches :placeholder-shown and :invalid until the player types") {
    TestHost host;
    const InputFixture screen(
        host, R"(<input id="name" placeholder="Name" required><p id="label">x</p>)",
        "input { width: 50px } input:placeholder-shown { width: 60px }\n"
        "input:not(:placeholder-shown) + p { width: 70px } input:invalid + p { height: 80px }\n"
        "input:valid + p { height: 90px }");
    REQUIRE(screen.ok());
    CHECK(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    for (int time = 0; time < 2; ++time) {
        CHECK(same(screen.computed("name", "width"), "60px"));
        CHECK(same(screen.computed("label", "height"), "80px"));
        type_text(screen, "A");
        CHECK(same(matches_of(screen, ":valid"), "name"));
        CHECK(same(screen.computed("name", "width"), "50px"));
        CHECK(same(screen.computed("label", "width"), "70px"));
        CHECK(same(screen.computed("label", "height"), "90px"));
        press_key(screen, RKUI_KEY_BACKSPACE);
    }
    CHECK(same(matches_of(screen, ":invalid"), "name"));
}

TEST_CASE("a text input with data-value matches :placeholder-shown by the text of the host") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<div data-model="m"><input id="name" placeholder="Name")"
                          R"( data-value="name"></div>)",
                          "input { width: 50px } input:placeholder-shown { width: 60px }");
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    std::array<char, 16> name{};
    bind_text(screen.get(), model, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.style("name", "width"), "60px"));
    std::snprintf(name.data(), name.size(), "Ana");
    REQUIRE(screen.update());
    CHECK(same(screen.style("name", "width"), "50px"));
    name[0] = '\0';
    REQUIRE(screen.update());
    CHECK(same(screen.style("name", "width"), "60px"));
}

TEST_CASE("a class or an attribute that the host changes gives styles to other elements") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="a"></div><div id="b"></div><div id="c"><p id="d"></p>)"
                              R"(</div>)",
                              "div, p { width: 10px }\n"
                              ".on + div { width: 20px } [data-open^=y] ~ div p { width: 30px }\n"
                              "div:not(.on, #c) { height: 40px }");
    REQUIRE(screen.ok());
    CHECK(same(screen.computed("a", "height"), "40px"));
    add_class(screen, "a", "on");
    CHECK(same(screen.computed("a", "height"), "0px"));
    CHECK(same(screen.computed("b", "width"), "20px"));
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("a"), "data-open", 9, "yes", 3) ==
          RKUI_OK);
    CHECK(same(screen.computed("d", "width"), "30px"));
    CHECK(rkui_element_remove_class(screen.get(), screen.element("a"), "on", 2) == RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), screen.element("a"), "data-open", 9) ==
          RKUI_OK);
    CHECK(same(screen.computed("b", "width"), "10px"));
    CHECK(same(screen.computed("d", "width"), "10px"));
}

TEST_CASE(":empty follows the text of an element") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{name}}</p><p id="b"></p></div>)",
                          "p { width: 10px } p:empty { width: 20px } p:not(:empty) + p "
                          "{ height: 30px }");
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    std::array<char, 16> name{};
    bind_text(screen.get(), model, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.style("a", "width"), "20px"));
    std::snprintf(name.data(), name.size(), "Ana");
    REQUIRE(screen.update());
    CHECK(same(screen.style("a", "width"), "10px"));
    CHECK(same(screen.style("b", "height"), "30px"));
    name[0] = '\0';
    REQUIRE(screen.update());
    CHECK(same(screen.style("a", "width"), "20px"));
    CHECK(rkui_element_set_text(screen.get(), screen.element("b"), "x", 1) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.style("b", "width"), "10px"));
}

TEST_CASE("the places of the elements follow the items of a list") {
    TestHost host;
    BindingFixture screen(
        host,
        R"(<ul data-model="m"><li data-for="slot in slots" id="{{slot.name}}"></li>)"
        R"(<li id="last"></li></ul>)",
        "li { width: 10px } li:nth-child(odd) { width: 20px } li:last-child { height: 30px }\n"
        "li:nth-last-child(2) { height: 40px } li:only-child { width: 50px }");
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    SlotList slots{.names = {"a", "b"}, .levels = {}};
    bind_list(screen.get(), model, slots);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.style("a", "width"), "20px"));
    CHECK(same(screen.style("b", "width"), "10px"));
    CHECK(same(screen.style("b", "height"), "40px"));
    CHECK(same(screen.style("last", "width"), "20px"));
    slots.names.emplace_back("c");
    REQUIRE(screen.update());
    CHECK(same(screen.style("b", "height"), "0px"));
    CHECK(same(screen.style("c", "height"), "40px"));
    CHECK(same(screen.style("last", "width"), "10px"));
    CHECK(same(screen.style("last", "height"), "30px"));
    slots.names.clear();
    REQUIRE(screen.update());
    CHECK(same(screen.style("last", "width"), "50px"));
}

TEST_CASE("the places of the elements follow the items of a list that move or go away") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<ul id="all" data-model="m"><li data-for="slot in slots")"
                          R"( id="{{slot.name}}"></li></ul>)",
                          "li { width: 10px } li:nth-child(odd) { width: 20px }\n"
                          "li:first-child + li { width: 30px }");
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    SlotList slots{.names = {"a", "b", "c"}, .levels = {}};
    bind_list(screen.get(), model, slots);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const auto widths = [&] {
        return screen.style("a", "width") + " " + screen.style("b", "width") + " " +
               screen.style("c", "width");
    };
    CHECK(same(widths(), "20px 30px 20px"));
    slots.names = {"c", "a", "b"};
    REQUIRE(screen.update());
    CHECK(same(widths(), "30px 20px 20px"));
    slots.names = {"a", "b", "c"};
    slots.names.insert(slots.names.begin(), "d");
    REQUIRE(screen.update());
    CHECK(same(widths(), "30px 20px 10px"));
    slots.names.erase(slots.names.begin());
    REQUIRE(screen.update());
    CHECK(same(widths(), "20px 30px 20px"));
}

TEST_CASE("the focus states stay on their elements when a list before them changes") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<div id="all" data-model="m"><p data-for="slot in slots">x</p>)"
                          R"(<div id="row"><button id="a">x</button></div></div>)",
                          "div { width: 10px } #row:focus-within { width: 20px }\n"
                          "button { width: 30px } button:focus-visible { width: 40px }",
                          rakit::test::Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    SlotList slots{.names = {"a"}, .levels = {}};
    bind_list(screen.get(), model, slots);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_navigate(screen.get(), RKUI_NAV_NEXT, nullptr) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.style("row", "width"), "20px"));
    slots.names.emplace_back("b");
    REQUIRE(screen.update());
    CHECK(same(matches_of(screen.get(), screen.document(), ":focus-within"), "all row a"));
    CHECK(same(screen.style("row", "width"), "20px"));
    CHECK(same(screen.style("a", "width"), "40px"));
}

TEST_CASE("an update with no change allocates nothing, also with selectors that count siblings") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a">x</div><div id="b"></div>)",
                              "div:nth-of-type(2) { width: 10px } div:hover ~ div:empty "
                              "{ width: 20px } div:not(:last-of-type) { width: 30px }");
    REQUIRE(screen.ok());
    CHECK(same(screen.computed("b", "width"), "10px"));
    const std::size_t before = host.allocator.total_allocations();
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(host.allocator.total_allocations() == before);
}

TEST_CASE("a query with no memory for the places of the elements gives out of memory") {
    TestHost host;
    const InputFixture screen(host, R"(<p id="a"></p><p id="b"></p>)", "");
    REQUIRE(screen.ok());
    constexpr std::string_view selector = "p:nth-child(2)";
    rkui_result result = RKUI_ERROR_OUT_OF_MEMORY;
    std::size_t limit = 0;
    for (; limit < 100 && result != RKUI_OK; ++limit) {
        rkui_element found = 0;
        host.allocator.fail_after(limit);
        result = rkui_document_query_selector(screen.get(), screen.document(), selector.data(),
                                              selector.size(), &found);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        CHECK((found != 0) == (result == RKUI_OK));
    }
    CHECK(result == RKUI_OK);
    CHECK(limit > 1);
}

TEST_CASE("the element that gets the focus back after a reload has all focus states") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="row"><button id="a">x</button></div>)",
                              ":focus-within { width: 20px } :focus-visible { width: 40px }");
    REQUIRE(screen.ok());
    navigate(screen, RKUI_NAV_NEXT);
    CHECK(same(screen.computed("a", "width"), "40px"));
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><div id="row"><p></p>)"
                                R"(<button id="a">x</button></div>)");
    CHECK(rkui_file_changed(screen.get(), "menu.html", 9) == RKUI_OK);
    CHECK(same(screen.computed("a", "width"), "40px"));
    CHECK(same(screen.computed("row", "width"), "20px"));
}

TEST_CASE("a submit input does not match :focus-visible after a click") {
    TestHost host;
    const InputFixture screen(host, R"(<input id="a" type="submit">)",
                              "input { display: block; margin: 0; width: 50px; height: 20px }\n"
                              ":focus-visible { width: 60px }");
    REQUIRE(screen.ok());
    screen.click(5.0F, 5.0F);
    CHECK(same(matches_of(screen, ":focus"), "a"));
    CHECK(same(screen.computed("a", "width"), "50px"));
}

TEST_CASE("in a file with no html element, the links before the content are not its siblings") {
    // As in Chrome, which puts the elements of the head that come first into
    // the head. A link after the content stays in the content.
    TestHost host;
    const InputFixture screen(
        host,
        R"(<style id="s"></style> <div id="a"></div><link id="l"><p id="b"></p><style id="t">)"
        R"(</style>)",
        "");
    REQUIRE(screen.ok());
    CHECK(same(matches_of(screen, "div:first-child"), "a"));
    CHECK(matches_of(screen, "link + style + div").empty());
    CHECK(matches_of(screen, "style ~ div").empty());
    CHECK(same(matches_of(screen, "link + style"), "s"));
    CHECK(same(matches_of(screen, "style:last-child"), "s t"));
    CHECK(same(matches_of(screen, ":nth-child(2)"), "s l"));
    CHECK(same(matches_of(screen, "link + p"), "b"));
    CHECK(same(matches_of(screen, "p:nth-last-child(2)"), "b"));
}

TEST_CASE("text before a link starts the content of a file with no html element") {
    TestHost host;
    const InputFixture screen(host, R"(x<link id="l"><p id="b"></p>)", "");
    REQUIRE(screen.ok());
    CHECK(same(matches_of(screen, "link + p"), "b"));
}

TEST_CASE("a typed text does not make a change of another text restyle all with :empty") {
    const auto allocations_of_change = [](std::string_view css) {
        TestHost host;
        BindingFixture screen(host,
                              R"(<div data-model="m"><input id="in"><p id="a">{{name}}</p></div>)",
                              css, rakit::test::Show::boxes);
        CHECK(screen.ok());
        const rkui_model model = screen.model("m");
        std::array<char, 16> name{'a'};
        bind_text(screen.get(), model, "name", name.data());
        CHECK(screen.load());
        CHECK(screen.update());
        CHECK(rkui_set_focus(screen.get(), screen.element("in")) == RKUI_OK);
        CHECK(rkui_text_input(screen.get(), "Ana", 3, nullptr) == RKUI_OK);
        CHECK(screen.update());
        name[0] = 'b';
        CHECK(screen.update());
        const std::size_t before = host.allocator.total_allocations();
        name[0] = 'c';
        CHECK(screen.update());
        return host.allocator.total_allocations() - before;
    };
    CHECK(allocations_of_change("p:empty { color: red }") ==
          allocations_of_change("p:hover { color: red }"));
}

TEST_CASE("a typed text that the host does not keep gives the placeholder back") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<div data-model="m"><input id="name" placeholder="Name")"
                          R"( data-value="name"></div>)",
                          "input { width: 50px } input:placeholder-shown { width: 60px }");
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("m");
    std::array<char, 16> name{};
    rkui_binding binding = binding_of(RKUI_BINDING_STRING, name.data(), RKUI_BINDING_WRITABLE);
    binding.capacity = name.size();
    CHECK(rkui_model_bind(screen.get(), model, "name", 4, &binding) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);
    CHECK(rkui_text_input(screen.get(), "Ana", 3, nullptr) == RKUI_OK);
    CHECK(matches_of(screen.get(), screen.document(), ":placeholder-shown").empty());
    name[0] = '\0';
    REQUIRE(screen.update());
    CHECK(same(matches_of(screen.get(), screen.document(), ":placeholder-shown"), "name"));
    CHECK(same(screen.style("name", "width"), "60px"));
}

TEST_CASE("a check of a checkbox gives the same styles as a load of the checked page") {
    constexpr std::string_view css =
        "input { display: block; margin: 0 } input:checked ~ div { width: 20px; color: red }\n"
        "input:checked + p b { font-size: 30px } input:not(:checked) ~ .last { height: 9px }";
    const auto page = [](std::string_view attribute) {
        return R"(<input id="box" type="checkbox")" + std::string(attribute) +
               R"(><p id="p"><b id="b">x</b></p>text<div id="d"><i id="i">y</i></div>)"
               R"(<div id="last" class="last">z</div>)";
    };
    TestHost host;
    TestHost checked_host;
    const InputFixture screen(host, page(""), css);
    const InputFixture loaded(checked_host, page(" checked"), css);
    REQUIRE(screen.ok());
    REQUIRE(loaded.ok());
    screen.click(5.0F, 5.0F);
    for (const std::string_view each : {"p", "b", "d", "i", "last"}) {
        for (const std::string_view property : {"width", "height", "color", "font-size"}) {
            CHECK(same(screen.computed(each, property), loaded.computed(each, property)));
        }
    }
}

TEST_CASE("a radio button and a file input can be :required, but are not :valid or :invalid") {
    // Chrome knows their state, and the library does not.
    TestHost host;
    const InputFixture screen(
        host, R"(<input id="a" type="radio" required><input id="b" type="file" required>)", "");
    REQUIRE(screen.ok());
    CHECK(same(matches_of(screen, ":required"), "a b"));
    CHECK(matches_of(screen, ":valid").empty());
    CHECK(matches_of(screen, ":invalid").empty());
}
