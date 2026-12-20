// Tests of the sound hooks through the C API: the -rk-sound-* properties
// and the sound callback of the context description.
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// Records each sound as one line, such as "focus ui_move", and the element
// of each sound.
struct SoundRecorder {
    std::vector<std::string> lines;
    std::vector<rkui_element> elements;
    rkui_document document = 0;
    // When set, each sound also goes to this log, and the recorder tries a
    // change of the context in the callback, with its result in
    // `change_result`.
    std::vector<std::string>* log = nullptr;
    rkui_context* context = nullptr;
    rkui_result change_result = RKUI_OK;

    static void play(void* user_data, const rkui_sound* sound) {
        auto* self = static_cast<SoundRecorder*>(user_data);
        static constexpr std::array<std::string_view, 6> names{
            "hover", "focus", "press", "click", "back", "input",
        };
        std::string line =
            sound->event < names.size() ? std::string(names.at(sound->event)) : "unknown";
        line += ' ';
        line.append(sound->name, sound->name_length);
        self->lines.push_back(line);
        self->elements.push_back(sound->element);
        self->document = sound->document;
        if (self->log != nullptr) {
            self->log->push_back("sound " + line);
        }
        if (self->context != nullptr) {
            self->change_result = rkui_set_focus(self->context, 0);
        }
        CHECK(sound->struct_size == sizeof(rkui_sound));
    }

    [[nodiscard]] rkui_sound_callback callback() noexcept {
        return rkui_sound_callback{.user_data = this, .play = &SoundRecorder::play};
    }
};

using Lines = std::vector<std::string>;

// Buttons of 100 x 40 px in a column, with no gaps.
constexpr std::string_view column_css = "body { margin: 0 }\n"
                                        "button { display: block; width: 100px; height: 40px;"
                                        " border: 0; padding: 0 }\n";

// Moves the focus and gives the used flag.
std::uint32_t navigate(const InputFixture& screen, rkui_nav_direction direction) {
    std::uint32_t used = 7;
    CHECK(rkui_navigate(screen.get(), direction, &used) == RKUI_OK);
    return used;
}

} // namespace

TEST_CASE("sound: a focus move by navigate plays the focus sound of the new focus") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(button { -rk-sound-focus: "ui_move" })");
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK((sounds.lines == Lines{"focus ui_move", "focus ui_move"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("a"), screen.element("b")}));
    CHECK(sounds.document == screen.document());
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("sound: the pointer plays the hover sound when it goes onto an element") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<button id="a"><span id="label">Play</span></button><button id="b"></button>)x",
        std::string(column_css) +
            R"(button { -rk-sound-hover: "ui_hover" } #label { display: block; height: 20px })");
    REQUIRE(screen.ok());

    // Onto a, onto the span in a, inside a again, onto b, out of all
    // buttons, and onto a again.
    (void)screen.move(50.0F, 30.0F);
    (void)screen.move(50.0F, 10.0F);
    (void)screen.move(60.0F, 30.0F);
    (void)screen.move(50.0F, 60.0F);
    (void)screen.move(300.0F, 300.0F);
    (void)screen.move(50.0F, 30.0F);

    CHECK((sounds.lines == Lines{"hover ui_hover", "hover ui_hover", "hover ui_hover"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("a"), screen.element("b"),
                                                        screen.element("a")}));
}

TEST_CASE("sound: hover plays the sound of the nearest element that the pointer just went onto") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<div id="panel"><button id="a"></button></div>)x",
                              std::string(column_css) +
                                  "#panel { padding: 20px; -rk-sound-hover: \"panel\" }");
    REQUIRE(screen.ok());

    // From outside onto the button in the panel: the panel and the button
    // get :hover, and only the panel has a sound.
    (void)screen.move(40.0F, 40.0F);
    // Out of the button into the panel, then onto the button again: the
    // panel had :hover already.
    (void)screen.move(5.0F, 5.0F);
    (void)screen.move(40.0F, 40.0F);

    CHECK((sounds.lines == Lines{"hover panel"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("panel")}));
}

TEST_CASE("sound: a press of the primary button or the accept button plays the press sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<button id="a"></button><button id="b" disabled></button><p id="text">Hi</p>)x",
        std::string(column_css) + R"(button { -rk-sound-press: "ui_press" })");
    REQUIRE(screen.ok());

    // The primary button on a: a sound, and no focus sound for the focus
    // that the press gives.
    (void)screen.move(50.0F, 20.0F);
    (void)screen.press();
    (void)screen.release();
    // The second button: no :active sound, because it cannot click.
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, true);
    (void)screen.button(RKUI_POINTER_BUTTON_SECONDARY, false);
    // A disabled button and an element with no sound give no sound.
    (void)screen.move(50.0F, 60.0F);
    (void)screen.press();
    (void)screen.release();
    (void)screen.move(50.0F, 90.0F);
    (void)screen.press();
    (void)screen.release();
    // The accept button on the focused button a.
    REQUIRE(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK((sounds.lines == Lines{"press ui_press", "press ui_press"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("a"), screen.element("a")}));
}

TEST_CASE("sound: a click with the pointer or the accept button plays the click sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(#a { -rk-sound-click: "ui_click" })");
    REQUIRE(screen.ok());

    screen.click(50.0F, 20.0F);
    // A press on a and a release on b is no click.
    (void)screen.move(50.0F, 20.0F);
    (void)screen.press();
    (void)screen.move(50.0F, 60.0F);
    (void)screen.release();
    REQUIRE(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);

    CHECK((sounds.lines == Lines{"click ui_click", "click ui_click"}));
}

TEST_CASE("sound: a click on a label that clicks its checkbox plays one click sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host,
        R"x(<div id="row"><input type="checkbox" id="walk"><label for="walk" id="label">Walk</label></div>)x",
        std::string(column_css) + R"(#row { -rk-sound-click: "row" }
            #walk { -rk-sound-input: "toggle" }
            label { display: block; width: 100px; height: 40px })");
    REQUIRE(screen.ok());
    const rkui_element_layout label = screen.layout("label");

    screen.click(label.border_box.x + 10.0F, label.border_box.y + 10.0F);

    CHECK((sounds.lines == Lines{"click row", "input toggle"}));
    CHECK((sounds.elements ==
           std::vector<rkui_element>{screen.element("row"), screen.element("walk")}));
}

TEST_CASE("sound: each step of a range plays the input sound, and a step to the same value none") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<input type="range" id="volume" min="0" max="2" step="1" value="1">)x",
        std::string(column_css) +
            R"(input { -rk-sound-input: "tick"; -rk-sound-focus: "move"; width: 129px })");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("volume")) == RKUI_OK);

    // Right steps to 2, right again stays at 2, left steps to 1.
    CHECK(navigate(screen, RKUI_NAV_RIGHT) == 1);
    CHECK(navigate(screen, RKUI_NAV_RIGHT) == 1);
    CHECK(navigate(screen, RKUI_NAV_LEFT) == 1);
    // A press at the left end of the track moves the value to 0.
    const rkui_element_layout range = screen.layout("volume");
    (void)screen.move(range.border_box.x + 1.0F, range.border_box.y + 5.0F);
    (void)screen.press();
    (void)screen.release();

    CHECK((sounds.lines == Lines{"input tick", "input tick", "input tick"}));
}

TEST_CASE("sound: a change of the text of a text input plays the input sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<input id="name" value="x">)x",
        std::string(column_css) +
            R"(input { -rk-sound-input: "type"; width: 100px; height: 20px })");
    REQUIRE(screen.ok());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("name")) == RKUI_OK);

    CHECK(rkui_text_input(screen.get(), "ab", 2, nullptr) == RKUI_OK);
    CHECK(rkui_key(screen.get(), RKUI_KEY_BACKSPACE, nullptr) == RKUI_OK);
    // A caret move does not change the text.
    CHECK(rkui_key(screen.get(), RKUI_KEY_LEFT, nullptr) == RKUI_OK);

    CHECK((sounds.lines == Lines{"input type", "input type"}));
}

TEST_CASE("sound: back plays the back sound of the nearest element from the focus up") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host,
        R"x(<body><div id="screen"><button id="a"></button></div><button id="out"></button></body>)x",
        std::string(column_css) + R"(#screen { -rk-sound-back: "ui_back" })");
    REQUIRE(screen.ok());

    REQUIRE(rkui_set_focus(screen.get(), screen.element("a")) == RKUI_OK);
    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);
    // Outside the screen, and with no focus (back goes to the body): no
    // element with a sound.
    REQUIRE(rkui_set_focus(screen.get(), screen.element("out")) == RKUI_OK);
    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);
    REQUIRE(rkui_set_focus(screen.get(), 0) == RKUI_OK);
    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    CHECK((sounds.lines == Lines{"back ui_back"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("screen")}));
}

TEST_CASE("sound: back with no focus and no body plays the sound of a top-level element") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<div id="first"></div><div id="screen"></div>)x",
                              std::string(column_css) + R"(#screen { -rk-sound-back: "ui_back" })");
    REQUIRE(screen.ok());

    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    CHECK((sounds.lines == Lines{"back ui_back"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("screen")}));
}

namespace {

// A host function and a listener that write their calls to a log.
struct EventLog {
    std::vector<std::string> lines;

    static void function(void* user_data, const rkui_call* call) {
        static_cast<EventLog*>(user_data)->lines.emplace_back(
            "function " + std::string(call->name, call->name_length));
    }
    static void listener(void* user_data, const rkui_event* event) {
        static_cast<EventLog*>(user_data)->lines.emplace_back(
            event->type == RKUI_EVENT_FOCUS ? "listener focus" : "listener other");
    }
};

} // namespace

TEST_CASE("sound: the callback runs before the listeners and the function, and can only read") {
    TestHost host;
    SoundRecorder sounds;
    EventLog log;
    sounds.log = &log.lines;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a" data-on-click="close()"></button>)x",
                              std::string(column_css) +
                                  R"(button { -rk-sound-focus: "move"; -rk-sound-click: "ok" })");
    REQUIRE(screen.ok());
    CHECK(rkui_register_function(screen.get(), "close", 5, &EventLog::function, &log) == RKUI_OK);
    rkui_listener listener = 0;
    CHECK(rkui_element_add_listener(screen.get(), screen.element("a"), RKUI_EVENT_FOCUS,
                                    &EventLog::listener, &log, &listener) == RKUI_OK);
    sounds.context = screen.get();

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(sounds.change_result == RKUI_ERROR_BUSY);
    sounds.change_result = RKUI_OK;
    CHECK(rkui_accept(screen.get(), 1, nullptr) == RKUI_OK);
    CHECK(rkui_accept(screen.get(), 0, nullptr) == RKUI_OK);
    CHECK(sounds.change_result == RKUI_ERROR_BUSY);

    CHECK((log.lines ==
           Lines{"sound focus move", "listener focus", "sound click ok", "function close"}));
    // After the callback, the context can change again.
    CHECK(rkui_set_focus(screen.get(), 0) == RKUI_OK);
}

TEST_CASE("sound: a focus move by the pointer or by the game plays no focus sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(button { -rk-sound-focus: "move" })");
    REQUIRE(screen.ok());

    screen.click(50.0F, 20.0F);
    REQUIRE(rkui_set_focus(screen.get(), screen.element("b")) == RKUI_OK);

    CHECK(sounds.lines.empty());
}

TEST_CASE("sound: var() gives a sound name, and the computed value is the quoted name") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<div id="theme"><button id="a"></button><button id="b"></button></div>)x",
        std::string(column_css) + R"(#theme { --move: "theme_move" }
            button { -rk-sound-focus: var(--move) }
            #b { -rk-sound-focus: none })");
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK((sounds.lines == Lines{"focus theme_move"}));
    CHECK(screen.computed("a", "-rk-sound-focus") == R"("theme_move")");
    CHECK(screen.computed("b", "-rk-sound-focus") == "none");
    CHECK(screen.computed("a", "-rk-sound-click") == "none");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("sound: the computed value of a name with a quote is a valid CSS string") {
    TestHost host;
    const InputFixture screen(host, R"x(<button id="a"></button>)x",
                              std::string(column_css) + R"(#a { -rk-sound-focus: 'say "hi"' })");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "-rk-sound-focus") == R"("say \"hi\"")");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("sound: a sound value that is not a quoted name gives a warning and no sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<button id="a"></button><button id="b"></button><button id="c"></button>)x",
        std::string(column_css) + R"(#a { -rk-sound-focus: ui_move }
            #b { -rk-sound-focus: "" }
            #c { --bad: "a\62"; -rk-sound-focus: var(--bad) })");
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK(sounds.lines.empty());
    const std::string warnings = host.diagnostics.text();
    CHECK(warnings.contains("ui_move"));
    CHECK(warnings.contains(R"('""' of '-rk-sound-focus')"));
    CHECK(warnings.contains(R"(a\62)"));
    CHECK(warnings.contains("a sound name in quotes"));
}

TEST_CASE("sound: a name that does not fit in the name table gives a warning and no sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const std::string long_name(70000, 'n');
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(#a { -rk-sound-focus: ")" + long_name +
                                  R"(" } #b { -rk-sound-focus: "short" })");
    REQUIRE(screen.ok());

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK((sounds.lines == Lines{"focus short"}));
    const std::string warnings = host.diagnostics.text();
    CHECK(warnings.contains("warning menu.css:3:"));
    CHECK(warnings.contains(
        "the sound names are larger than 65536 bytes: '-rk-sound-focus' has no sound"));
    // The message does not repeat the long name.
    CHECK(!warnings.contains("nnnnnnnnnnnnnnnn"));
}

TEST_CASE("sound: events allocate no memory") {
    TestHost host;
    SoundRecorder sounds;
    sounds.lines.reserve(16);
    sounds.elements.reserve(16);
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(button { -rk-sound-focus: "move";
                                  -rk-sound-hover: "hover"; -rk-sound-press: "press";
                                  -rk-sound-click: "click"; -rk-sound-back: "back" })");
    REQUIRE(screen.ok());
    // The first input makes the arrays of the events.
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    screen.click(50.0F, 20.0F);
    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);
    const std::size_t before = host.allocator.total_allocations();

    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);
    (void)screen.move(50.0F, 60.0F);
    screen.click(50.0F, 20.0F);
    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    CHECK(host.allocator.total_allocations() == before);
    CHECK(sounds.lines.size() == 11);
}

TEST_CASE("sound: a description of an older host with no sounds field plays nothing") {
    TestHost host;
    SoundRecorder sounds;
    host.files.add("menu.html",
                   R"(<link rel="stylesheet" href="menu.css"><button id="a"></button>)");
    host.files.add("menu.css", R"(button { width: 10px; height: 10px; -rk-sound-focus: "move" })");
    rkui_context_desc desc = host.context_desc();
    desc.sounds = sounds.callback();
    desc.struct_size = static_cast<std::uint32_t>(offsetof(rkui_context_desc, sounds));
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "menu.html", 9, &document) == RKUI_OK);
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);

    CHECK(rkui_navigate(context, RKUI_NAV_DOWN, nullptr) == RKUI_OK);

    CHECK(sounds.lines.empty());
    rkui_context_destroy(context);
}

TEST_CASE("sound: an element that a scroll moves under a pointer that did not move plays no hover "
          "sound") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host,
        R"x(<div id="list"><button id="a"></button><button id="b"></button><button id="c"></button></div>)x",
        std::string(column_css) + R"(#list { height: 40px; overflow-y: auto }
            button { -rk-sound-hover: "ui_hover" })");
    REQUIRE(screen.ok());

    (void)screen.move(50.0F, 20.0F);
    REQUIRE(rkui_element_set_scroll(screen.get(), screen.element("list"), 0.0F, 40.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);

    CHECK((sounds.lines == Lines{"hover ui_hover"}));
    CHECK((sounds.elements == std::vector<rkui_element>{screen.element("a")}));
}

TEST_CASE("sound: none gives an element no sound of its own, so the sound of a parent plays") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<div id="panel"><button id="a"></button></div>)x",
                              std::string(column_css) + R"(#panel { -rk-sound-press: "panel" }
            #a { -rk-sound-press: none })");
    REQUIRE(screen.ok());

    screen.click(50.0F, 20.0F);

    CHECK((sounds.lines == Lines{"press panel"}));
}

TEST_CASE(
    "sound: after a hot reload of the HTML file, the document of a sound is the loaded document") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(host, R"x(<button id="a"></button><button id="b"></button>)x",
                              std::string(column_css) + R"(button { -rk-sound-focus: "move" })");
    REQUIRE(screen.ok());

    host.files.add("menu.html",
                   R"x(<link rel="stylesheet" href="menu.css"><button id="a"></button>)x"
                   R"x(<button id="b"></button><button id="c"></button>)x");
    REQUIRE(rkui_file_changed(screen.get(), "menu.html", 9) == RKUI_OK);
    REQUIRE(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(navigate(screen, RKUI_NAV_DOWN) == 1);

    CHECK((sounds.lines == Lines{"focus move"}));
    CHECK(sounds.document == screen.document());
    rkui_element found = 0;
    CHECK(rkui_document_find_element_by_id(screen.get(), sounds.document, "a", 1, &found) ==
          RKUI_OK);
}

TEST_CASE("sound: a label click plays the click sound of the label, else the one of its control") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host,
        R"x(<div id="row"><input type="checkbox" id="walk"><label for="walk" id="label">Walk</label></div>)x"
        R"x(<div id="row2"><input type="checkbox" id="run"><label for="run" id="label2">Run</label></div>)x",
        std::string(column_css) + R"(#row, #row2 { -rk-sound-click: "row" }
            #walk { -rk-sound-click: "own" }
            #label2 { -rk-sound-click: "label" }
            label { display: block; width: 100px; height: 40px })");
    REQUIRE(screen.ok());
    const rkui_element_layout walk = screen.layout("walk");
    const rkui_element_layout label = screen.layout("label");
    const rkui_element_layout label2 = screen.layout("label2");

    // The checkbox and its label give the same sound.
    screen.click(walk.border_box.x + 2.0F, walk.border_box.y + 2.0F);
    screen.click(label.border_box.x + 10.0F, label.border_box.y + 10.0F);
    // A label with its own sound gives its sound.
    screen.click(label2.border_box.x + 10.0F, label2.border_box.y + 10.0F);

    CHECK((sounds.lines == Lines{"click own", "click own", "click label"}));
}

TEST_CASE(
    "sound: back with no focus and no body plays only the sounds of the elements it goes to") {
    TestHost host;
    SoundRecorder sounds;
    EventLog log;
    sounds.log = &log.lines;
    host.sounds = sounds.callback();
    const InputFixture screen(
        host, R"x(<div id="first" data-on-back="close()"></div><div id="screen"></div>)x",
        std::string(column_css) + R"(#screen { -rk-sound-back: "ui_back" })");
    REQUIRE(screen.ok());
    CHECK(rkui_register_function(screen.get(), "close", 5, &EventLog::function, &log) == RKUI_OK);

    CHECK(rkui_back(screen.get(), nullptr) == RKUI_OK);

    CHECK((log.lines == Lines{"function close"}));
}

TEST_CASE("sound: many sound names keep their names when the name table grows") {
    TestHost host;
    SoundRecorder sounds;
    host.sounds = sounds.callback();
    std::string html;
    std::string css(column_css);
    Lines expected;
    for (int index = 0; index < 40; ++index) {
        const std::string number = std::to_string(index);
        html.append(R"(<button id="b)").append(number).append(R"("></button>)");
        css.append("#b").append(number).append(R"( { height: 4px; -rk-sound-focus: "name_)");
        css.append(number).append("\" }\n");
        expected.push_back("focus name_" + number);
    }
    const InputFixture screen(host, html, css);
    REQUIRE(screen.ok());

    for (int index = 0; index < 40; ++index) {
        CHECK(navigate(screen, RKUI_NAV_NEXT) == 1);
    }

    CHECK(sounds.lines == expected);
    CHECK(screen.computed("b39", "-rk-sound-focus") == R"("name_39")");
}
