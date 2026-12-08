// Tests of hot reload through the C API: rkui_file_changed with files from
// memory that the test changes.
#include "binding_fixture.hpp"
#include "browser_boxes.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::bind_text;
using rakit::test::BindingFixture;
using rakit::test::InputFixture;
using rakit::test::messages;
using rakit::test::read_browser_file;
using rakit::test::same;
using rakit::test::Show;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

rkui_result file_changed(const BindingFixture& screen, std::string_view path) {
    return rkui_file_changed(screen.get(), path.data(), path.size());
}

// `text` `count` times.
std::string repeat(std::string_view text, int count) {
    std::string all;
    for (int index = 0; index < count; ++index) {
        all += text;
    }
    return all;
}

// Buttons in a column, with a white background for the focus.
constexpr std::string_view menu_css =
    "button { display: block; width: 100px; height: 40px; border: 0; padding: 0;"
    " background-color: #000 }\n"
    "button:focus { background-color: #fff }";

// Gives menu.html a new body and tells the context, then updates.
rkui_result change_menu(TestHost& host, const InputFixture& screen, std::string_view html) {
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)" + std::string(html));
    const rkui_result result = rkui_file_changed(screen.get(), "menu.html", 9);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    return result;
}

// The element with the focus.
rkui_element focus(const InputFixture& screen) {
    rkui_element element = 7;
    CHECK(rkui_get_focus(screen.get(), &element) == RKUI_OK);
    return element;
}

} // namespace

TEST_CASE("reload: a changed style sheet restyles the document with no new load of the HTML") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(same(screen.style("box", "width"), "10px"));

    host.files.add("screen.css", "#box { width: 20px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "20px"));
    CHECK(host.files.loads("screen.html") == 1);
}

TEST_CASE("reload: a style sheet with an error keeps the old styles and reports the error") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px }\n\xff");
    CHECK(file_changed(screen, "screen.css") == RKUI_ERROR_PARSE);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "10px"));
    CHECK(same(messages(host), "error screen.css:2:1 the file is not valid UTF-8\n"));
}

TEST_CASE("reload: a style sheet that the file interface cannot give keeps the old styles") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.remove("screen.css");
    CHECK(file_changed(screen, "screen.css") == RKUI_ERROR_FILE_READ);
    REQUIRE(screen.update());

    CHECK(same(screen.style("box", "width"), "10px"));
    CHECK(same(messages(host), "error screen.html:1:1 the file interface could not give the "
                               "style sheet 'screen.css'\n"));
}

TEST_CASE("reload: a path that no document uses does nothing") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(file_changed(screen, "other.css") == RKUI_OK);
    CHECK(file_changed(screen, "") == RKUI_OK);

    CHECK(host.files.loads("screen.css") == 1);
    CHECK(same(messages(host), ""));
}

TEST_CASE("reload: the new style sheet gives its warnings with its own path") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px; colour: red }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);

    CHECK(same(messages(host), "warning screen.css:1:21 the property 'colour' is not supported\n"));
}

TEST_CASE("reload: a new style sheet keeps element handles and the changes from code") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", ".big { width: 10px }", Show::boxes);
    REQUIRE(screen.load());
    const rkui_element box = screen.element("box");
    REQUIRE(rkui_element_add_class(screen.get(), box, "big", 3) == RKUI_OK);
    REQUIRE(screen.update());
    REQUIRE(same(screen.style("box", "width"), "10px"));

    host.files.add("screen.css", ".big { width: 30px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    CHECK(rkui_element_get_layout(screen.get(), box, &layout) == RKUI_OK);
    CHECK(layout.border_box.width == 30.0F);
}

TEST_CASE("reload: each document that links the changed style sheet gets new styles") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)", "#box { width: 10px }", Show::boxes);
    host.files.add("other.html", R"(<link rel="stylesheet" href="screen.css"><p id="box"></p>)");
    REQUIRE(screen.load());
    rkui_document other = 0;
    REQUIRE(rkui_document_load(screen.get(), "other.html", 10, &other) == RKUI_OK);
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 20px }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    rkui_element box = 0;
    REQUIRE(rkui_document_find_element_by_id(screen.get(), other, "box", 3, &box) == RKUI_OK);
    std::array<char, 16> width{};
    std::size_t length = 0;
    CHECK(rkui_element_get_computed_style(screen.get(), box, "width", 5, width.data(), width.size(),
                                          &length) == RKUI_OK);
    CHECK(same(std::string(width.data(), length), "20px"));
    CHECK(same(screen.style("box", "width"), "20px"));
}

TEST_CASE("reload: rkui_file_changed checks its arguments") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)");
    CHECK(rkui_file_changed(nullptr, "screen.css", 10) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_file_changed(screen.get(), nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_file_changed(screen.get(), nullptr, 0) == RKUI_OK);
}

TEST_CASE("reload: a changed HTML file gives the document its new tree with the same handle") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_document document = screen.document();

    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">New</p>)");
    CHECK(file_changed(screen, "screen.html") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(screen.document() == document);
    CHECK(same(screen.text("a"), "New"));
    CHECK(host.files.loads("screen.html") == 2);
}

TEST_CASE("reload: element handles of the old tree stop after a changed HTML file") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p><p id="b">B</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element old = screen.element("a");

    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">New</p>)");
    REQUIRE(file_changed(screen, "screen.html") == RKUI_OK);
    REQUIRE(screen.update());

    std::size_t length = 0;
    CHECK(rkui_element_get_text(screen.get(), old, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_element_add_class(screen.get(), old, "x", 1) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(screen.element("a") != old);
}

TEST_CASE("reload: the focus goes to the element with the same id in the new HTML") {
    TestHost host;
    const InputFixture screen(host, R"(<button id="a"></button><button id="b"></button>)",
                              menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(change_menu(
              host, screen,
              R"(<button id="x"></button><button id="y"></button><button id="b"></button>)") ==
          RKUI_OK);

    CHECK(focus(screen) == screen.element("b"));
    CHECK(same(screen.computed("b", "background-color"), "rgb(255, 255, 255)"));
    CHECK(same(screen.computed("y", "background-color"), "rgb(0, 0, 0)"));
}

TEST_CASE("reload: with no element of the same id, the focus goes to the same place in the tree") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div><button id="a"></button><p></p><button id="b"></button></div>)", menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(
        change_menu(host, screen,
                    R"(<div><button id="c"></button>text<p>x</p><button id="d"></button></div>)") ==
        RKUI_OK);

    CHECK(focus(screen) == screen.element("d"));
}

TEST_CASE("reload: an element at the same place with another tag does not get the focus") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div><button id="a"></button><button id="b"></button></div>)", menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(change_menu(host, screen,
                      R"(<div><button id="c"></button><span id="d" tabindex="0">x</span></div>)") ==
          RKUI_OK);

    CHECK(focus(screen) == screen.element("c"));
}

TEST_CASE("reload: with no focus before the reload, no element gets the focus") {
    TestHost host;
    const InputFixture screen(host, R"(<button id="a"></button>)", menu_css);
    REQUIRE(screen.ok());

    CHECK(change_menu(host, screen, R"(<button id="a"></button>)") == RKUI_OK);

    CHECK(focus(screen) == 0);
}

TEST_CASE("reload: an element with the same id that cannot have the focus is not a choice") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div><button id="a"></button><button id="b"></button></div>)", menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(change_menu(host, screen,
                      R"(<div><button id="b" style="display: none"></button>)"
                      R"(<button id="c"></button></div>)") == RKUI_OK);

    CHECK(focus(screen) == screen.element("c"));
    CHECK(same(screen.computed("c", "background-color"), "rgb(255, 255, 255)"));
}

namespace {

constexpr std::string_view list_css = ".list { height: 100px; overflow: auto }\n"
                                      ".row { height: 50px }";

// A list of 20 rows of 50 px in a panel of 100 px.
std::string list_html(std::string_view attributes) {
    std::string html = "<div class=\"list\"" + std::string(attributes) + ">";
    for (int row = 0; row < 20; ++row) {
        html += "<div class=\"row\"></div>";
    }
    return html + "</div>";
}

} // namespace

TEST_CASE("reload: a scrolled panel keeps its scroll position by its id") {
    TestHost host;
    const InputFixture screen(host, "<p></p>" + list_html(R"( id="list")"), list_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_element_set_scroll(screen.get(), screen.element("list"), 0.0F, 300.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(change_menu(host, screen, list_html(R"( id="list")")) == RKUI_OK);

    CHECK(screen.layout("list").scroll_y == 300.0F);
}

TEST_CASE("reload: a scrolled panel with no id keeps its scroll position by its place") {
    TestHost host;
    const InputFixture screen(host, list_html(R"( id="old")"), list_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_element_set_scroll(screen.get(), screen.element("old"), 0.0F, 250.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(change_menu(host, screen, list_html(R"( id="new")") + list_html(R"( id="other")")) ==
          RKUI_OK);

    CHECK(screen.layout("new").scroll_y == 250.0F);
    CHECK(screen.layout("other").scroll_y == 0.0F);
}

namespace {

constexpr std::string_view hover_css =
    "button { display: block; width: 100px; height: 40px; border: 0; padding: 0;"
    " background-color: #000 }\n"
    "button:hover { background-color: #f00 }";

// Counts the calls of a listener.
void count_call(void* user_data, const rkui_event* /*event*/) {
    ++*static_cast<int*>(user_data);
}

} // namespace

TEST_CASE("reload: the element under a pointer that did not move gets :hover") {
    TestHost host;
    const InputFixture screen(host, R"(<button id="a"></button><button id="b"></button>)",
                              hover_css);
    REQUIRE(screen.ok());
    (void)screen.move(50.0F, 60.0F);
    REQUIRE(same(screen.computed("b", "background-color"), "rgb(255, 0, 0)"));

    CHECK(change_menu(host, screen, R"(<button id="c"></button><button id="d"></button>)") ==
          RKUI_OK);

    CHECK(same(screen.computed("d", "background-color"), "rgb(255, 0, 0)"));
    CHECK(same(screen.computed("c", "background-color"), "rgb(0, 0, 0)"));
}

TEST_CASE("reload: listeners go with the old tree") {
    TestHost host;
    const InputFixture screen(host, R"(<button id="a"></button>)", hover_css);
    REQUIRE(screen.ok());
    int calls = 0;
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("a"), RKUI_EVENT_CLICK,
                                      &count_call, &calls, &listener) == RKUI_OK);
    screen.click(50.0F, 20.0F);
    REQUIRE(calls == 1);

    CHECK(change_menu(host, screen, R"(<button id="a"></button>)") == RKUI_OK);
    screen.click(50.0F, 20.0F);

    CHECK(calls == 1);
    CHECK(rkui_listener_remove(screen.get(), listener) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("reload: a press that started before the reload does not click") {
    TestHost host;
    rakit::test::CallRecorder calls;
    const InputFixture screen(host, R"html(<button id="a" data-on-click="play()"></button>)html",
                              hover_css);
    REQUIRE(screen.ok());
    screen.record("play", calls);
    (void)screen.move(50.0F, 20.0F);
    (void)screen.press();

    CHECK(change_menu(host, screen, R"html(<button id="a" data-on-click="play()"></button>)html") ==
          RKUI_OK);
    (void)screen.release();

    CHECK(calls.lines.empty());
    CHECK(same(screen.computed("a", "background-color"), "rgb(255, 0, 0)"));
}

TEST_CASE("reload: the new tree shows the values of the models of the context") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{name}}</p></div>)");
    const rkui_model model = screen.model("m");
    bind_text(screen.get(), model, "name", "Ayu");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css">)"
                                  R"(<div data-model="m"><p id="b">Hi {{name}}</p></div>)");
    CHECK(file_changed(screen, "screen.html") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.text("b"), "Hi Ayu"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("reload: an HTML file with an error keeps the old tree and reports the error") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element old = screen.element("a");

    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css">)"
                                  "\n<p id=\"a\">New\n<div>");
    CHECK(file_changed(screen, "screen.html") == RKUI_ERROR_PARSE);
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "Old"));
    CHECK(screen.element("a") == old);
    CHECK(same(messages(host), "error screen.html:3:1 the element 'div' has no end tag\n"
                               "error screen.html:2:1 the element 'p' has no end tag\n"));
}

TEST_CASE("reload: an HTML file whose style sheet cannot load keeps the old tree") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.html", R"(<link rel="stylesheet" href="gone.css"><p id="a">New</p>)");
    CHECK(file_changed(screen, "screen.html") == RKUI_ERROR_FILE_READ);
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "Old"));
    CHECK(same(messages(host), "error screen.html:1:1 the file interface could not give the "
                               "style sheet 'gone.css'\n"));
}

TEST_CASE("reload: an HTML file that the file interface cannot give keeps the old tree") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.remove("screen.html");
    CHECK(file_changed(screen, "screen.html") == RKUI_ERROR_FILE_READ);
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "Old"));
    CHECK(
        same(messages(host), "error screen.html:0:0 the file interface could not give the file\n"));
}

namespace {

// Tries a reload of the file at `path` with only `allowed` allocations.
// A failed try keeps the old document, and no memory or file of the reload.
// Gives true when the reload worked.
bool try_reload(std::string_view path, std::size_t allowed) {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{name}}</p></div>)",
                          "#a { width: 10px }", Show::boxes);
    bind_text(screen.get(), screen.model("m"), "name", "Ayu");
    const bool loaded = screen.load() && screen.update();
    CHECK(loaded);
    if (!loaded) {
        return true;
    }
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css">)"
                                  R"(<div data-model="m"><p id="a">Hi {{name}}</p></div>)");
    host.files.add("screen.css", "#a { width: 20px }");
    const std::size_t before = host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT);
    host.allocator.fail_after(allowed);

    const rkui_result result = file_changed(screen, path);

    host.allocator.fail_after(SIZE_MAX);
    const bool done = result == RKUI_OK;
    CHECK((done || result == RKUI_ERROR_OUT_OF_MEMORY));
    CHECK(host.files.live_files() == 0);
    CHECK((done || host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == before));
    CHECK(screen.update());
    CHECK(same(screen.text("a"), done && path == "screen.html" ? "Hi Ayu" : "Ayu"));
    // A new HTML file loads its style sheet again too.
    CHECK(same(screen.style("a", "width"), done ? "20px" : "10px"));
    return done;
}

// Gives one more allocation to each try of a reload until it works.
void reload_without_memory(std::string_view path) {
    bool done = false;
    for (std::size_t allowed = 0; allowed < 400 && !done; ++allowed) {
        done = try_reload(path, allowed);
    }
    CHECK(done);
}

} // namespace

TEST_CASE("reload: with no memory, a style sheet reload keeps the old styles") {
    reload_without_memory("screen.css");
}

TEST_CASE("reload: with no memory, an HTML reload keeps the old tree") {
    reload_without_memory("screen.html");
}

namespace {

// Calls rkui_file_changed in a host function that a binding reads.
struct ReloadDuringRead {
    rkui_context* context = nullptr;
    rkui_result result = RKUI_OK;

    static void call(void* user_data, const rkui_call* /*call*/) {
        auto* self = static_cast<ReloadDuringRead*>(user_data);
        self->result = rkui_file_changed(self->context, "screen.html", 11);
    }
};

} // namespace

TEST_CASE("reload: rkui_file_changed gives busy in a host function") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{read()}}</p></div>)");
    (void)screen.model("m");
    ReloadDuringRead reload{.context = screen.get()};
    REQUIRE(rkui_register_function(screen.get(), "read", 4, &ReloadDuringRead::call, &reload) ==
            RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(reload.result == RKUI_ERROR_BUSY);
}

TEST_CASE("reload: a property with a transition animates to its value in the new style sheet") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="box"></div>)",
                          "#box { width: 10px; transition: width 1s linear }", Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    host.files.add("screen.css", "#box { width: 110px; transition: width 1s linear }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(same(screen.style("box", "width"), "10px"));
    REQUIRE(rkui_update(screen.get(), 0.5F) == RKUI_OK);

    CHECK(same(screen.style("box", "width"), "60px"));
}

TEST_CASE("reload: the place in the tree counts elements, not text") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div><button id="a"></button> or <button id="b"></button></div>)", menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(change_menu(host, screen,
                      R"(<div><button id="c"></button><button id="d"></button></div>)") == RKUI_OK);

    CHECK(focus(screen) == screen.element("d"));
}

TEST_CASE("reload: the element that gets the focus shows its focus style with no transition") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div><button id="a"></button><button id="b"></button></div>)",
                              "button { display: block; width: 100px; height: 40px }\n"
                              "button:focus { width: 200px; transition: width 1s linear }");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 2.0F) == RKUI_OK);

    // The id names a p element, which cannot get the focus: the button at
    // the same place gets it.
    CHECK(change_menu(host, screen, R"(<div><p id="b"></p><button id="c"></button></div>)") ==
          RKUI_OK);

    CHECK(focus(screen) == screen.element("c"));
    CHECK(same(screen.computed("c", "width"), "200px"));
}

TEST_CASE("reload: a style sheet with another font gives the text the new font and releases "
          "the old one") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf", read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("fonts/NotoSans-Bold.ttf", read_browser_file("fonts/NotoSans-Bold.ttf"));
    const std::string regular =
        "@font-face { font-family: Noto; src: url(fonts/NotoSans-Regular.ttf) }\n"
        "span { font: 20px Noto; display: inline-block }";
    std::string bold = regular;
    bold.replace(bold.find("Regular"), 7, "Bold");
    BindingFixture screen(host, R"(<div><span id="a">Play the game</span></div>)", regular,
                          Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::string regular_width = screen.style("a", "width");

    host.files.add("screen.css", bold);
    REQUIRE(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());
    const std::string bold_width = screen.style("a", "width");
    host.files.add("screen.css", regular);
    REQUIRE(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(bold_width != regular_width);
    CHECK(same(screen.style("a", "width"), regular_width));
    // The bold font was the only font of the document, so the regular one
    // went and loads again.
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 2);
}

TEST_CASE("reload: an element handle of an unloaded document finds nothing in the next "
          "document of its place") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element old = screen.element("a");
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);

    REQUIRE(screen.load());
    REQUIRE(screen.update());

    std::size_t length = 0;
    CHECK(rkui_element_get_text(screen.get(), old, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
}

namespace {

// Loads the document at `path` in the context of `screen`, and updates.
rkui_document load_and_update(const InputFixture& screen, std::string_view path) {
    rkui_document document = 0;
    CHECK(rkui_document_load(screen.get(), path.data(), path.size(), &document) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    return document;
}

} // namespace

TEST_CASE("reload: an unload after a reload of the focused document gives the next document "
          "of its place no focus") {
    TestHost host;
    host.files.add("many.html", R"(<link rel="stylesheet" href="menu.css">)" +
                                    repeat("<span>x</span>", 50) + R"(<button id="far"></button>)");
    host.files.add("few.html",
                   R"(<link rel="stylesheet" href="menu.css"><button id="a"></button>)");
    const InputFixture screen(host, "<p></p>", menu_css);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    const rkui_document many = load_and_update(screen, "many.html");
    rkui_element far = 0;
    REQUIRE(rkui_document_find_element_by_id(screen.get(), many, "far", 3, &far) == RKUI_OK);
    REQUIRE(rkui_set_focus(screen.get(), far) == RKUI_OK);

    REQUIRE(rkui_file_changed(screen.get(), "many.html", 9) == RKUI_OK);
    REQUIRE(rkui_document_unload(screen.get(), many) == RKUI_OK);
    (void)load_and_update(screen, "few.html");

    CHECK(focus(screen) == 0);
}

TEST_CASE("reload: a focus change from the host after a reload stays") {
    TestHost host;
    const InputFixture screen(host, R"(<button id="a"></button><button id="b"></button>)",
                              menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><button id="a"></button>)"
                                R"(<button id="b" style="display: none"></button>)");
    REQUIRE(rkui_file_changed(screen.get(), "menu.html", 9) == RKUI_OK);

    REQUIRE(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(focus(screen) == 0);
}

namespace {

// A host whose diagnostic callback and file interface call the context
// during a reload, and keep the results.
struct Reentry {
    TestHost* host = nullptr;
    rkui_context* context = nullptr;
    rkui_document document = 0;
    std::vector<rkui_result> results;
    bool armed = false;

    void call() {
        if (!armed) {
            return;
        }
        results.push_back(rkui_file_changed(context, "screen.html", 11));
        results.push_back(rkui_document_unload(context, document));
    }

    static void report(void* user_data, const rkui_diagnostic* /*diagnostic*/) {
        static_cast<Reentry*>(user_data)->call();
    }

    static rkui_result load(void* user_data, const char* path, std::size_t path_length,
                            const void** out_data, std::size_t* out_size) {
        auto* self = static_cast<Reentry*>(user_data);
        self->call();
        const rkui_file_interface files = self->host->files.interface();
        return files.load(files.user_data, path, path_length, out_data, out_size);
    }

    static void release(void* user_data, const void* data, std::size_t size) {
        const rkui_file_interface files = static_cast<Reentry*>(user_data)->host->files.interface();
        files.release(files.user_data, data, size);
    }
};

// Reloads `path` with host callbacks that call the context, and checks that
// each of those calls gets busy.
void reload_with_reentry(std::string_view path) {
    TestHost host;
    Reentry reentry;
    reentry.host = &host;
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">Old</p>)");
    host.files.add("screen.css", "p { width: 10px }");
    rkui_context_desc desc = host.context_desc();
    desc.diagnostics = rkui_diagnostic_callback{.user_data = &reentry, .report = &Reentry::report};
    desc.files.user_data = &reentry;
    desc.files.load = &Reentry::load;
    desc.files.release = &Reentry::release;
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    reentry.context = context;
    REQUIRE(rkui_document_load(context, "screen.html", 11, &reentry.document) == RKUI_OK);
    // A second document of the same files: the reload of the first one must
    // not end the busy state of the call.
    rkui_document second = 0;
    REQUIRE(rkui_document_load(context, "screen.html", 11, &second) == RKUI_OK);
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">New</p>)");
    host.files.add("screen.css", "p { width: 20px; colour: red }");

    reentry.armed = true;
    CHECK(rkui_file_changed(context, path.data(), path.size()) != RKUI_ERROR_BUSY);
    reentry.armed = false;

    CHECK(!reentry.results.empty());
    CHECK(std::ranges::all_of(reentry.results,
                              [](rkui_result result) { return result == RKUI_ERROR_BUSY; }));
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    CHECK(rkui_context_destroy(context) == RKUI_OK);
}

} // namespace

TEST_CASE("reload: the host callbacks during an HTML reload get busy from the context") {
    reload_with_reentry("screen.html");
}

TEST_CASE("reload: the host callbacks during a style sheet reload get busy from the context") {
    reload_with_reentry("screen.css");
}

TEST_CASE("reload: an HTML file that links a style sheet that does not exist yet loads when "
          "the style sheet comes") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css">)"
                                  R"(<link rel="stylesheet" href="new.css"><p id="a">New</p>)");
    REQUIRE(file_changed(screen, "screen.html") == RKUI_ERROR_FILE_READ);

    host.files.add("new.css", "p { width: 30px }");
    CHECK(file_changed(screen, "new.css") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "New"));
}

TEST_CASE("reload: after a failed HTML reload, a fixed style sheet loads the new HTML file") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">New</p>)");
    host.files.add("screen.css", "\xff");
    REQUIRE(file_changed(screen, "screen.html") == RKUI_ERROR_PARSE);

    host.files.add("screen.css", "html { display: none }");
    CHECK(file_changed(screen, "screen.css") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.text("a"), "New"));
}

TEST_CASE("reload: two HTML reloads before an update choose the focus in the last tree") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div><button id="a"></button><button id="b"></button></div>)", menu_css);
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);
    // The first tree has no element that can take the focus before a layout.
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)"
                                R"(<div><p></p><div id="b"></div></div>)");
    REQUIRE(rkui_file_changed(screen.get(), "menu.html", 9) == RKUI_OK);
    std::string buttons;
    for (int button = 0; button < 6; ++button) {
        buttons += "<button id=\"c" + std::to_string(button) + "\"></button>";
    }

    CHECK(change_menu(host, screen, buttons) == RKUI_OK);

    CHECK(focus(screen) == screen.element("c0"));
}

namespace {

// Keeps the element of a host function call in a binding, and what an
// inspect function gives for it during the call.
struct ElementDuringCall {
    rkui_context* context = nullptr;
    rkui_element element = 0;
    rkui_result result = RKUI_OK;

    static void call(void* user_data, const rkui_call* call) {
        auto* self = static_cast<ElementDuringCall*>(user_data);
        self->element = call->element;
        std::size_t length = 0;
        std::uint32_t found = 0;
        self->result = rkui_element_get_attribute(self->context, call->element, "id", 2, nullptr, 0,
                                                  &length, &found);
    }
};

} // namespace

TEST_CASE("reload: a host function in a binding of the new tree gets a handle of the new tree") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="old">{{read()}}</p></div>)");
    (void)screen.model("m");
    ElementDuringCall during{.context = screen.get()};
    REQUIRE(rkui_register_function(screen.get(), "read", 4, &ElementDuringCall::call, &during) ==
            RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    host.files.add("screen.html",
                   R"(<link rel="stylesheet" href="screen.css">)"
                   R"(<div data-model="m"><p>x</p><p id="new">{{read()}}</p></div>)");

    REQUIRE(file_changed(screen, "screen.html") == RKUI_OK);

    // The new tree is not in the document yet during the call.
    CHECK(during.result == RKUI_ERROR_INVALID_HANDLE);
    CHECK(same(screen.attribute_of(during.element, "id"), "new"));
}

TEST_CASE("reload: a failed HTML reload of an unloaded document does not reach the next "
          "document of its place") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Old</p>)");
    REQUIRE(screen.load());
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">)");
    REQUIRE(file_changed(screen, "screen.html") == RKUI_ERROR_PARSE);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    host.files.add("screen.html", R"(<link rel="stylesheet" href="screen.css"><p id="a">New</p>)");
    REQUIRE(screen.load());
    const std::size_t loads = host.files.loads("screen.html");

    CHECK(file_changed(screen, "other.css") == RKUI_OK);

    CHECK(host.files.loads("screen.html") == loads);
}

TEST_CASE("reload: a place whose element handles came round through reloads is not used "
          "again after the unload") {
    TestHost host;
    host.files.add("screen.html", "<p></p>");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document first = 0;
    REQUIRE(rkui_document_load(context.get(), "screen.html", 11, &first) == RKUI_OK);
    // The element generation starts at 1: after 65535 reloads its 16 check
    // bits are those of the first tree again.
    for (int reload = 0; reload < 65535; ++reload) {
        REQUIRE(rkui_file_changed(context.get(), "screen.html", 11) == RKUI_OK);
    }
    REQUIRE(rkui_document_unload(context.get(), first) == RKUI_OK);

    rkui_document second = 0;
    REQUIRE(rkui_document_load(context.get(), "screen.html", 11, &second) == RKUI_OK);

    constexpr rkui_document place_bits = 0xFFFF;
    CHECK((second & place_bits) != (first & place_bits));
}
