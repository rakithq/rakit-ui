// Tests of the menu sample through the C API: the files of samples/menu and
// its game code (menu_game.c), driven once with the pointer only and once
// with the gamepad events only, as the program sends them.
#include "menu_game.h"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

std::optional<std::string> read_file(const std::filesystem::path& path) {
    std::FILE* file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr) {
        return std::nullopt;
    }
    std::string text;
    std::array<char, 4096> block{};
    std::size_t count = 0;
    while ((count = std::fread(block.data(), 1, block.size(), file)) > 0) {
        text.append(block.data(), count);
    }
    std::fclose(file);
    return text;
}

// The window size of the sample.
constexpr float window_width = 1280.0F;
constexpr float window_height = 720.0F;

// Gives `host` the lookup function of the sample, and gives `host` back, so
// that a context made from it has the lookup.
TestHost& with_sample_texts(TestHost& host) {
    host.localization = {.user_data = nullptr, .lookup = menu_game_look_up_text};
    return host;
}

// The menu sample in a test host: menu.html and menu.css of samples/menu,
// the fonts of the browser fixtures, and the game code of the sample.
class MenuSample {
  public:
    MenuSample() : context_(with_sample_texts(host_)) {
        const std::filesystem::path folder = std::filesystem::path(RAKIT_UI_SOURCE_DIR) / "samples";
        for (const char* name : {"menu.html", "menu.css"}) {
            host_.files.add(name, read_file(folder / "menu" / name).value_or(""));
        }
        const std::filesystem::path fonts =
            std::filesystem::path(RAKIT_UI_SOURCE_DIR) / "tests" / "browser" / "fonts";
        for (const char* name : {"NotoSans-Regular.ttf", "NotoSans-Bold.ttf"}) {
            host_.files.add(std::string("fonts/") + name, read_file(fonts / name).value_or(""));
        }
        game_.log = nullptr;
        menu_game_reset(&game_, "en");
    }

    // Attaches the game, loads menu.html and runs the first frame. Gives
    // false on failure, with the diagnostics on the error output.
    bool load() {
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        viewport.width = window_width;
        viewport.height = window_height;
        const bool loaded =
            context_.ok() && menu_game_attach(&game_, context_.get()) != 0 &&
            rkui_set_viewport(context_.get(), &viewport) == RKUI_OK &&
            rkui_document_load(context_.get(), "menu.html", 9, &game_.document) == RKUI_OK &&
            frame();
        if (!loaded || !host_.diagnostics.text().empty()) {
            std::fprintf(stderr, "menu.html: %s", host_.diagnostics.text().c_str());
        }
        return loaded && host_.diagnostics.text().empty();
    }

    // One frame of the program: an update of 1/60 s, then the focus after a
    // screen change.
    bool frame() {
        return rkui_update(context_.get(), 1.0F / 60.0F) == RKUI_OK &&
               menu_game_after_update(&game_) != 0;
    }

    [[nodiscard]] menu_game& game() noexcept { return game_; }
    // The text values of the game, which are C arrays.
    [[nodiscard]] std::string_view screen() const { return &game_.screen[0]; }
    [[nodiscard]] std::string_view language() const { return &game_.language[0]; }
    [[nodiscard]] std::string_view player() const { return &game_.player[0]; }
    [[nodiscard]] rkui_context* context() const noexcept { return context_.get(); }
    [[nodiscard]] std::string diagnostics() const { return host_.diagnostics.text(); }

    // The element with `id`, or 0 when the screen does not show it.
    [[nodiscard]] rkui_element find(std::string_view element_id) const {
        rkui_element element = 0;
        if (rkui_document_find_element_by_id(context_.get(), game_.document, element_id.data(),
                                             element_id.size(), &element) != RKUI_OK) {
            return 0;
        }
        return element;
    }

    // The first element that matches `selector`, or 0.
    [[nodiscard]] rkui_element query(std::string_view selector) const {
        rkui_element element = 0;
        if (rkui_document_query_selector(context_.get(), game_.document, selector.data(),
                                         selector.size(), &element) != RKUI_OK) {
            return 0;
        }
        return element;
    }

    [[nodiscard]] rkui_element_layout layout(rkui_element element) const {
        rkui_element_layout layout{};
        layout.struct_size = sizeof(layout);
        if (rkui_element_get_layout(context_.get(), element, &layout) != RKUI_OK) {
            layout.has_box = 0;
        }
        return layout;
    }

    // The text of an element (textContent), or "(none)".
    [[nodiscard]] std::string text(rkui_element element) const {
        std::array<char, 256> buffer{};
        std::size_t length = 0;
        if (element == 0 ||
            rkui_element_get_text(context_.get(), element, buffer.data(), buffer.size(), &length) !=
                RKUI_OK ||
            length > buffer.size()) {
            return "(none)";
        }
        return {buffer.data(), length};
    }

    [[nodiscard]] rkui_element focus() const {
        rkui_element element = 0;
        rkui_get_focus(context_.get(), &element);
        return element;
    }

    // A press and a release at a part of the box of `element` (0.5 = the
    // middle), then a frame. Gives false when the element has no box.
    bool click(rkui_element element, float part_x = 0.5F) {
        const rkui_element_layout box = layout(element);
        if (element == 0 || box.has_box == 0) {
            return false;
        }
        const float place_x = box.border_box.x + (box.border_box.width * part_x);
        const float place_y = box.border_box.y + (box.border_box.height * 0.5F);
        return rkui_pointer_move(context_.get(), place_x, place_y, nullptr) == RKUI_OK &&
               rkui_pointer_button(context_.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) ==
                   RKUI_OK &&
               rkui_pointer_button(context_.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) ==
                   RKUI_OK &&
               frame();
    }

    bool click(std::string_view element_id, float part_x = 0.5F) {
        return click(find(element_id), part_x);
    }

    // A move of the focus, then a frame. Gives false when the UI did not use
    // the move.
    bool navigate(rkui_nav_direction direction) {
        std::uint32_t used = 0;
        return rkui_navigate(context_.get(), direction, &used) == RKUI_OK && used != 0 && frame();
    }

    // A press and a release of accept, then a frame.
    bool accept() {
        return rkui_accept(context_.get(), 1, nullptr) == RKUI_OK &&
               rkui_accept(context_.get(), 0, nullptr) == RKUI_OK && frame();
    }

    // The back button, then a frame. Gives false when nobody used it.
    bool back() { return menu_game_back(&game_) != 0 && frame(); }

    // The End key, then `text` typed into the focused text input, then a
    // frame. Gives false when the input did not take the text.
    bool type_at_end(std::string_view text) {
        std::uint32_t used = 0;
        return rkui_key(context_.get(), RKUI_KEY_END, nullptr) == RKUI_OK &&
               rkui_text_input(context_.get(), text.data(), text.size(), &used) == RKUI_OK &&
               used != 0 && frame();
    }

    // The wheel over the middle of the settings panel, then a frame. Gives
    // the scroll offset of the panel after it, or -1 on failure.
    float scroll_panel(float y_delta) {
        const rkui_element_layout box = layout(find("panel"));
        if (box.has_box == 0 ||
            rkui_pointer_move(context_.get(), box.border_box.x + (box.border_box.width * 0.5F),
                              box.border_box.y + (box.border_box.height * 0.5F),
                              nullptr) != RKUI_OK ||
            rkui_pointer_wheel(context_.get(), 0.0F, y_delta, nullptr) != RKUI_OK || !frame()) {
            return -1.0F;
        }
        return layout(find("panel")).scroll_y;
    }

    // True when the element with `id` has the focus.
    [[nodiscard]] bool focused(std::string_view element_id) const {
        return find(element_id) != 0 && focus() == find(element_id);
    }

  private:
    TestHost host_;
    TestContext context_;
    menu_game game_{};
};

// The main menu with the pointer: Play, then Settings.
void click_play_and_settings(MenuSample& sample) {
    REQUIRE(sample.click("play"));
    CHECK(sample.game().started);
    CHECK(sample.text(sample.find("status")) == "Starting a new game...");
    REQUIRE(sample.click("open-settings"));
    CHECK(sample.screen() == "settings");
    CHECK(sample.find("main") == 0);
    CHECK(sample.focused("volume"));
}

// Moves the focus down once for each id, and checks that the element with
// that id gets the focus.
void navigate_down_through(MenuSample& sample,
                           std::initializer_list<std::string_view> element_ids) {
    for (const std::string_view element_id : element_ids) {
        REQUIRE(sample.navigate(RKUI_NAV_DOWN));
        CHECK(sample.focused(element_id));
    }
}

// The gamepad from the main menu to the focused volume of the settings.
void open_settings_with_gamepad(MenuSample& sample) {
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    REQUIRE(sample.accept());
    REQUIRE(sample.focused("volume"));
}

} // namespace

TEST_CASE("menu sample: the main menu shows the bound version and player") {
    MenuSample sample;
    REQUIRE(sample.load());
    CHECK(sample.screen() == "main");
    CHECK(sample.text(sample.find("version")) == "Rakit UI 0.1.0");
    CHECK(sample.text(sample.find("player")) == "Player: Player One");
    CHECK(sample.find("settings") == 0);
    CHECK(sample.find("status") == 0);
}

TEST_CASE("menu sample: the pointer clicks Play and opens the settings") {
    MenuSample sample;
    REQUIRE(sample.load());
    click_play_and_settings(sample);
}

TEST_CASE("menu sample: the pointer changes the range and the checkboxes") {
    MenuSample sample;
    REQUIRE(sample.load());
    click_play_and_settings(sample);
    // A click at a quarter of the track of the range sets about 25.
    REQUIRE(sample.click("volume", 0.25F));
    CHECK(sample.game().volume >= 20);
    CHECK(sample.game().volume <= 30);
    CHECK(sample.text(sample.find("volume-value")) == std::to_string(sample.game().volume));
    REQUIRE(sample.click("fullscreen"));
    CHECK(sample.game().fullscreen);
    // A click on the label of a checkbox toggles it.
    REQUIRE(sample.click(sample.query("label[for=subtitles]")));
    CHECK(!sample.game().subtitles);
    CHECK(sample.diagnostics().empty());
}

TEST_CASE("menu sample: the pointer scrolls, changes the language, goes back and quits") {
    MenuSample sample;
    REQUIRE(sample.load());
    click_play_and_settings(sample);
    // The language buttons are below the bottom of the panel: the wheel
    // scrolls the panel to them.
    CHECK(sample.layout(sample.find("panel")).scroll_y == 0.0F);
    CHECK(sample.scroll_panel(400.0F) > 0.0F);
    REQUIRE(sample.click("german"));
    CHECK(sample.language() == "de");
    CHECK(sample.text(sample.query(".header h1")) == "Einstellungen");
    CHECK(sample.text(sample.find("back")) == "Zur\xC3\xBC"
                                              "ck");
    REQUIRE(sample.click("back"));
    CHECK(sample.screen() == "main");
    CHECK(sample.focused("open-settings"));
    CHECK(sample.text(sample.find("player")) == "Spieler: Player One");
    REQUIRE(sample.click("quit"));
    CHECK(sample.game().quit);
    CHECK(sample.diagnostics().empty());
}

TEST_CASE("menu sample: the gamepad starts a game and opens the settings") {
    MenuSample sample;
    REQUIRE(sample.load());
    // With no focus, down goes to the first button.
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    CHECK(sample.focused("play"));
    REQUIRE(sample.accept());
    CHECK(sample.game().started);
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    CHECK(sample.focused("open-settings"));
    REQUIRE(sample.accept());
    CHECK(sample.screen() == "settings");
    CHECK(sample.focused("volume"));
}

TEST_CASE("menu sample: the gamepad changes a range and a checkbox") {
    MenuSample sample;
    REQUIRE(sample.load());
    open_settings_with_gamepad(sample);
    // Right on a focused range adds one step.
    REQUIRE(sample.navigate(RKUI_NAV_RIGHT));
    REQUIRE(sample.navigate(RKUI_NAV_RIGHT));
    CHECK(sample.game().volume == 72);
    navigate_down_through(sample, {"music", "effects", "fullscreen"});
    REQUIRE(sample.accept());
    CHECK(sample.game().fullscreen);
    navigate_down_through(sample, {"vsync", "brightness", "subtitles", "vibration", "name"});
}

TEST_CASE("menu sample: the gamepad scrolls to the language and changes it") {
    MenuSample sample;
    REQUIRE(sample.load());
    open_settings_with_gamepad(sample);
    navigate_down_through(sample, {
                                      "music",
                                      "effects",
                                      "fullscreen",
                                      "vsync",
                                      "brightness",
                                      "subtitles",
                                      "vibration",
                                      "name",
                                  });
    // The language buttons are below the bottom of the panel: a focus move
    // to them scrolls the panel.
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    CHECK(sample.focus() != 0);
    CHECK(sample.layout(sample.find("panel")).scroll_y > 0.0F);
    while (!sample.focused("indonesian") && sample.navigate(RKUI_NAV_LEFT)) {
    }
    REQUIRE(sample.focused("indonesian"));
    REQUIRE(sample.accept());
    CHECK(sample.language() == "id");
    CHECK(sample.text(sample.query(".header h1")) == "Pengaturan");
}

TEST_CASE("menu sample: the gamepad goes back from the settings and quits") {
    MenuSample sample;
    REQUIRE(sample.load());
    open_settings_with_gamepad(sample);
    REQUIRE(sample.back());
    CHECK(sample.screen() == "main");
    CHECK(sample.focused("open-settings"));
    REQUIRE(sample.navigate(RKUI_NAV_DOWN));
    CHECK(sample.focused("quit"));
    REQUIRE(sample.accept());
    CHECK(sample.game().quit);
    CHECK(sample.diagnostics().empty());
}

TEST_CASE("menu sample: typed text changes the player name on the main menu") {
    MenuSample sample;
    REQUIRE(sample.load());
    REQUIRE(sample.click("open-settings"));
    CHECK(sample.scroll_panel(400.0F) > 0.0F);
    REQUIRE(sample.click("name"));
    CHECK(sample.focused("name"));
    REQUIRE(sample.type_at_end(" 2"));
    CHECK(sample.player() == "Player One 2");
    REQUIRE(sample.back());
    CHECK(sample.text(sample.find("player")) == "Player: Player One 2");
}

TEST_CASE("menu sample: back with no focus closes the settings, and does nothing on the menu") {
    MenuSample sample;
    REQUIRE(sample.load());
    CHECK(menu_game_back(&sample.game()) == 0);
    CHECK(sample.screen() == "main");
    REQUIRE(sample.click("open-settings"));
    REQUIRE(rkui_set_focus(sample.context(), 0) == RKUI_OK);
    REQUIRE(sample.back());
    CHECK(sample.screen() == "main");
}
