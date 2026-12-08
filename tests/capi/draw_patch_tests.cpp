// Tests of the patch of the draw list after a change of only text: after each
// update, the draw list must be the same as a full build of the same state.
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

constexpr float screen_width = 400.0F;
constexpr float screen_height = 300.0F;

// A screen with two bound texts in slots with a background, so that the
// runs of the texts have commands of their own.
struct Screen {
    explicit Screen(std::string_view html, std::string_view css = "")
        : context(host), ok(start(html, css)) {}

    bool start(std::string_view html, std::string_view css) {
        host.files.add("fonts/NotoSans-Regular.ttf",
                       read_browser_file("fonts/NotoSans-Regular.ttf"));
        host.files.add("hud.html", std::string(R"(<link rel="stylesheet" href="hud.css">)") +
                                       R"(<body data-model="hud">)" + std::string(html) +
                                       "</body>");
        host.files.add("hud.css", "@font-face { font-family: Noto Sans; src: "
                                  "url(fonts/NotoSans-Regular.ttf) }\n"
                                  "body { font-family: Noto Sans; margin: 0 }\n"
                                  "p { margin: 0 } .slot { background-color: #234; height: 30px;"
                                  " margin: 4px; transition: background-color 1s }\n"
                                  ".slot:hover { background-color: #456 }\n" +
                                      std::string(css));
        set_text(first, "Gold 100");
        set_text(second, "Iron");
        return context.ok() && set_viewport(screen_width) &&
               rkui_model_create(context.get(), "hud", 3, &model) == RKUI_OK &&
               bind("first", first) && bind("second", second) &&
               rkui_model_bind(context.get(), model, "wide", 4, &wide_binding()) == RKUI_OK &&
               rkui_document_load(context.get(), "hud.html", 8, &document) == RKUI_OK &&
               rkui_update(context.get(), 0.0F) == RKUI_OK;
    }

    static void set_text(std::array<char, 128>& text, const char* value) {
        std::snprintf(text.data(), text.size(), "%s", value);
    }

    [[nodiscard]] bool bind(const char* name, std::array<char, 128>& text) const {
        rkui_binding binding{};
        binding.struct_size = sizeof(rkui_binding);
        binding.type = RKUI_BINDING_STRING;
        binding.data = text.data();
        return rkui_model_bind(context.get(), model, name, std::string_view(name).size(),
                               &binding) == RKUI_OK;
    }

    const rkui_binding& wide_binding() {
        binding_of_wide.struct_size = sizeof(rkui_binding);
        binding_of_wide.type = RKUI_BINDING_BOOLEAN;
        binding_of_wide.data = &wide;
        return binding_of_wide;
    }

    [[nodiscard]] bool set_viewport(float width) const {
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = width;
        viewport.height = screen_height;
        return rkui_set_viewport(context.get(), &viewport) == RKUI_OK;
    }

    // The draw list of the last update.
    [[nodiscard]] std::string drawn() const {
        rkui_draw_list list{};
        list.struct_size = sizeof(rkui_draw_list);
        if (rkui_render(context.get(), &list) != RKUI_OK) {
            return "(failed)";
        }
        const std::string text = rakit::test::draw_list_text(list);
        // Without the first line: "changed 0" or "changed 1".
        return text.substr(text.find('\n') + 1);
    }

    // The draw list of a full build of the same state: another viewport for
    // one update, and the first one again, build all again.
    [[nodiscard]] std::string built_again() const {
        if (!set_viewport(screen_width + 1.0F) || rkui_update(context.get(), 0.0F) != RKUI_OK ||
            !set_viewport(screen_width) || rkui_update(context.get(), 0.0F) != RKUI_OK) {
            return "(failed)";
        }
        return drawn();
    }

    // Updates, and checks the draw list against a full build.
    void check_update(float seconds = 0.0F) const {
        REQUIRE(rkui_update(context.get(), seconds) == RKUI_OK);
        const std::string patched = drawn();
        CHECK(patched == built_again());
    }

    TestHost host;
    TestContext context;
    rkui_model model = 0;
    rkui_document document = 0;
    std::array<char, 128> first{};
    std::array<char, 128> second{};
    std::uint8_t wide = 0;
    rkui_binding binding_of_wide{};
    bool ok = false;
};

constexpr std::string_view two_slots =
    R"(<p class="slot">{{first}}</p><p class="slot" data-class-wide="wide">{{second}}</p>)";

} // namespace

TEST_CASE("text changes in a row give the draw list of a full build") {
    Screen screen(two_slots);
    REQUIRE(screen.ok);
    for (const char* value : {"Gold 101", "Gold 1", "", "Gold 123456", "Gold 99"}) {
        Screen::set_text(screen.first, value);
        screen.check_update();
    }
    // Both texts, in one update and then in turns.
    Screen::set_text(screen.first, "Gold 5");
    Screen::set_text(screen.second, "Iron ore");
    screen.check_update();
    Screen::set_text(screen.second, "");
    screen.check_update();
    Screen::set_text(screen.first, "New letters: xyzqj");
    screen.check_update();
    Screen::set_text(screen.second, "Copper");
    screen.check_update();
}

TEST_CASE("a text change with a hover, a class change or a running transition gives the draw "
          "list of a full build") {
    Screen screen(two_slots, ".wide { padding-left: 30px }");
    REQUIRE(screen.ok);
    // A hover in the same update.
    Screen::set_text(screen.first, "Gold 200");
    REQUIRE(rkui_pointer_move(screen.context.get(), 20.0F, 15.0F, nullptr) == RKUI_OK);
    screen.check_update();
    // A text change while the hover transition runs.
    Screen::set_text(screen.first, "Gold 201");
    screen.check_update(0.25F);
    Screen::set_text(screen.first, "Gold 202");
    screen.check_update(0.25F);
    // A class change in the same update.
    Screen::set_text(screen.second, "Iron 2");
    screen.wide = 1;
    screen.check_update(2.0F);
    // The pointer leaves.
    Screen::set_text(screen.second, "Iron 3");
    REQUIRE(rkui_pointer_move(screen.context.get(), 390.0F, 290.0F, nullptr) == RKUI_OK);
    screen.check_update(2.0F);
}

TEST_CASE("a text change in a scroll panel, under opacity and a transform gives the draw list of "
          "a full build") {
    Screen screen(R"(<div class="panel"><p class="slot">{{first}}</p>)"
                  R"(<div class="faded"><p class="slot">{{second}}</p></div>)"
                  R"(<p class="slot">A</p><p class="slot">B</p><p class="slot">C</p></div>)",
                  ".panel { height: 80px; overflow-y: auto }"
                  " .faded { opacity: 0.5; transform: translateX(10px) }");
    REQUIRE(screen.ok);
    Screen::set_text(screen.second, "Iron 9");
    screen.check_update();
    // A scroll, then a text change.
    REQUIRE(rkui_pointer_move(screen.context.get(), 20.0F, 20.0F, nullptr) == RKUI_OK);
    REQUIRE(rkui_pointer_wheel(screen.context.get(), 0.0F, 30.0F, nullptr) == RKUI_OK);
    screen.check_update();
    Screen::set_text(screen.first, "Gold 7");
    Screen::set_text(screen.second, "Iron 10");
    screen.check_update();
}

TEST_CASE("a text change next to text with no box of its own gives the draw list of a full "
          "build") {
    // Runs of text with no background between them can share a command, so
    // the patch must not split them. A space with white-space: pre keeps its
    // line but paints no glyph: its run has no part of the draw list.
    for (const char* html : {
             R"(<p class="line">{{first}}</p><p class="line">{{second}}</p>)"
             R"(<p class="slot">{{first}}</p>)",
             R"(<div class="slot"></div><p class="line">{{second}}</p><p class="line">Tail</p>)",
         }) {
        Screen screen(html, ".line { height: 24px; white-space: pre }");
        REQUIRE(screen.ok);
        Screen::set_text(screen.first, "Gold 300");
        screen.check_update();
        Screen::set_text(screen.second, " ");
        screen.check_update();
        Screen::set_text(screen.second, "Iron again");
        screen.check_update();
    }
}

TEST_CASE("a text change in two documents gives the draw list of a full build") {
    Screen screen(two_slots, ".slot { width: 180px }");
    REQUIRE(screen.ok);
    screen.host.files.add("top.html", std::string(R"(<link rel="stylesheet" href="hud.css">)") +
                                          R"(<body data-model="hud"><p class="slot" )"
                                          R"(style="margin-left: 200px">{{second}} top</p>)"
                                          "</body>");
    rkui_document top = 0;
    REQUIRE(rkui_document_load(screen.context.get(), "top.html", 8, &top) == RKUI_OK);
    screen.check_update();
    for (const char* value : {"Iron 1", "Iron 12345", "Iron"}) {
        Screen::set_text(screen.second, value);
        screen.check_update();
        Screen::set_text(screen.first, value);
        screen.check_update();
    }
}
