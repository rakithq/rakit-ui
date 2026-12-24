// Tests of the patch of the draw list after a change of only text: after each
// update, the draw list must be the same as a full build of the same state.
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

constexpr float screen_width = 400.0F;
constexpr float screen_height = 300.0F;

// A screen with two bound texts in slots with a background, so that the
// runs of the texts have commands of their own.
struct Screen {
    explicit Screen(std::string_view html, std::string_view css = "",
                    std::size_t group_memory_limit = 0)
        : context(with_limit(host, group_memory_limit)), ok(start(html, css)) {}

    static TestHost& with_limit(TestHost& host, std::size_t limit) {
        host.group_memory_limit = limit;
        return host;
    }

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

TEST_CASE("a text change in a button that is higher than its text gives the draw list of a full "
          "build") {
    // The text is in the middle of the button: alone, next to an absolute box
    // and in a block. A longer text goes to a second line.
    Screen screen(R"(<button>{{first}}</button>)"
                  R"(<button>{{first}}<i class="mark"></i></button>)"
                  R"(<button><div class="slot">{{second}}</div></button>)",
                  "button { display: block; width: 120px; height: 70px }"
                  " .mark { position: absolute; width: 5px; height: 5px;"
                  " background-color: #f00 }");
    REQUIRE(screen.ok);
    for (const char* value : {"Gold 101", "", "Gold 5", "Gold and iron and copper", "Gold"}) {
        Screen::set_text(screen.first, value);
        screen.check_update();
        Screen::set_text(screen.second, value);
        screen.check_update();
    }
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

namespace {

// A row with a hover style. The pointer leaves the row in an update in
// which allocation `fail_at` fails; then the row must still change its
// style with the hover.
struct HoverRow {
    explicit HoverRow(std::size_t fail_at) : context(host), ok(start(fail_at)) {}

    bool start(std::size_t fail_at) {
        host.files.add("fonts/NotoSans-Regular.ttf",
                       read_browser_file("fonts/NotoSans-Regular.ttf"));
        host.files.add("row.css", "@font-face { font-family: Noto Sans; src: "
                                  "url(fonts/NotoSans-Regular.ttf) }\n"
                                  "body { margin: 0; font-family: Noto Sans }\n"
                                  ".row { background-color: #223344; height: 20px }\n"
                                  ".row:hover { background-color: #445566 }\n");
        host.files.add("row.html",
                       R"(<link rel="stylesheet" href="row.css">)"
                       R"(<body><div class="row" id="row">row</div><p>other</p></body>)");
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 200.0F;
        viewport.height = 100.0F;
        rkui_document document = 0;
        const bool started =
            rkui_set_viewport(context.get(), &viewport) == RKUI_OK &&
            rkui_document_load(context.get(), "row.html", 8, &document) == RKUI_OK &&
            rkui_document_find_element_by_id(context.get(), document, "row", 3, &row) == RKUI_OK &&
            rkui_update(context.get(), 0.0F) == RKUI_OK && move(10.0F) == RKUI_OK &&
            rkui_pointer_move(context.get(), 10.0F, 80.0F, nullptr) == RKUI_OK;
        host.allocator.fail_after(fail_at);
        failed = rkui_update(context.get(), 0.0F);
        host.allocator.fail_after(SIZE_MAX);
        return started && rkui_update(context.get(), 0.0F) == RKUI_OK;
    }

    // Moves the pointer to `y_position` and updates.
    [[nodiscard]] rkui_result move(float y_position) const {
        const rkui_result moved = rkui_pointer_move(context.get(), 10.0F, y_position, nullptr);
        return moved != RKUI_OK ? moved : rkui_update(context.get(), 0.0F);
    }

    [[nodiscard]] std::string color() const {
        std::array<char, 64> text{};
        std::size_t size = 0;
        return rkui_element_get_computed_style(context.get(), row, "background-color", 16,
                                               text.data(), text.size(), &size) == RKUI_OK
                   ? std::string(text.data(), size)
                   : std::string("(failed)");
    }

    TestHost host;
    TestContext context;
    rkui_element row = 0;
    rkui_result failed = RKUI_OK;
    bool ok = false;
};

} // namespace

TEST_CASE("a hover change that runs out of memory at each allocation keeps its hover style") {
    // A restyle of only the changed elements that fails must leave them
    // ready to restyle again at the next change of their states.
    for (std::size_t fail_at = 0;; ++fail_at) {
        const HoverRow row(fail_at);
        REQUIRE(row.ok);
        CHECK(row.color() == "rgb(34, 51, 68)");
        CHECK(row.move(10.0F) == RKUI_OK);
        CHECK(row.color() == "rgb(68, 85, 102)");
        CHECK(row.move(80.0F) == RKUI_OK);
        CHECK(row.color() == "rgb(34, 51, 68)");
        if (row.failed == RKUI_OK) {
            break;
        }
    }
}

TEST_CASE("a text that painted nothing between two boxes that share a command gives the draw "
          "list of a full build") {
    // The second slot puts its quads in the command of the first one: the
    // run between them has no command of its own to replace.
    for (const auto& [css, nothing] : {
             std::pair{".line { height: 24px; white-space: pre }", " "},
             std::pair{".line { height: 24px }", "\xc2\xa0"},
         }) {
        Screen screen(R"(<div class="slot"></div><p class="line">{{second}}</p>)"
                      R"(<div class="slot"></div>)",
                      css);
        REQUIRE(screen.ok);
        Screen::set_text(screen.second, nothing);
        screen.check_update();
        Screen::set_text(screen.second, "Iron again");
        screen.check_update();
    }
}

TEST_CASE("text changes in a row keep the memory of the shaped text in a limit") {
    Screen screen(two_slots);
    REQUIRE(screen.ok);
    std::array<char, 32> value{};
    const auto change = [&](int number) {
        std::snprintf(value.data(), value.size(), "Gold %d", number);
        Screen::set_text(screen.first, value.data());
        REQUIRE(rkui_update(screen.context.get(), 0.0F) == RKUI_OK);
    };
    for (int number = 0; number < 3000; ++number) {
        change(number);
    }
    const std::size_t after_some = screen.host.allocator.live_bytes(RKUI_MEMORY_TAG_TEXT);
    for (int number = 3000; number < 12000; ++number) {
        change(number);
    }
    // Each new text is a new entry of the cache: the memory must stop
    // growing, not grow with the number of changes.
    CHECK(screen.host.allocator.live_bytes(RKUI_MEMORY_TAG_TEXT) <= after_some * 2);
}

TEST_CASE("hovers that restyle children or change sizes give the draw list of a full build") {
    // The restyle of only the elements with a changed state, and the boxes
    // that a change of only looks keeps, must give what a full build gives.
    for (const char* css : {
             ".box:hover .slot { color: #f80; background-color: #456 }",
             ".slot:hover { padding-left: 20px; height: 40px }",
             ".box:hover { opacity: 0.5 } .box:hover p { font-weight: bold }",
         }) {
        Screen screen(R"(<div class="box"><p class="slot">{{first}}</p>)"
                      R"(<p class="slot">{{second}}</p></div><p class="slot">Tail</p>)",
                      css);
        REQUIRE(screen.ok);
        for (const float y_position : {15.0F, 50.0F, 290.0F, 15.0F}) {
            REQUIRE(rkui_pointer_move(screen.context.get(), 20.0F, y_position, nullptr) == RKUI_OK);
            screen.check_update(2.0F);
        }
        Screen::set_text(screen.first, "Gold 7");
        screen.check_update();
    }
}

TEST_CASE("a text change next to, in and under opacity groups gives the draw list of a full "
          "build") {
    constexpr std::size_t one_picture = std::size_t{448} * 64 * 4;
    for (
        const char* html : {
            // Before, after and in a group.
            R"(<p class="slot">{{first}}</p><div class="faded"><p class="slot">A</p></div><p class="slot">{{second}}</p>)",
            R"(<div class="faded"><p class="slot">{{first}}</p></div><p class="slot">{{second}}</p>)",
            // A faded element with only the text.
            R"(<div class="slot"><p class="faded">{{first}}</p></div><p class="slot">{{second}}</p>)",
            R"(<p class="faded">{{first}}</p><p class="faded">{{second}}</p>)",
            R"(<div class="faded"><p class="faded">{{first}}</p></div><p>{{second}}</p>)",
            // Drawn last, so that the text has a command of its own.
            R"(<div class="slot"><div class="faded"><p class="faded">{{first}}</p></div></div><div class="slot"></div>)",
            // An inline element with a group, next to changed text.
            R"(<p>{{first}} <span class="faded back">{{second}}</span> end</p>)",
            R"(<p class="slot">{{first}} <span class="faded">{{second}}</span> end</p>)",
            // A text beside another part, which fades without a group.
            R"(<div class="faded"><p class="slot icon"></p><p class="over right">{{first}}</p></div><p class="slot">{{second}}</p>)",
            // The number of commands before a group changes. With the small
            // limit, only the first of the two groups fits.
            R"(<p class="slot">A <span class="back">{{first}}</span></p><div class="faded"><p class="slot">{{second}}</p></div>)",
            R"(<p class="slot">A <span class="faded back">{{first}}</span></p><div class="faded"><p class="slot">{{second}}</p></div>)",
            // Two texts over each other when they are long.
            R"(<div class="faded"><p class="over">{{first}}</p><p class="over right">{{second}}</p></div>)",
        }) {
        for (const std::size_t limit : {std::size_t{64} * 1024 * 1024, one_picture}) {
            Screen screen(html,
                          ".faded { opacity: 0.5 } .back { background-color: #800 }"
                          " .over { position: absolute; left: 0; top: 0 } .right { left: 100px } "
                          ".icon { width: 30px }",
                          limit);
            REQUIRE(screen.ok);
            for (const char* value : {"Gold 101", "", "A much longer text", "Gold 7", "Gold 8"}) {
                Screen::set_text(screen.first, value);
                screen.check_update();
            }
            for (const char* value : {"Tin", "", "Copper and more", "Tin"}) {
                Screen::set_text(screen.second, value);
                screen.check_update();
            }
        }
    }
}

TEST_CASE("a new text of its own under opacity draws the same with and without groups") {
    for (const std::size_t limit : {std::size_t{0}, std::size_t{64} * 1024 * 1024}) {
        Screen screen(R"(<div class="slot"><p class="faded">{{first}}</p></div>)",
                      ".faded { opacity: 0.5 }", limit);
        Screen without(R"(<div class="slot"><p class="faded">{{first}}</p></div>)",
                       ".faded { opacity: 0.5 }");
        REQUIRE(screen.ok);
        REQUIRE(without.ok);
        Screen::set_text(screen.first, "Gold 9");
        Screen::set_text(without.first, "Gold 9");
        screen.check_update();
        without.check_update();
        CHECK(screen.drawn() == without.drawn());
    }
}
