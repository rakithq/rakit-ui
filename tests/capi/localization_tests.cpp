// Tests of localization through the C API: data-l10n text from the lookup
// function of the host, and rkui_set_language.
#include "binding_fixture.hpp"
#include "browser_boxes.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using rakit::test::bind_list;
using rakit::test::bind_text;
using rakit::test::BindingFixture;
using rakit::test::messages;
using rakit::test::read_browser_file;
using rakit::test::same;
using rakit::test::Show;
using rakit::test::TestHost;

namespace {

// The translations of a host: the text of each key in each language, and a
// record of the calls of the lookup function.
class Translations {
  public:
    // Adds the text of `key` in `language`.
    void add(const std::string& language, const std::string& key, const std::string& text) {
        texts_[{language, key}] = text;
    }

    // The C API view of these translations.
    rkui_localization interface() noexcept {
        return rkui_localization{.user_data = this, .lookup = &lookup};
    }

    // Each call so far, as "language:key".
    [[nodiscard]] const std::vector<std::string>& calls() const noexcept { return calls_; }
    void clear_calls() { calls_.clear(); }

    // Sets a function that the lookup calls first, for the tests of what
    // the host can do in the lookup.
    void call_during_lookup(void (*function)(void* user_data), void* user_data) noexcept {
        during_lookup_ = function;
        during_lookup_data_ = user_data;
    }

  private:
    static rkui_result lookup(void* user_data, const char* key, size_t key_length,
                              const char* language, size_t language_length, const char** out_text,
                              size_t* out_text_length) {
        auto* self = static_cast<Translations*>(user_data);
        const std::string language_text(language, language_length);
        const std::string key_text(key, key_length);
        self->calls_.push_back(language_text + ":" + key_text);
        if (self->during_lookup_ != nullptr) {
            self->during_lookup_(self->during_lookup_data_);
        }
        const auto found = self->texts_.find({language_text, key_text});
        if (found == self->texts_.end()) {
            return RKUI_ERROR_INVALID_ARGUMENT;
        }
        *out_text = found->second.data();
        *out_text_length = found->second.size();
        return RKUI_OK;
    }

    std::map<std::pair<std::string, std::string>, std::string> texts_;
    std::vector<std::string> calls_;
    void (*during_lookup_)(void* user_data) = nullptr;
    void* during_lookup_data_ = nullptr;
};

rkui_result set_language(const BindingFixture& screen, std::string_view language) {
    return rkui_set_language(screen.get(), language.data(), language.size());
}

// Sets the language and updates. Gives true when both work.
bool change_language(const BindingFixture& screen, std::string_view language) {
    return set_language(screen, language) == RKUI_OK && screen.update();
}

// The width of the border box of the element with the id after the last
// update.
float width_of(const BindingFixture& screen, std::string_view element_id) {
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    CHECK(rkui_element_get_layout(screen.get(), screen.element(element_id), &layout) == RKUI_OK);
    return layout.border_box.width;
}

// The width of an inline-block span is the width of its text. The fixture
// has no html and body elements, so the div holds the font.
constexpr std::string_view noto_css =
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }\n"
    "div { font-family: Noto Sans; font-size: 20px } span { display: inline-block }";

} // namespace

TEST_CASE("an element with data-l10n shows the text of its key from the lookup function") {
    TestHost host;
    Translations translations;
    translations.add("", "menu.play", "Play");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<button id="play" data-l10n="menu.play">x</button>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("play"), "Play"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("an element with data-l10n shows its key when the host has no lookup function") {
    TestHost host;
    BindingFixture screen(host, R"(<button id="play" data-l10n="menu.play">x</button>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("play"), "menu.play"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("the lookup function gets an empty language before the first set language") {
    TestHost host;
    Translations translations;
    translations.add("", "menu.play", "Play");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="play" data-l10n="menu.play"></p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    // The load and the first update each bind the document.
    REQUIRE(!translations.calls().empty());
    for (const std::string& call : translations.calls()) {
        CHECK(same(call, ":menu.play"));
    }
    CHECK(same(screen.text("play"), "Play"));
}

TEST_CASE("set language changes the data-l10n text and its layout at the next update") {
    TestHost host;
    host.files.add("fonts/NotoSans-Regular.ttf", read_browser_file("fonts/NotoSans-Regular.ttf"));
    Translations translations;
    translations.add("en", "menu.save", "Save");
    translations.add("id", "menu.save", "Simpan permainan");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<div><span id="save" data-l10n="menu.save"></span></div>)",
                          noto_css, Show::boxes);
    REQUIRE(screen.load());
    REQUIRE(change_language(screen, "en"));
    const float english_width = width_of(screen, "save");
    REQUIRE(same(screen.text("save"), "Save"));

    CHECK(set_language(screen, "id") == RKUI_OK);
    // The reads give the state of the last update until the next one.
    CHECK(same(screen.text("save"), "Save"));
    REQUIRE(screen.update());

    CHECK(same(screen.text("save"), "Simpan permainan"));
    CHECK(width_of(screen, "save") > english_width + 50.0F);
    CHECK(same(messages(host), ""));
}

TEST_CASE("set language with the same language gets each data-l10n text again") {
    TestHost host;
    Translations translations;
    translations.add("en", "menu.save", "Save");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="save" data-l10n="menu.save"></p>)");
    REQUIRE(screen.load());
    REQUIRE(change_language(screen, "en"));
    translations.add("en", "menu.save", "Save game");
    translations.clear_calls();

    CHECK(set_language(screen, "en") == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(translations.calls() == std::vector<std::string>{"en:menu.save"});
    CHECK(same(screen.text("save"), "Save game"));
}

TEST_CASE("an update with no changes calls no lookup and allocates nothing") {
    TestHost host;
    Translations translations;
    translations.add("en", "menu.save", "Save");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="save" data-l10n="menu.save"></p>)");
    REQUIRE(screen.load());
    REQUIRE(change_language(screen, "en"));
    // A language change that gives the same texts also ends with no change.
    REQUIRE(change_language(screen, "en"));
    translations.clear_calls();
    const std::size_t before = host.allocator.total_allocations();

    REQUIRE(screen.update());

    CHECK(host.allocator.total_allocations() == before);
    CHECK(translations.calls().empty());
}

TEST_CASE("a key that the lookup function does not find shows the key with one warning") {
    TestHost host;
    Translations translations;
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="gone" data-l10n="menu.gone"></p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::string warning = "warning screen.html:1:66 the lookup function has no text for the "
                                "localization key 'menu.gone': the element shows the key\n";
    CHECK(same(screen.text("gone"), "menu.gone"));
    CHECK(same(messages(host), warning));
}

TEST_CASE("the warning of a missing key comes again only after the key had a text") {
    TestHost host;
    Translations translations;
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="gone" data-l10n="menu.gone"></p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::string warning = "warning screen.html:1:66 the lookup function has no text for the "
                                "localization key 'menu.gone': the element shows the key\n";

    REQUIRE(change_language(screen, "en"));
    CHECK(same(messages(host), warning));
    translations.add("en", "menu.gone", "Gone");
    REQUIRE(change_language(screen, "en"));
    CHECK(same(screen.text("gone"), "Gone"));
    REQUIRE(change_language(screen, "id"));
    CHECK(same(messages(host), warning + warning));
}

TEST_CASE("data-l10n text replaces all children of the element, with a warning for child "
          "elements") {
    TestHost host;
    Translations translations;
    translations.add("", "menu.play", "Play");
    host.localization = translations.interface();
    BindingFixture screen(host,
                          R"(<p id="play" data-l10n="menu.play">Start <b id="inner">now</b></p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("play"), "Play"));
    rkui_element inner = 7;
    CHECK(rkui_document_find_element_by_id(screen.get(), screen.document(), "inner", 5, &inner) ==
          RKUI_OK);
    CHECK(inner == 0);
    CHECK(same(messages(host), "warning screen.html:1:66 the text of data-l10n replaces the "
                               "children of the element: its child elements do not show\n"));
}

TEST_CASE("a text from set text wins over data-l10n") {
    TestHost host;
    Translations translations;
    translations.add("", "menu.play", "Play");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="play" data-l10n="menu.play">x</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(rkui_element_set_text(screen.get(), screen.element("play"), "Ready", 5) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("play"), "Ready"));
    REQUIRE(change_language(screen, "en"));

    CHECK(same(screen.text("play"), "Ready"));
}

TEST_CASE("a data-l10n key with a binding uses the value of the model") {
    TestHost host;
    Translations translations;
    translations.add("", "level.easy", "Easy");
    translations.add("", "level.hard", "Hard");
    host.localization = translations.interface();
    BindingFixture screen(host,
                          R"(<p id="level" data-model="game" data-l10n="level.{{level}}"></p>)");
    const rkui_model game = screen.model("game");
    const char* easy = "easy";
    const char* hard = "hard";
    bind_text(screen.get(), game, "level", easy);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("level"), "Easy"));

    bind_text(screen.get(), game, "level", hard);
    REQUIRE(screen.update());
    CHECK(same(screen.text("level"), "Hard"));
    CHECK(same(messages(host), ""));

    const char* nightmare = "nightmare";
    bind_text(screen.get(), game, "level", nightmare);
    REQUIRE(screen.update());
    CHECK(same(screen.text("level"), "level.nightmare"));
}

TEST_CASE("set attribute changes the data-l10n key of an element") {
    TestHost host;
    Translations translations;
    translations.add("", "status.off", "Off");
    translations.add("", "status.on", "On");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="status" data-l10n="status.off"></p><p id="new">x</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(rkui_element_set_attribute(screen.get(), screen.element("status"), "data-l10n", 9,
                                     "status.on", 9) == RKUI_OK);
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("new"), "data-l10n", 9,
                                     "status.none", 11) == RKUI_OK);
    REQUIRE(screen.update());

    CHECK(same(screen.text("status"), "On"));
    // A key from code is not in the file, so a missing key gives no
    // warning for the author of the file.
    CHECK(same(screen.text("new"), "status.none"));
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("status"), "data-l10n", 9,
                                     "status.gone", 11) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("status"), "status.gone"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("an element with an empty or removed data-l10n key keeps its children") {
    TestHost host;
    Translations translations;
    translations.add("", "status.on", "On");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="status" data-l10n="status.on">x</p><p id="new">x</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(same(screen.text("status"), "On"));

    CHECK(rkui_element_set_attribute(screen.get(), screen.element("new"), "data-l10n", 9, " ", 1) ==
          RKUI_OK);
    CHECK(rkui_element_remove_attribute(screen.get(), screen.element("status"), "data-l10n", 9) ==
          RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("new"), "x"));
    CHECK(same(screen.text("status"), "x"));
}

TEST_CASE("each data-for copy gets the text of its own key") {
    TestHost host;
    Translations translations;
    translations.add("", "slot.a", "Slot A");
    translations.add("", "slot.b", "Slot B");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<div id="list" data-model="m"><p data-for="slot in slots" )"
                                R"(data-l10n="slot.{{slot.name}}"></p></div>)");
    rakit::test::SlotList slots{.names = {"a", "b"}, .levels = {1, 2}};
    bind_list(screen.get(), screen.model("m"), "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("list"), "Slot ASlot B"));
}

TEST_CASE("data-l10n in a template and in the content of a slot works in each use") {
    TestHost host;
    Translations translations;
    translations.add("en", "row.label", "Volume");
    translations.add("id", "row.label", "Volume suara");
    translations.add("en", "row.hint", "Loud");
    translations.add("id", "row.hint", "Keras");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<template id="setting-row"><p data-l10n="row.label"></p>)"
                                R"(<slot></slot></template>)"
                                R"(<setting-row id="a"><b data-l10n="row.hint"></b></setting-row>)"
                                R"(<setting-row id="b"></setting-row>)");
    REQUIRE(screen.load());
    REQUIRE(change_language(screen, "en"));
    CHECK(same(screen.text("a"), "VolumeLoud"));
    CHECK(same(screen.text("b"), "Volume"));

    REQUIRE(change_language(screen, "id"));

    CHECK(same(screen.text("a"), "Volume suaraKeras"));
    CHECK(same(screen.text("b"), "Volume suara"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("the text of a lookup that is not valid UTF-8 shows U+FFFD with a warning") {
    TestHost host;
    Translations translations;
    translations.add("", "menu.bad",
                     "A\xFF"
                     "B");
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="bad" data-l10n="menu.bad"></p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("bad"), "A\xEF\xBF\xBD"
                                   "B"));
    CHECK(same(messages(host), "warning screen.html:1:65 the text of the localization key "
                               "'menu.bad' is not valid UTF-8: each bad byte shows as U+FFFD\n"));
}

TEST_CASE("data-l10n gives a warning when it is empty or on an input") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="empty" data-l10n=" ">x</p><input data-l10n="a">)"
                                R"(<input id="box" type="checkbox" data-l10n="b">)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("empty"), "x"));
    CHECK(same(screen.text("box"), ""));
    CHECK(same(messages(host),
               "warning screen.html:1:67 the data-l10n value is empty: the element keeps its "
               "children\n"
               "warning screen.html:1:93 data-l10n has no effect on an input element\n"
               "warning screen.html:1:139 data-l10n has no effect on an input element\n"));
}

TEST_CASE("set language rejects a language that is empty or longer than 64 bytes") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-l10n="k"></p>)");
    REQUIRE(screen.load());

    CHECK(set_language(screen, "") == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_language(screen, std::string(65, 'a')) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_language(screen, std::string(64, 'a')) == RKUI_OK);
    CHECK(rkui_set_language(nullptr, "en", 2) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_language(screen.get(), nullptr, 2) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("the lookup function cannot change the context") {
    TestHost host;
    Translations translations;
    host.localization = translations.interface();
    BindingFixture screen(host, R"(<p id="a" data-l10n="k"></p>)");
    std::vector<rkui_result> results;
    struct During {
        rkui_context* context;
        std::vector<rkui_result>* results;
    } during{.context = screen.get(), .results = &results};
    translations.call_during_lookup(
        [](void* user_data) {
            const auto* data = static_cast<const During*>(user_data);
            data->results->push_back(rkui_set_language(data->context, "id", 2));
        },
        &during);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    REQUIRE(!results.empty());
    for (const rkui_result result : results) {
        CHECK(result == RKUI_ERROR_BUSY);
    }
}

TEST_CASE("a lookup that gives a null text shows no text") {
    TestHost host;
    host.localization.lookup = [](void* /*user_data*/, const char* /*key*/, size_t /*key_length*/,
                                  const char* /*language*/, size_t /*language_length*/,
                                  const char** out_text, size_t* out_text_length) -> rkui_result {
        *out_text = nullptr;
        *out_text_length = 3;
        return RKUI_OK;
    };
    BindingFixture screen(host, R"(<p id="none" data-l10n="menu.none">x</p>)");
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(same(screen.text("none"), ""));
    CHECK(same(messages(host), ""));
}
