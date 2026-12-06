#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

// Records each call of a host function as one line of text, such as
// "start('level 1', 2, true)", and the element of the last call.
struct CallRecorder {
    std::vector<std::string> lines;
    // The number arguments of all calls, in order.
    std::vector<double> numbers;
    rkui_document document = 0;
    rkui_element element = 0;

    static void record(void* user_data, const rkui_call* call) {
        auto* self = static_cast<CallRecorder*>(user_data);
        std::string line(call->name, call->name_length);
        line += '(';
        for (std::uint32_t index = 0; index < call->argument_count; ++index) {
            const rkui_value& value = call->arguments[index];
            if (index != 0) {
                line += ", ";
            }
            if (value.type == RKUI_VALUE_NUMBER) {
                self->numbers.push_back(value.number);
                std::array<char, 32> number{};
                std::snprintf(number.data(), number.size(), "%g", value.number);
                line += number.data();
            } else if (value.type == RKUI_VALUE_STRING) {
                line += '\'';
                line.append(value.string, value.string_length);
                line += '\'';
            } else {
                line += value.boolean != 0 ? "true" : "false";
            }
        }
        line += ')';
        self->lines.push_back(line);
        self->document = call->document;
        self->element = call->element;
    }
};

// A context with one document from "menu.html" and "menu.css", a viewport of
// 800 x 600 px and its first update.
class InputFixture {
  public:
    InputFixture(TestHost& host, std::string_view html, std::string_view css) : context_(host) {
        host.files.add("menu.html",
                       R"(<link rel="stylesheet" href="menu.css">)" + std::string(html));
        host.files.add("menu.css", std::string(css));
        REQUIRE(context_.ok());
        REQUIRE(rkui_document_load(context_.get(), "menu.html", 9, &document_) == RKUI_OK);
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 800.0F;
        viewport.height = 600.0F;
        REQUIRE(rkui_set_viewport(context_.get(), &viewport) == RKUI_OK);
        REQUIRE(rkui_update(context_.get(), 0.0F) == RKUI_OK);
        ok_ = true;
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] rkui_context* get() const noexcept { return context_.get(); }
    [[nodiscard]] rkui_document document() const noexcept { return document_; }

    // Moves the pointer and gives the used flag.
    [[nodiscard]] std::uint32_t move(float x_position, float y_position) const {
        std::uint32_t used = 7;
        CHECK(rkui_pointer_move(get(), x_position, y_position, &used) == RKUI_OK);
        return used;
    }

    // Presses or releases a button and gives the used flag.
    [[nodiscard]] std::uint32_t button(rkui_pointer_button_id which, bool pressed) const {
        std::uint32_t used = 7;
        CHECK(rkui_pointer_button(get(), which, pressed ? 1 : 0, &used) == RKUI_OK);
        return used;
    }
    [[nodiscard]] std::uint32_t press() const { return button(RKUI_POINTER_BUTTON_PRIMARY, true); }
    [[nodiscard]] std::uint32_t release() const {
        return button(RKUI_POINTER_BUTTON_PRIMARY, false);
    }

    // The handle of the element with the id `element_id` in the first
    // document.
    [[nodiscard]] rkui_element element(std::string_view element_id) const {
        rkui_element found = 0;
        CHECK(rkui_document_find_element_by_id(get(), document_, element_id.data(),
                                               element_id.size(), &found) == RKUI_OK);
        return found;
    }

    // Registers `name` with a recorder.
    void record(std::string_view name, CallRecorder& calls) const {
        CHECK(rkui_register_function(get(), name.data(), name.size(), &CallRecorder::record,
                                     &calls) == RKUI_OK);
    }

    // Moves the pointer to a place, then presses and releases the primary
    // button there.
    void click(float x_position, float y_position) const {
        (void)move(x_position, y_position);
        (void)press();
        (void)release();
    }

    // The computed value of `property` of the element with the id
    // `element_id` in `document`, after an update.
    [[nodiscard]] std::string computed_in(rkui_document document, std::string_view element_id,
                                          std::string_view property) const {
        CHECK(rkui_update(get(), 0.0F) == RKUI_OK);
        rkui_element element = 0;
        CHECK(rkui_document_find_element_by_id(get(), document, element_id.data(),
                                               element_id.size(), &element) == RKUI_OK);
        std::array<char, 256> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(get(), element, property.data(), property.size(),
                                              buffer.data(), buffer.size(), &length) == RKUI_OK);
        return {buffer.data(), length <= buffer.size() ? length : 0};
    }

    // The computed value of `property` of the element with the id
    // `element_id` in the first document, after an update.
    [[nodiscard]] std::string computed(std::string_view element_id,
                                       std::string_view property) const {
        return computed_in(document_, element_id, property);
    }

  private:
    TestContext context_;
    rkui_document document_ = 0;
    // True when all setup steps worked.
    bool ok_ = false;
};

} // namespace

TEST_CASE("a pointer move over an element gives it its :hover style at the next update") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px; background-color: #000 }\n"
                              "#play:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");

    CHECK(screen.move(20.0F, 20.0F) == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a pointer move away from an element takes its :hover style away") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px; background-color: #000 }\n"
                              "#play:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(20.0F, 300.0F) == 0);

    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("body gets :hover with its children, but the UI does not use a pointer over body") {
    TestHost host;
    const InputFixture screen(host, R"(<body id="page"><div id="play"></div></body>)",
                              "#play { width: 100px; height: 50px }\n"
                              "body:hover { background-color: #fff }");
    REQUIRE(screen.ok());

    CHECK(screen.move(400.0F, 30.0F) == 0);
    CHECK(screen.computed("page", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("page", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("html gets :hover when the pointer is in the viewport below all boxes, as in a browser") {
    TestHost host;
    const InputFixture screen(host, R"(<html id="root"><div id="play"></div></html>)",
                              "#play { width: 100px; height: 50px }\n"
                              "html:hover { background-color: #fff }");
    REQUIRE(screen.ok());

    CHECK(screen.move(20.0F, 300.0F) == 0);
    CHECK(screen.computed("root", "background-color") == "rgb(255, 255, 255)");

    CHECK(screen.move(20.0F, 700.0F) == 0);
    CHECK(screen.computed("root", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE("pointer move rejects a null context and a position that is not finite") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    std::uint32_t used = 7;
    CHECK(rkui_pointer_move(nullptr, 20.0F, 20.0F, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    used = 7;
    CHECK(rkui_pointer_move(screen.get(), std::numeric_limits<float>::quiet_NaN(), 20.0F, &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_pointer_move(screen.get(), 20.0F, std::numeric_limits<float>::infinity(), &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_pointer_move(screen.get(), -std::numeric_limits<float>::infinity(), 20.0F, &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_pointer_move(screen.get(), 20.0F, 20.0F, nullptr) == RKUI_OK);
}

TEST_CASE("pointer-events: none lets the pointer through an element to the elements under it") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="under"></div>)"
                              R"(<div id="hud"><div id="badge"></div></div>)",
                              "#under { width: 200px; height: 100px }\n"
                              "#hud { pointer-events: none; margin-top: -100px; height: 100px }\n"
                              "#badge { pointer-events: auto; width: 50px; height: 20px }\n"
                              "div:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("hud", "pointer-events") == "none");
    CHECK(screen.computed("badge", "pointer-events") == "auto");

    CHECK(screen.move(100.0F, 50.0F) == 1);
    CHECK(screen.computed("under", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("hud", "background-color") == "rgba(0, 0, 0, 0)");

    CHECK(screen.move(10.0F, 10.0F) == 1);
    CHECK(screen.computed("badge", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("hud", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("under", "background-color") == "rgba(0, 0, 0, 0)");

    CHECK(screen.move(400.0F, 50.0F) == 0);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("pointer-events inherits, and an element with none is not used") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="hud"><div id="label"></div></div>)",
                              "#hud { pointer-events: none }\n"
                              "#label { width: 50px; height: 20px }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("label", "pointer-events") == "none");
    CHECK(screen.move(10.0F, 10.0F) == 0);
}

TEST_CASE("the pointer goes through the body of the top document to a document under it") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    host.files.add("hud.html", R"(<link rel="stylesheet" href="hud.css">)"
                               R"(<body id="hud"><div id="score"></div></body>)");
    host.files.add("hud.css", "body { margin: 0; height: 600px }\n"
                              "#score { margin-left: 700px; width: 100px; height: 20px }\n"
                              "body:hover, #score:hover { background-color: #fff }");
    rkui_document hud = 0;
    REQUIRE(rkui_document_load(screen.get(), "hud.html", 8, &hud) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed_in(hud, "hud", "background-color") == "rgba(0, 0, 0, 0)");

    CHECK(screen.move(750.0F, 10.0F) == 1);
    CHECK(screen.computed_in(hud, "score", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");

    CHECK(screen.move(400.0F, 300.0F) == 0);
    CHECK(screen.computed_in(hud, "hud", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed_in(hud, "score", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE("pointer leave takes :hover away and tells if the pointer was over the UI") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    std::uint32_t used = 7;

    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);

    CHECK(used == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);
    CHECK(used == 0);
    CHECK(rkui_pointer_leave(nullptr, &used) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("a press gives :active to the element and its parents until the release") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="menu"><div id="play"></div></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:active { background-color: #fff }\n"
                              "#menu:active { color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");

    CHECK(screen.press() == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("menu", "color") == "rgb(255, 255, 255)");

    CHECK(screen.release() == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed("menu", "color") == "rgb(0, 0, 0)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("the pressed element keeps :active while the pointer moves away, and :hover follows") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div><div id="quit"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:active { background-color: #fff }\n"
                              "div:hover { color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);

    CHECK(screen.move(20.0F, 70.0F) == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("play", "color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("quit", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed("quit", "color") == "rgb(255, 255, 255)");
}

TEST_CASE("events stay used while a press that started on an element is held") {
    TestHost host;
    const InputFixture screen(host, R"(<body><div id="play"></div></body>)",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(screen.move(400.0F, 30.0F) == 0);
    CHECK(screen.press() == 0);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.release() == 1);

    CHECK(screen.press() == 1);
    CHECK(screen.move(400.0F, 30.0F) == 1);
    CHECK(screen.release() == 1);
    CHECK(screen.move(400.0F, 31.0F) == 0);
    CHECK(screen.release() == 0);
}

TEST_CASE("pointer button rejects a null context, an unknown button and a pressed value over 1") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    std::uint32_t used = 7;
    CHECK(rkui_pointer_button(nullptr, RKUI_POINTER_BUTTON_PRIMARY, 1, &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    used = 7;
    CHECK(rkui_pointer_button(screen.get(), 3, 1, &used) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(used == 0);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 2, &used) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_MIDDLE, 1, nullptr) == RKUI_OK);
}

TEST_CASE("an unload during a press keeps the release used, and a new document in its place stays "
          "clean") {
    TestHost host;
    const InputFixture screen(host, R"(<div></div><div></div><div></div><div id="last"></div>)",
                              "div { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    host.files.add("small.html", R"(<link rel="stylesheet" href="small.css"><div id="one"></div>)");
    host.files.add("small.css", "div { width: 800px; height: 600px }\n"
                                "div:active, div:hover { background-color: #fff }");
    CHECK(screen.move(20.0F, 170.0F) == 1);
    CHECK(screen.press() == 1);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    rkui_document small = 0;
    REQUIRE(rkui_document_load(screen.get(), "small.html", 10, &small) == RKUI_OK);

    CHECK(screen.release() == 1);

    CHECK(screen.computed_in(small, "one", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE(
    "a press after an unload, with no move, does not touch a new document in the same place") {
    TestHost host;
    const InputFixture screen(host, R"(<div></div><div></div><div></div><div id="last"></div>)",
                              "div { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    host.files.add("small.html", R"(<link rel="stylesheet" href="small.css"><div id="one"></div>)");
    host.files.add("small.css", "div { width: 800px; height: 600px }\n"
                                "div:active { background-color: #fff }");
    CHECK(screen.move(20.0F, 170.0F) == 1);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    rkui_document small = 0;
    REQUIRE(rkui_document_load(screen.get(), "small.html", 10, &small) == RKUI_OK);

    CHECK(screen.press() == 0);

    CHECK(screen.computed_in(small, "one", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE(":hover and :active count as a class in the specificity of a selector") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play" class="item"></div>)",
                              "div:hover, div:active { background-color: #fff }\n"
                              ".item { width: 100px; height: 50px; background-color: #000 }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.move(20.0F, 300.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 300.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("pseudo-class names do not depend on ASCII case") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:HoVeR { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("the secondary and middle buttons also give :active, and each release takes it away") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:active { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);

    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, true) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, false) == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, false) == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE("a press of a second button moves :active to the element under the pointer") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div><div id="quit"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:active { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.move(20.0F, 70.0F) == 1);

    CHECK(screen.press() == 1);

    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed("quit", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("a second press of a button that is held already changes nothing") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div><div id="quit"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:active { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 70.0F) == 1);

    CHECK(screen.press() == 1);

    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.computed("quit", "background-color") == "rgba(0, 0, 0, 0)");
}

TEST_CASE("a click calls the registered function of data-on-click with its arguments") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<div id="play" data-on-click="start_game('level 1', 2, -0.5e1, true, false)"></div>)html",
        "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start_game", calls);

    screen.click(20.0F, 20.0F);

    CHECK(calls.lines == std::vector<std::string>{"start_game('level 1', 2, -5, true, false)"});
    CHECK(calls.document == screen.document());
    CHECK(calls.element == screen.element("play"));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("an unknown function name in data-on-click gives an error at its attribute on click") {
    TestHost host;
    const InputFixture screen(host, "<div id=\"play\"\n     data-on-click=\"strat()\"></div>",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("start", calls);
    CHECK(host.diagnostics.text().empty());

    screen.click(20.0F, 20.0F);

    CHECK(calls.lines.empty());
    CHECK(host.diagnostics.text() ==
          "error menu.html:2:21 the function 'strat' is not registered\n");
}

TEST_CASE("a click goes to the nearest element that holds the press and the release elements") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div id="menu" data-on-click="menu()">
                                       <div id="play" data-on-click="play()"></div>
                                       <div id="quit" data-on-click="quit()"></div>
                                     </div>)html",
                              "#play, #quit { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    for (const std::string_view name : {"menu", "play", "quit"}) {
        screen.record(name, calls);
    }

    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 70.0F) == 1);
    CHECK(screen.release() == 1);
    screen.click(20.0F, 70.0F);

    CHECK((calls.lines == std::vector<std::string>{"menu()", "quit()"}));
    CHECK(calls.element == screen.element("quit"));
}

TEST_CASE("a click on a child calls the data-on-click function of its nearest parent with one") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div data-on-click="outer()">
                                       <button id="play" data-on-click="play(1)">
                                         <span id="label">Play</span></button></div>)html",
                              "#play { display: block; width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("play", calls);
    screen.record("outer", calls);

    screen.click(20.0F, 20.0F);

    CHECK(calls.lines == std::vector<std::string>{"play(1)"});
    CHECK(calls.element == screen.element("play"));
}

TEST_CASE("only the primary button clicks, and a release outside the document does not click") {
    TestHost host;
    const InputFixture screen(host, R"html(<div id="play" data-on-click="play()"></div>)html",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("play", calls);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, false) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, true) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, false) == 1);

    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 300.0F) == 1);
    CHECK(screen.release() == 1);

    CHECK(calls.lines.empty());
}

TEST_CASE("a click in a disabled button calls no function, but the UI still uses it") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div id="menu" data-on-click="menu()">
                                       <button id="load" disabled data-on-click="load()">
                                         <span>Load</span></button></div>)html",
                              "#load { display: block; width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("menu", calls);
    screen.record("load", calls);

    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.release() == 1);

    CHECK(calls.lines.empty());
}

TEST_CASE("a press in a disabled button and a release outside it click their common parent") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div id="menu" data-on-click="menu()">
                                       <button id="load" disabled>Load</button>
                                       <div id="quit"></div></div>)html",
                              "#load, #quit { display: block; width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("menu", calls);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 70.0F) == 1);
    CHECK(screen.release() == 1);
    CHECK(calls.lines == std::vector<std::string>{"menu()"});
}

TEST_CASE("a data-on-click value that is not a valid call gives a warning at load and no call") {
    TestHost host;
    const InputFixture screen(host,
                              "<div id=\"a\" data-on-click=\"\"></div>\n"
                              "<div data-on-click=\"1go()\"></div>\n"
                              "<div data-on-click=\"go\"></div>\n"
                              "<div data-on-click=\"go(1 2)\"></div>\n"
                              "<div data-on-click=\"go(x)\"></div>\n"
                              "<div data-on-click=\"go(1px)\"></div>\n"
                              "<div data-on-click=\"go(1e)\"></div>\n"
                              "<div data-on-click=\"go('a)\"></div>\n"
                              "<div data-on-click=\"go('it\\'s')\"></div>\n"
                              "<div data-on-click=\"go(); stop()\"></div>\n"
                              "<div data-on-click=\"go(1,)\"></div>\n"
                              "<div data-on-click=\"go(-)\"></div>\n"
                              "<div data-on-click=\"go(truex)\"></div>\n"
                              "<div data-on-click=\" $go_1 ( 'a b' , .5 , +2E-1 ) \"></div>",
                              "div { width: 100px; height: 10px }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:67 the data-on-click value is not valid: expected a function "
          "name, such as start(1)\n"
          "warning menu.html:2:21 the data-on-click value is not valid: expected a function "
          "name, such as start(1)\n"
          "warning menu.html:3:23 the data-on-click value is not valid: expected '(' after the "
          "function name\n"
          "warning menu.html:4:26 the data-on-click value is not valid: expected ',' or ')' "
          "after an argument\n"
          "warning menu.html:5:24 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n"
          "warning menu.html:6:25 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n"
          "warning menu.html:7:26 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n"
          "warning menu.html:8:24 the data-on-click value is not valid: the text has no end "
          "quote\n"
          "warning menu.html:9:27 the data-on-click value is not valid: a text cannot have a "
          "backslash: use the other quote for a quote in the text\n"
          "warning menu.html:10:25 the data-on-click value is not valid: expected nothing "
          "after ')'\n"
          "warning menu.html:11:26 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n"
          "warning menu.html:12:25 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n"
          "warning menu.html:13:24 the data-on-click value is not valid: expected a number, a "
          "text in quotes, true or false\n");
    CallRecorder calls;
    screen.record("go", calls);
    screen.record("$go_1", calls);
    for (int row = 0; row < 14; ++row) {
        screen.click(20.0F, 5.0F + (10.0F * static_cast<float>(row)));
    }
    CHECK(calls.lines == std::vector<std::string>{"$go_1('a b', 0.5, 0.2)"});
}

TEST_CASE("registering a name again replaces its function, and a null function removes it") {
    TestHost host;
    const InputFixture screen(host, R"html(<div id="play" data-on-click="play(7)"></div>)html",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder first;
    CallRecorder second;
    CallRecorder other;
    screen.record("play", first);
    screen.record("quit", other);
    screen.record("play", second);

    screen.click(20.0F, 20.0F);
    CHECK(first.lines.empty());
    CHECK(second.lines == std::vector<std::string>{"play(7)"});

    CHECK(rkui_register_function(screen.get(), "play", 4, nullptr, nullptr) == RKUI_OK);
    CHECK(rkui_register_function(screen.get(), "none", 4, nullptr, nullptr) == RKUI_OK);
    screen.click(20.0F, 20.0F);
    CHECK(second.lines.size() == 1);
    CHECK(host.diagnostics.text() ==
          "error menu.html:1:70 the function 'play' is not registered\n");
    CHECK(other.lines.empty());
}

TEST_CASE("register function rejects a null context, a null name and an empty name") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    CallRecorder calls;
    CHECK(rkui_register_function(nullptr, "go", 2, &CallRecorder::record, &calls) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_register_function(context.get(), nullptr, 2, &CallRecorder::record, &calls) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_register_function(context.get(), "go", 0, &CallRecorder::record, &calls) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("register function gives out of memory when the host has no memory, and keeps no name") {
    TestHost host;
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        CallRecorder calls;
        host.allocator.fail_after(0);
        CHECK(rkui_register_function(context.get(), "go", 2, &CallRecorder::record, &calls) ==
              RKUI_ERROR_OUT_OF_MEMORY);
        host.allocator.fail_after(1);
        CHECK(rkui_register_function(context.get(), "go", 2, &CallRecorder::record, &calls) ==
              RKUI_ERROR_OUT_OF_MEMORY);
        host.allocator.fail_after(1000);
        CHECK(rkui_register_function(context.get(), "go", 2, &CallRecorder::record, &calls) ==
              RKUI_OK);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
}

namespace {

// A host function that unloads the document of its call, then reads the
// call.
struct Unloader {
    rkui_context* context = nullptr;
    rkui_result result = RKUI_ERROR_INVALID_ARGUMENT;
    std::string text;

    static void run(void* user_data, const rkui_call* call) {
        auto* self = static_cast<Unloader*>(user_data);
        self->result = rkui_document_unload(self->context, call->document);
        self->text.assign(call->name, call->name_length);
        self->text.append(call->arguments[0].string, call->arguments[0].string_length);
    }
};

} // namespace

TEST_CASE("a host function can unload the document of its call, and the call stays valid") {
    TestHost host;
    {
        const InputFixture screen(host,
                                  R"html(<div id="quit" data-on-click="quit('now')"></div>)html",
                                  "#quit { width: 100px; height: 50px }");
        REQUIRE(screen.ok());
        Unloader unloader;
        unloader.context = screen.get();
        CHECK(rkui_register_function(screen.get(), "quit", 4, &Unloader::run, &unloader) ==
              RKUI_OK);
        CHECK(screen.move(20.0F, 20.0F) == 1);
        CHECK(screen.press() == 1);

        CHECK(screen.release() == 1);

        CHECK(unloader.result == RKUI_OK);
        CHECK(unloader.text == "quitnow");
        rkui_element element = 0;
        CHECK(rkui_document_find_element_by_id(screen.get(), screen.document(), "quit", 4,
                                               &element) == RKUI_ERROR_INVALID_HANDLE);
        CHECK(screen.move(20.0F, 20.0F) == 0);
        CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("a press of another button while the primary button is held stops the click") {
    TestHost host;
    const InputFixture screen(host, R"html(<div id="play" data-on-click="play()"></div>)html",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("play", calls);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, false) == 1);
    CHECK(screen.release() == 1);
    CHECK(calls.lines.empty());

    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.release() == 1);
    CHECK(calls.lines == std::vector<std::string>{"play()"});
}

TEST_CASE("a point on the right or bottom edge of a box is outside it") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(99.5F, 49.5F) == 1);
    CHECK(screen.move(100.0F, 20.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.move(20.0F, 50.0F) == 0);
    CHECK(screen.move(0.0F, 0.0F) == 1);
}

TEST_CASE(":disabled matches a button with the disabled attribute") {
    TestHost host;
    const InputFixture screen(
        host, R"html(<button id="load" disabled></button><button id="play"></button>)html",
        "button { background-color: #000 }\n"
        "button:disabled { background-color: #888 }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("load", "background-color") == "rgb(136, 136, 136)");
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE(
    ":enabled matches a button with no disabled attribute, so a hover can skip a disabled one") {
    TestHost host;
    const InputFixture screen(
        host, R"html(<button id="load" disabled></button><button id="play"></button>)html",
        "button { display: block; width: 100px; height: 50px }\n"
        "button:enabled:hover { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("load", "background-color") == "rgba(239, 239, 239, 0.3)");
    CHECK(screen.move(20.0F, 70.0F) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a button with no author style gets the default button style of a browser") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<div style="font-family: Menu; line-height: 3; color: #f00; font-style: italic;
                                                   font-weight: bold; letter-spacing: 2px;
                                                   text-shadow: 1px 1px #000; text-align: right">
                                       <button id="play"></button>
                                       <button id="load" disabled></button></div>)html",
        "");
    REQUIRE(screen.ok());
    const std::vector<std::pair<std::string_view, std::string_view>> play = {
        {"display", "inline-block"},
        {"padding-top", "1px"},
        {"padding-right", "6px"},
        {"padding-bottom", "1px"},
        {"padding-left", "6px"},
        {"border-top-width", "2px"},
        {"border-left-style", "outset"},
        {"border-bottom-color", "rgb(0, 0, 0)"},
        {"background-color", "rgb(239, 239, 239)"},
        {"color", "rgb(0, 0, 0)"},
        {"font-family", "Menu"},
        {"font-size", "13.3333px"},
        {"font-weight", "400"},
        {"font-style", "normal"},
        {"letter-spacing", "normal"},
        {"text-shadow", "none"},
        {"line-height", "normal"},
        {"text-align", "center"},
        {"box-sizing", "border-box"},
    };
    for (const auto& [property, value] : play) {
        CHECK(screen.computed("play", property) == value);
    }
    CHECK(screen.computed("load", "color") == "rgba(16, 16, 16, 0.3)");
    CHECK(screen.computed("load", "background-color") == "rgba(239, 239, 239, 0.3)");
    CHECK(screen.computed("load", "border-right-color") == "rgba(118, 118, 118, 0.3)");
}

namespace {

// Loads "hud.html" over the first document of `screen`: a 100 x 50 px
// element at (0, 100) with the id "score", data-on-click="score()", and
// :active and :hover styles. Gives the document.
rkui_document load_hud(TestHost& host, const InputFixture& screen) {
    host.files.add("hud.html", R"html(<link rel="stylesheet" href="hud.css">
                                      <div id="score" data-on-click="score()"></div>)html");
    host.files.add("hud.css", "#score { margin-top: 100px; width: 100px; height: 50px }\n"
                              "#score:active { background-color: #fff }");
    rkui_document hud = 0;
    CHECK(rkui_document_load(screen.get(), "hud.html", 8, &hud) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    return hud;
}

} // namespace

TEST_CASE("a press in another document takes :active from the element of the first press") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:active { background-color: #fff }");
    REQUIRE(screen.ok());
    const rkui_document hud = load_hud(host, screen);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.move(20.0F, 120.0F) == 1);

    CHECK(screen.press() == 1);

    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed_in(hud, "score", "background-color") == "rgb(255, 255, 255)");
}

TEST_CASE("a press and a release in two documents do not click") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div id="menu" data-on-click="menu()"><div></div><div></div>
                                     <div></div><div></div><div id="play"></div></div>)html",
                              "#menu div { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    load_hud(host, screen);
    CallRecorder calls;
    screen.record("menu", calls);
    screen.record("score", calls);
    CHECK(screen.move(20.0F, 220.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(20.0F, 120.0F) == 1);
    CHECK(screen.release() == 1);
    CHECK(calls.lines.empty());
}

TEST_CASE("events stay used while any press that started on an element is held") {
    TestHost host;
    const InputFixture screen(host, R"(<body><div id="play"></div></body>)",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.move(400.0F, 30.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(400.0F, 31.0F) == 1);
}

TEST_CASE("removing a name that has no function changes nothing") {
    TestHost host;
    const InputFixture screen(host, R"html(<div id="play" data-on-click="play()"></div>)html",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(rkui_register_function(screen.get(), "play", 4, nullptr, nullptr) == RKUI_OK);
    screen.click(20.0F, 20.0F);
    CHECK(host.diagnostics.text() ==
          "error menu.html:1:70 the function 'play' is not registered\n");
}

TEST_CASE("a press in a document that is then unloaded does not click in a new document") {
    TestHost host;
    const InputFixture screen(host, "<div></div><div></div><div></div><div id=\"last\"></div>",
                              "div { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    host.files.add("small.html", R"html(<link rel="stylesheet" href="small.css">
                                        <div id="one" data-on-click="one()">
                                          <div data-on-click="two()"></div></div>)html");
    host.files.add("small.css", "div { width: 800px; height: 300px }");
    CallRecorder calls;
    screen.record("one", calls);
    screen.record("two", calls);
    CHECK(screen.move(20.0F, 170.0F) == 1);
    CHECK(screen.press() == 1);
    REQUIRE(rkui_document_unload(screen.get(), screen.document()) == RKUI_OK);
    rkui_document small = 0;
    REQUIRE(rkui_document_load(screen.get(), "small.html", 10, &small) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(screen.move(20.0F, 170.0F) == 1);

    CHECK(screen.release() == 1);

    CHECK(calls.lines.empty());
}

namespace {

// A host function that clicks again inside its call, once, and unloads the
// document of the call in the inner call. The outer call then reads its
// arguments.
struct NestedClicker {
    const InputFixture* screen = nullptr;
    int depth = 0;
    std::string text;

    static void run(void* user_data, const rkui_call* call) {
        auto* self = static_cast<NestedClicker*>(user_data);
        ++self->depth;
        if (self->depth == 1) {
            self->screen->click(20.0F, 20.0F);
        } else {
            CHECK(rkui_document_unload(self->screen->get(), call->document) == RKUI_OK);
        }
        self->text.append(call->arguments[0].string, call->arguments[0].string_length);
    }
};

} // namespace

TEST_CASE("an unload in a nested call keeps the document until the outer call returns") {
    TestHost host;
    {
        const InputFixture screen(host, R"html(<div id="go" data-on-click="go('x')"></div>)html",
                                  "#go { width: 100px; height: 50px }");
        REQUIRE(screen.ok());
        NestedClicker clicker;
        clicker.screen = &screen;
        CHECK(rkui_register_function(screen.get(), "go", 2, &NestedClicker::run, &clicker) ==
              RKUI_OK);

        screen.click(20.0F, 20.0F);

        CHECK(clicker.depth == 2);
        CHECK(clicker.text == "xx");
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_DOCUMENT) == 0);
    }
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("a data-on-click warning is at the start of a value with a character reference") {
    TestHost host;
    const InputFixture screen(host, R"html(<div data-on-click="go(&quot;a)"></div>)html",
                              "div { width: 100px; height: 10px }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text() == "warning menu.html:1:60 the data-on-click value is not "
                                     "valid: the text has no end quote\n");
}

TEST_CASE(
    ":enabled and :disabled match only buttons, and a disabled attribute elsewhere does nothing") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<div id="box" disabled data-on-click="go()"></div>
                                     <span id="label"></span>)html",
                              "#box { width: 100px; height: 50px }\n"
                              ":enabled { color: #fff }\n"
                              ":disabled { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "color") == "rgb(0, 0, 0)");
    CHECK(screen.computed("box", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.computed("label", "color") == "rgb(0, 0, 0)");
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    CHECK(calls.lines == std::vector<std::string>{"go()"});
}

TEST_CASE("a number argument is the nearest double to its decimal text, as in JavaScript") {
    TestHost host;
    const InputFixture screen(
        host,
        R"html(<div id="go" data-on-click="go(0.07, 0.33, 19.99, 0.000001, 1e-7, 1.23456789,
                 123456789012345, 9007199254740993, 1.7976931348623157e308,
                 2.2250738585072014e-308, 5e-324, 1e400, 1e-400, 0.30000000000000004,
                 -0.1, 000.5, 1e+3, 12345678901234567890)"></div>)html",
        "#go { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    const std::vector<double> expected = {
        0.07,
        0.33,
        19.99,
        0.000001,
        1e-7,
        1.23456789,
        123456789012345.0,
        9007199254740992.0,
        1.7976931348623157e308,
        2.2250738585072014e-308,
        5e-324,
        std::numeric_limits<double>::infinity(),
        0.0,
        0.30000000000000004,
        -0.1,
        0.5,
        1000.0,
        12345678901234567890.0,
    };
    REQUIRE(calls.numbers.size() == expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (calls.numbers[index] != expected[index]) {
            std::printf("argument %zu: %.17g, expected %.17g\n", index, calls.numbers[index],
                        expected[index]);
        }
        CHECK(calls.numbers[index] == expected[index]);
    }
}

TEST_CASE("after pointer leave, a press and a release with no move give no :active and no click") {
    TestHost host;
    const InputFixture screen(host, R"html(<div id="play" data-on-click="play()"></div>)html",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:active { background-color: #fff }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("play", calls);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    std::uint32_t used = 7;
    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);

    CHECK(screen.press() == 0);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
    CHECK(screen.release() == 0);
    CHECK(calls.lines.empty());

    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);
    CHECK(screen.release() == 1);
    CHECK(calls.lines.empty());
}

TEST_CASE("a number with more than 800 digits still rounds by its last digits") {
    TestHost host;
    // Halfway between two doubles, then a 1 after the first 800 digits:
    // it rounds up. With no 1, it rounds to the even double.
    const std::string zeros(800, '0');
    const std::string html = R"x(<div id="go" data-on-click="go(9007199254740993.)x" + zeros +
                             "1, 9007199254740993." + zeros + R"x(, 9007199254740995)"></div>)x";
    const InputFixture screen(host, html, "#go { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    CHECK((calls.numbers ==
           std::vector<double>{9007199254740994.0, 9007199254740992.0, 9007199254740996.0}));
}

TEST_CASE("a number that rounds up to a power of two, or has a huge exponent, is exact") {
    TestHost host;
    const std::string zeros(810, '0');
    const std::string html =
        "<div id=\"go\" data-on-click=\"go(1.99999999999999999999, "
        "0.99999999999999999999, 1e99999999999999999999, "
        "1e-99999999999999999999, 1e-325, 1e-331, 2.4703282292062328e-324, 0." +
        zeros + "15e811)\"></div>";
    const InputFixture screen(host, html, "#go { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    CHECK((calls.numbers == std::vector<double>{2.0, 1.0, std::numeric_limits<double>::infinity(),
                                                0.0, 0.0, 0.0, 5e-324, 1.5}));
}

TEST_CASE("a number with more than 800 digits before the point keeps its size") {
    TestHost host;
    const std::string html = R"x(<div id="go" data-on-click="go(1)x" + std::string(900, '0') +
                             "e-850, 1" + std::string(850, '0') + "." + std::string(10, '0') +
                             R"x(1e-800)"></div>)x";
    const InputFixture screen(host, html, "#go { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    CHECK((calls.numbers == std::vector<double>{1e50, 1e50}));
}

TEST_CASE("pointer leave tells that the UI used the pointer while a press on it is held") {
    TestHost host;
    const InputFixture screen(host, R"(<body><div id="play"></div></body>)",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.press() == 1);
    CHECK(screen.move(400.0F, 30.0F) == 1);
    std::uint32_t used = 7;
    CHECK(rkui_pointer_leave(screen.get(), &used) == RKUI_OK);
    CHECK(used == 1);
}

namespace {

// Loads a document with data-on-click and a :hover rule, moves the pointer
// and clicks, with no memory after `limit` allocations. Gives true when all
// steps worked.
bool click_with_memory_limit(std::size_t limit) {
    TestHost host;
    host.files.add("menu.html", R"html(<link rel="stylesheet" href="menu.css">
                                       <div id="play" data-on-click="go('a', 1, true)"></div>
                                       <div data-on-click="go(2)"></div>)html");
    host.files.add("menu.css", "div { width: 100px; height: 50px }\n"
                               "#play:hover { background-color: #fff }");
    bool done = false;
    {
        const TestContext context(host);
        CHECK(context.ok());
        CallRecorder calls;
        CHECK(rkui_register_function(context.get(), "go", 2, &CallRecorder::record, &calls) ==
              RKUI_OK);
        host.allocator.fail_after(limit);
        rkui_document document = 0;
        const rkui_result loaded = rkui_document_load(context.get(), "menu.html", 9, &document);
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 800.0F;
        viewport.height = 600.0F;
        CHECK(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
        const rkui_result first = rkui_update(context.get(), 0.0F);
        CHECK(rkui_pointer_move(context.get(), 20.0F, 20.0F, nullptr) == RKUI_OK);
        const rkui_result second = rkui_update(context.get(), 0.0F);
        for (const rkui_result result : {loaded, first, second}) {
            CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        }
        done = loaded == RKUI_OK && first == RKUI_OK && second == RKUI_OK;
        if (done) {
            CHECK(rkui_pointer_button(context.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) ==
                  RKUI_OK);
            CHECK(rkui_pointer_button(context.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) ==
                  RKUI_OK);
            CHECK(calls.lines == std::vector<std::string>{"go('a', 1, true)"});
        }
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    return done;
}

} // namespace

TEST_CASE(
    "out of memory in a load with data-on-click or in a restyle after a hover leaks nothing") {
    std::size_t limit = 0;
    while (limit < 1000 && !click_with_memory_limit(limit)) {
        ++limit;
    }
    CHECK(limit < 1000);
}

TEST_CASE("a :hover or :active rule gives its var() warning at load, once") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div><div></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:hover { color: var(--hover-color) }\n"
                              "div { background-color: var(--panel) }");
    REQUIRE(screen.ok());
    // The plain rule warns in the first cascade, the :hover rule in the
    // second one with all states.
    const std::string expected =
        "warning menu.css:3:25 the variable '--panel' in the value of 'background-color' has no "
        "value\n"
        "warning menu.css:2:20 the variable '--hover-color' in the value of 'color' has no "
        "value\n";
    CHECK(host.diagnostics.text() == expected);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    CHECK(screen.computed("play", "color") == "rgb(0, 0, 0)");
    CHECK(host.diagnostics.text() == expected);
}

TEST_CASE("data-on-click on body or html gives a warning at load and calls nothing") {
    TestHost host;
    const InputFixture screen(host,
                              R"html(<html data-on-click="close()"><body data-on-click="close()">
                                     <div id="play"></div></body></html>)html",
                              "#play { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:61 data-on-click on html or body has no effect: the UI does not "
          "use the pointer there, so put it on an element that covers the screen\n"
          "warning menu.html:1:91 data-on-click on html or body has no effect: the UI does not "
          "use the pointer there, so put it on an element that covers the screen\n");
    CallRecorder calls;
    screen.record("close", calls);
    screen.click(400.0F, 30.0F);
    screen.click(20.0F, 20.0F);
    CHECK(calls.lines.empty());
}

TEST_CASE("an :active rule alone also gives its var() warning at load") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:active { color: var(--pressed) }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text() ==
          "warning menu.css:2:21 the variable '--pressed' in the value of 'color' has no value\n");
}

TEST_CASE("a :hover rule that an :active rule overrides still gives its var() warning at load") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:hover { color: var(--hover) }\n"
                              "div:active { color: var(--pressed) }");
    REQUIRE(screen.ok());
    const std::string text = host.diagnostics.text();
    CHECK(text.contains("'--hover' in the value of 'color' has no value"));
    CHECK(text.contains("'--pressed' in the value of 'color' has no value"));
}

TEST_CASE("a number with a very long run of zeros and a large exponent keeps its size") {
    TestHost host;
    const std::string html = R"x(<div id="go" data-on-click="go(1)x" + std::string(400000, '0') +
                             "e-399990, 0." + std::string(400000, '0') + R"x(1e400000)"></div>)x";
    const InputFixture screen(host, html, "#go { width: 100px; height: 50px }");
    REQUIRE(screen.ok());
    CallRecorder calls;
    screen.record("go", calls);
    screen.click(20.0F, 20.0F);
    CHECK((calls.numbers == std::vector<double>{1e10, 0.1}));
}

TEST_CASE("an :active rule whose variable only a :hover rule sets warns at load") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:active { color: var(--from-hover) }\n"
                              "div:hover { --from-hover: #fff }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text().contains("'--from-hover' in the value of 'color' has no value"));
}

TEST_CASE("a :hover:active rule gives its var() warning at load") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "div { width: 100px; height: 50px }\n"
                              "div:hover:active { color: var(--both) }");
    REQUIRE(screen.ok());
    CHECK(host.diagnostics.text().contains("'--both' in the value of 'color' has no value"));
}
