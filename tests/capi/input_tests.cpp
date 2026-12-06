#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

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

TEST_CASE("the secondary and middle buttons also give :active, as in a browser") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="play"></div>)",
                              "#play { width: 100px; height: 50px }\n"
                              "#play:active { background-color: #fff }");
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);

    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, true) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, true) == 1);
    CHECK(screen.button(RKUI_POINTER_BUTTON_SECONDARY, false) == 1);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(screen.button(RKUI_POINTER_BUTTON_MIDDLE, false) == 1);
    CHECK(screen.computed("play", "background-color") == "rgba(0, 0, 0, 0)");
}
