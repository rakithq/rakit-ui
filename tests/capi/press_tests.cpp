// Tests of the press and release events: data-on-press, data-on-release and
// their listeners, and how a press that changes the page stops its click.
#include "binding_fixture.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::CallRecorder;
using rakit::test::InputFixture;
using rakit::test::TestHost;
using rakit::test::TextList;

namespace {

// Buttons of 100 x 40 px in a column, with no gaps.
constexpr std::string_view column_css = "body { margin: 0 }\n"
                                        "button { display: block; width: 100px; height: 40px;"
                                        " border: 0; padding: 0 }\n";

// The attributes of an element that calls a function for each event.
constexpr std::string_view all_events =
    R"x( data-on-press="press()" data-on-release="release()" data-on-click="click()")x";

// Gives the lines of a log as one text, such as "press(), release()".
std::string joined(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += (text.empty() ? "" : ", ") + line;
    }
    return text;
}

// The values of the model of a page, and what its functions do.
struct PageState {
    TextList cards{.texts = {"ace", "king", "ten"}};
    bool shown = true;
    bool off = false;
    std::array<char, 8> hidden{};
    // Runs after the log line of each function and listener, with its name.
    std::function<void(std::string_view)> then;
};

// A document with the functions press, release, click, input, change and
// other, and the model "m" with the values of its state.
class Page : public PageState {
  public:
    Page(TestHost& host, std::string_view html, std::string_view css = {})
        : screen_(host, html, std::string(column_css) + std::string(css),
                  [this](rkui_context* context) {
                      rkui_model model = 0;
                      REQUIRE(rkui_model_create(context, "m", 1, &model) == RKUI_OK);
                      bind_list(context, model, "cards", cards.binding());
                      bind(context, model, "shown", RKUI_BINDING_BOOLEAN, &shown);
                      bind(context, model, "off", RKUI_BINDING_BOOLEAN, &off);
                      bind(context, model, "hidden", RKUI_BINDING_STRING, hidden.data());
                      for (const std::string_view name :
                           {"press", "release", "click", "input", "change", "other"}) {
                          CHECK(rkui_register_function(context, name.data(), name.size(), &run,
                                                       this) == RKUI_OK);
                      }
                  }) {}

    [[nodiscard]] const InputFixture& screen() const noexcept { return screen_; }
    [[nodiscard]] rkui_context* get() const noexcept { return screen_.get(); }
    [[nodiscard]] std::string log() const { return joined(calls_.lines); }
    // The element of the last call.
    [[nodiscard]] rkui_element element() const noexcept { return calls_.element; }
    void update() const { CHECK(rkui_update(get(), 0.0F) == RKUI_OK); }

    // Presses the primary button at a place.
    void press_at(float x_position, float y_position) const {
        (void)screen_.move(x_position, y_position);
        (void)screen_.press();
    }
    void release() const { (void)screen_.release(); }

    void focus(std::string_view element_id) const {
        CHECK(rkui_set_focus(get(), screen_.element(element_id)) == RKUI_OK);
    }
    void accept(bool pressed) const {
        CHECK(rkui_accept(get(), pressed ? 1 : 0, nullptr) == RKUI_OK);
    }

    // Adds a listener that writes `name` and the id of the target to the log.
    void listen(std::string_view element_id, rkui_event_type type, std::string name) {
        listeners_.push_back(Listener{.page = this, .name = std::move(name)});
        rkui_listener listener = 0;
        CHECK(rkui_element_add_listener(get(), screen_.element(element_id), type, &Listener::run,
                                        &listeners_.back(), &listener) == RKUI_OK);
    }

  private:
    struct Listener {
        Page* page;
        std::string name;
        static void run(void* user_data, const rkui_event* event) {
            const auto* self = static_cast<Listener*>(user_data);
            std::array<char, 32> buffer{};
            std::size_t length = 0;
            std::uint32_t has = 0;
            CHECK(rkui_element_get_attribute(self->page->get(), event->target, "id", 2,
                                             buffer.data(), buffer.size(), &length,
                                             &has) == RKUI_OK);
            self->page->calls_.lines.push_back(self->name + " " +
                                               std::string(buffer.data(), length));
            if (self->page->then) {
                self->page->then(self->name);
            }
        }
    };

    static void run(void* user_data, const rkui_call* call) {
        auto* self = static_cast<Page*>(user_data);
        const std::string name(call->name, call->name_length);
        CallRecorder::record(&self->calls_, call);
        if (self->then) {
            self->then(name);
        }
    }

    CallRecorder calls_;
    // The library keeps pointers to the items, and a deque does not move them.
    std::deque<Listener> listeners_;
    InputFixture screen_;
};

std::string button(std::string_view element_id, std::string_view attributes) {
    return R"(<button id=")" + std::string(element_id) + '"' + std::string(attributes) +
           "></button>";
}

// A list of cards that calls each function with the name of the card.
constexpr std::string_view card_list =
    R"x(<div data-model="m"><button data-for="card in cards" data-on-press="press(card)")x"
    R"x( data-on-release="release(card)" data-on-click="click(card)">{{card}}</button></div>)x";

} // namespace

TEST_CASE("press: the pointer calls data-on-press at the press, then data-on-release and "
          "data-on-click at the release") {
    TestHost host;
    const Page page(host, button("a", all_events));

    page.press_at(10.0F, 10.0F);
    CHECK(page.log() == "press()");
    CHECK(page.element() == page.screen().element("a"));

    page.release();
    CHECK(page.log() == "press(), release(), click()");
    CHECK(page.element() == page.screen().element("a"));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("press: the accept button gives the same events on the focused element") {
    TestHost host;
    const Page page(host, button("a", all_events));
    page.focus("a");

    page.accept(true);
    CHECK(page.log() == "press()");
    // A key repeat is not a new press.
    page.accept(true);
    CHECK(page.log() == "press()");

    page.accept(false);
    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: only the primary button gives the events, and once for each press") {
    TestHost host;
    const Page page(host, button("a", all_events));
    (void)page.screen().move(10.0F, 10.0F);

    for (const rkui_pointer_button_id which :
         {RKUI_POINTER_BUTTON_SECONDARY, RKUI_POINTER_BUTTON_MIDDLE}) {
        (void)page.screen().button(which, true);
        (void)page.screen().button(which, false);
    }
    CHECK(page.log().empty());

    (void)page.screen().press();
    (void)page.screen().press();
    page.release();
    page.release();
    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: the function sees the :active state, the focus and the new range value") {
    TestHost host;
    Page page(
        host,
        button("a", all_events) +
            R"x(<input id="r" type="range" data-on-press="other()" data-on-input="press()">)x",
        "button:active { color: #f00 }\n"
        "#r { display: block; margin: 0; width: 100px; height: 20px }");
    std::string color;
    rkui_element focused = 0;
    page.then = [&](std::string_view /*name*/) {
        color = page.screen().computed("a", "color");
        CHECK(rkui_get_focus(page.get(), &focused) == RKUI_OK);
    };

    page.press_at(10.0F, 10.0F);
    CHECK(color == "rgb(255, 0, 0)");
    CHECK(focused == page.screen().element("a"));
    page.release();
    CHECK(color != "rgb(255, 0, 0)");

    page.press_at(90.0F, 50.0F);
    page.release();
    CHECK(page.log() == "press(), release(), click(), press(), other()");
}

TEST_CASE("press: the event goes to the nearest element with the attribute, for each event") {
    TestHost host;
    const Page page(host, R"x(<div data-on-press="press('panel')" data-on-release="other()">)x" +
                              button("a", R"x( data-on-release="release()")x") + "</div>");

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press('panel'), release()");
}

TEST_CASE("press: the arguments have the values of the data-for item") {
    TestHost host;
    const Page page(host, card_list);

    page.press_at(10.0F, 50.0F);
    page.release();

    CHECK(page.log() == "press('king'), release('king'), click('king')");
}

TEST_CASE("press: listeners run from the target up, before the function of the event") {
    TestHost host;
    Page page(host, R"(<div id="panel">)" + button("a", all_events) + "</div>");
    page.listen("panel", RKUI_EVENT_PRESS, "panel press");
    page.listen("a", RKUI_EVENT_PRESS, "own press");
    page.listen("panel", RKUI_EVENT_RELEASE, "panel release");
    page.listen("a", RKUI_EVENT_RELEASE, "own release");
    page.listen("a", RKUI_EVENT_CLICK, "own click");

    page.press_at(10.0F, 10.0F);
    CHECK(page.log() == "own press a, panel press a, press()");
    page.release();

    CHECK(page.log() == "own press a, panel press a, press(), own release a, panel release a, "
                        "release(), own click a, click()");
}

TEST_CASE("press: add listener takes the press and release types and no type after them") {
    TestHost host;
    const Page page(host, button("a", ""));
    const auto add = [&](rkui_event_type type) {
        rkui_listener listener = 0;
        return rkui_element_add_listener(
            page.get(), page.screen().element("a"), type,
            [](void* /*user_data*/, const rkui_event* /*event*/) {}, nullptr, &listener);
    };

    CHECK(RKUI_EVENT_PRESS == 8);
    CHECK(RKUI_EVENT_RELEASE == 9);
    CHECK(add(RKUI_EVENT_PRESS) == RKUI_OK);
    CHECK(add(RKUI_EVENT_RELEASE) == RKUI_OK);
    CHECK(add(RKUI_EVENT_RELEASE + 1) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("press: a press in a disabled button gives no press and no release") {
    TestHost host;
    Page page(host, R"(<div id="panel">)" +
                        button("a", std::string(all_events) + R"( disabled="")") +
                        R"(</div><div data-model="m"><button id="b" disabled="{{off}}")" +
                        std::string(all_events) + "><b>x</b></button></div>");
    page.listen("panel", RKUI_EVENT_PRESS, "panel press");
    page.listen("panel", RKUI_EVENT_RELEASE, "panel release");

    page.press_at(10.0F, 10.0F);
    page.release();
    CHECK(page.log().empty());

    // The button is enabled before the release: the release had no press.
    page.off = true;
    page.update();
    page.press_at(10.0F, 50.0F);
    page.off = false;
    page.update();
    page.release();
    CHECK(page.log() == "click()");
}

TEST_CASE("press: a button that gets disabled during the hold gives the release and no click") {
    TestHost host;
    Page page(host, R"(<div data-model="m"><button id="a" disabled="{{off}}")" +
                        std::string(all_events) + "></button></div>");
    page.then = [&](std::string_view name) {
        if (name == "press") {
            page.off = true;
            page.update();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();
    CHECK(page.log() == "press(), release()");

    page.off = false;
    page.update();
    page.focus("a");
    page.accept(true);
    page.accept(false);
    CHECK(page.log() == "press(), release(), press(), release()");
}

TEST_CASE("press: when the press removes the element, the button-up gives nothing") {
    TestHost host;
    Page page(host, R"(<div data-model="m">)" +
                        button("a", std::string(all_events) + R"( data-if="shown")") +
                        button("b", R"x( data-on-release="other()" data-on-click="other()")x") +
                        "</div>");
    page.then = [&](std::string_view /*name*/) {
        page.shown = false;
        page.update();
    };

    page.press_at(10.0F, 10.0F);
    page.release();
    CHECK(page.log() == "press()");

    page.then = nullptr;
    page.shown = true;
    page.update();
    page.focus("a");
    page.accept(true);
    page.shown = false;
    page.update();
    page.accept(false);
    CHECK(page.log() == "press(), press()");
}

namespace {

// Presses and releases the first card, whose press function takes it out of
// the list. The list changes in the function, or in the update after it.
// Then presses and releases the next card, and gives the log of all calls.
std::string play_first_card(bool with_pointer, bool in_function) {
    TestHost host;
    Page page(host, card_list);
    page.then = [&](std::string_view name) {
        if (name == "press") {
            page.cards.texts.erase(page.cards.texts.begin());
            if (in_function) {
                page.update();
            }
        }
    };
    if (with_pointer) {
        page.press_at(10.0F, 10.0F);
    } else {
        CHECK(rkui_navigate(page.get(), RKUI_NAV_NEXT, nullptr) == RKUI_OK);
        page.accept(true);
    }
    page.update();
    if (with_pointer) {
        page.release();
    } else {
        page.accept(false);
    }
    page.then = nullptr;
    page.press_at(10.0F, 10.0F);
    page.release();
    return page.log();
}

} // namespace

TEST_CASE("press: when the press takes a card out of its list, the next card in its place gets "
          "no release and no click") {
    // The next press works as before.
    constexpr std::string_view expected =
        "press('ace'), press('king'), release('king'), click('king')";
    CHECK(play_first_card(true, true) == expected);
    CHECK(play_first_card(true, false) == expected);
    CHECK(play_first_card(false, true) == expected);
    CHECK(play_first_card(false, false) == expected);
}

TEST_CASE(
    "press: a button-up before the next update goes to the card that the screen still shows") {
    TestHost host;
    Page page(host, card_list);
    page.then = [&](std::string_view name) {
        if (name == "press") {
            page.cards.texts.erase(page.cards.texts.begin());
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press('ace'), release('ace'), click('ace')");
}

TEST_CASE("press: a list that gets its old count back during the hold still stops the click") {
    TestHost host;
    Page page(host, card_list);

    page.press_at(10.0F, 10.0F);
    page.cards.texts.erase(page.cards.texts.begin());
    page.update();
    page.cards.texts.emplace_back("two");
    page.update();
    page.release();

    CHECK(page.log() == "press('ace')");
}

TEST_CASE("press: the card loses :active at the release also when its list changed") {
    TestHost host;
    Page page(
        host,
        R"(<div data-model="m"><button data-for="card in cards" id="{{card}}"></button></div>)",
        "button:active { color: #f00 }");
    CHECK(rkui_navigate(page.get(), RKUI_NAV_NEXT, nullptr) == RKUI_OK);
    page.accept(true);
    CHECK(page.screen().computed("ace", "color") == "rgb(255, 0, 0)");
    page.cards.texts.erase(page.cards.texts.begin());
    page.update();

    page.accept(false);

    CHECK(page.screen().computed("king", "color") == "rgb(0, 0, 0)");
}

TEST_CASE("press: a list that the pressed element is not in does not stop the click") {
    TestHost host;
    Page page(host, button("deal", all_events) + std::string(card_list));
    page.then = [&](std::string_view name) {
        if (name == "press") {
            page.cards.texts.emplace_back("two");
            page.update();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: when the release takes a card out of its list, no card gets a click") {
    TestHost host;
    Page page(host, card_list);
    page.then = [&](std::string_view name) {
        if (name == "release") {
            page.cards.texts.erase(page.cards.texts.begin());
            page.update();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press('ace'), release('ace')");
}

namespace {

// Presses and releases a button whose function `when` unloads the document
// and loads another one with the same button in its place. Gives the log.
std::string change_document(std::string_view when, bool with_pointer) {
    TestHost host;
    Page page(host, button("a", all_events));
    host.files.add("next.html",
                   R"(<link rel="stylesheet" href="menu.css">)" + button("a", all_events));
    page.focus("a");
    page.then = [&](std::string_view name) {
        if (name == when) {
            CHECK(rkui_document_unload(page.get(), page.screen().document()) == RKUI_OK);
            rkui_document next = 0;
            CHECK(rkui_document_load(page.get(), "next.html", 9, &next) == RKUI_OK);
            page.update();
        }
    };
    if (with_pointer) {
        page.press_at(10.0F, 10.0F);
        page.release();
    } else {
        page.accept(true);
        page.accept(false);
    }
    return page.log();
}

} // namespace

TEST_CASE("press: a function can unload the document at the press or at the release") {
    CHECK(change_document("press", true) == "press()");
    CHECK(change_document("press", false) == "press()");
    CHECK(change_document("release", true) == "press(), release()");
    CHECK(change_document("release", false) == "press(), release()");
}

TEST_CASE("press: the release goes to the pressed element also when the pointer left it") {
    TestHost host;
    const Page page(host, button("a", all_events) + button("b", all_events));
    page.press_at(10.0F, 10.0F);

    (void)page.screen().move(10.0F, 50.0F);
    page.release();
    CHECK(page.log() == "press(), release()");
    CHECK(page.element() == page.screen().element("a"));

    page.press_at(10.0F, 10.0F);
    CHECK(rkui_pointer_leave(page.get(), nullptr) == RKUI_OK);
    page.release();
    CHECK(page.log() == "press(), release(), press(), release()");
}

TEST_CASE("press: a focus move during an accept hold stops the click, and the release still "
          "comes at the button-up") {
    TestHost host;
    const Page page(host, button("a", all_events) + button("b", all_events));
    page.focus("a");
    page.accept(true);

    page.focus("b");
    CHECK(page.log() == "press()");
    page.accept(false);

    CHECK(page.log() == "press(), release()");
    CHECK(page.element() == page.screen().element("a"));
}

TEST_CASE("press: another pointer button during the hold stops the click but not the release") {
    TestHost host;
    const Page page(host, button("a", all_events));
    page.press_at(10.0F, 10.0F);

    (void)page.screen().button(RKUI_POINTER_BUTTON_SECONDARY, true);
    (void)page.screen().button(RKUI_POINTER_BUTTON_SECONDARY, false);
    CHECK(page.log() == "press()");
    page.release();

    CHECK(page.log() == "press(), release()");
}

TEST_CASE("press: the pointer and the accept button that are held together each give a release") {
    const std::string html = button("a", R"x( data-on-press="press('a')")x"
                                         R"x( data-on-release="release('a')")x") +
                             button("b", R"x( data-on-press="press('b')")x"
                                         R"x( data-on-release="release('b')")x");
    TestHost host;
    const Page page(host, html);
    page.focus("a");
    page.accept(true);
    page.press_at(10.0F, 50.0F);
    page.accept(false);
    page.release();
    CHECK(page.log() == "press('a'), press('b'), release('a'), release('b')");

    TestHost other_host;
    const Page other(other_host, html);
    other.press_at(10.0F, 50.0F);
    other.focus("a");
    other.accept(true);
    other.release();
    other.accept(false);
    CHECK(other.log() == "press('b'), press('a'), release('b'), release('a')");
}

TEST_CASE("press: the function can end its own press, and the button-up then gives nothing") {
    TestHost host;
    Page page(host, button("a", all_events));
    page.then = [&](std::string_view name) {
        if (name == "press") {
            page.release();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: a new press in the release function does not take the click of the old one") {
    TestHost host;
    Page page(host, button("a", all_events) + button("b", R"x( data-on-press="other()")x"));
    page.then = [&](std::string_view name) {
        if (name == "release") {
            page.press_at(10.0F, 50.0F);
            (void)page.screen().move(10.0F, 10.0F);
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release(), other(), click()");
}

TEST_CASE("press: a text input gets the press of the pointer but not of the accept button") {
    TestHost host;
    const Page page(host, R"(<input id="name" type="text")" + std::string(all_events) + ">",
                    "input { display: block; width: 100px; height: 40px }");

    page.press_at(10.0F, 10.0F);
    page.release();
    CHECK(page.log() == "press(), release(), click()");

    page.accept(true);
    page.accept(false);
    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: a press on a label does not press its form control, and its click does") {
    TestHost host;
    const Page page(host,
                    R"x(<label for="box" data-on-press="press()" data-on-release="release()">)x"
                    R"x(</label><input id="box" type="checkbox" data-on-press="other()")x"
                    R"x( data-on-release="other()" data-on-click="click()">)x",
                    "label { display: block; width: 100px; height: 40px }");

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: the used flags of a press and a release do not change with their functions") {
    for (const bool with_pointer : {true, false}) {
        TestHost host;
        Page page(host, button("a", all_events));
        page.focus("a");
        page.then = [&](std::string_view /*name*/) {
            CHECK(rkui_document_unload(page.get(), page.screen().document()) == RKUI_OK);
        };
        (void)page.screen().move(10.0F, 10.0F);
        std::uint32_t press_used = 7;
        std::uint32_t release_used = 7;
        if (with_pointer) {
            press_used = page.screen().press();
            release_used = page.screen().release();
        } else {
            CHECK(rkui_accept(page.get(), 1, &press_used) == RKUI_OK);
            CHECK(rkui_accept(page.get(), 0, &release_used) == RKUI_OK);
        }

        CHECK(page.log() == "press()");
        CHECK(press_used == 1);
        CHECK(release_used == 1);
    }
}

TEST_CASE("press: a list with a hidden item that changes its count stops the release and click") {
    for (const bool with_pointer : {true, false}) {
        TestHost host;
        Page page(host, R"x(<div data-model="m"><button data-for="card in cards" )x"
                        R"x(data-if="card != hidden" data-on-press="press(card)" )x"
                        R"x(data-on-release="release(card)" data-on-click="click(card)">)x"
                        R"x(</button></div>)x");
        // Two buttons show before and after the press: the nodes stay.
        page.hidden = {"ten"};
        page.update();
        page.then = [&](std::string_view name) {
            if (name == "press") {
                page.cards.texts.erase(page.cards.texts.begin());
                page.hidden = {""};
                page.update();
            }
        };
        if (with_pointer) {
            page.press_at(10.0F, 10.0F);
            page.release();
        } else {
            CHECK(rkui_navigate(page.get(), RKUI_NAV_NEXT, nullptr) == RKUI_OK);
            page.accept(true);
            page.accept(false);
        }

        CHECK(page.log() == "press('ace')");
    }
}

TEST_CASE("press: an item that data-if hides while another one shows in its place is gone") {
    TestHost host;
    Page page(host, R"x(<div data-model="m"><button data-for="card in cards" )x"
                    R"x(data-if="card != hidden" data-on-click="click(card)">Buy</button></div>)x");
    page.hidden = {"king"};
    page.update();
    page.press_at(10.0F, 10.0F);
    page.hidden = {"ace"};
    page.update();
    page.release();
    CHECK(page.log().empty());

    // The buttons look the same, but a new click has the value of its item.
    page.press_at(10.0F, 10.0F);
    page.release();
    CHECK(page.log() == "click('king')");
}

TEST_CASE("press: a list change during the hold stops the click also with only data-on-click") {
    TestHost host;
    Page page(host, R"x(<div data-model="m"><button data-for="card in cards" )x"
                    R"x(data-on-click="click(card)">{{card}}</button></div>)x");

    page.press_at(10.0F, 10.0F);
    page.cards.texts.erase(page.cards.texts.begin());
    page.update();
    page.release();

    CHECK(page.log().empty());
}

TEST_CASE("press: a release function that moves the button away does not lose its click") {
    TestHost host;
    Page page(host,
              R"x(<div data-model="m" data-on-click="other()"><p data-if="shown"></p>)x" +
                  button("a", all_events) + "</div>",
              "p { margin: 0; height: 100px }");
    page.shown = false;
    page.update();
    page.then = [&](std::string_view name) {
        if (name == "release") {
            page.shown = true;
            page.update();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release(), click()");
}

TEST_CASE("press: when the release function removes the element with data-if, no click comes") {
    TestHost host;
    Page page(host, R"x(<div data-model="m" data-on-click="other()">)x" +
                        button("a", std::string(all_events) + R"( data-if="shown")") + "</div>");
    page.then = [&](std::string_view name) {
        if (name == "release") {
            page.shown = false;
            page.update();
        }
    };

    page.press_at(10.0F, 10.0F);
    page.release();

    CHECK(page.log() == "press(), release()");
}

TEST_CASE("press: when the release function removes the element, its parent gets no click") {
    TestHost host;
    Page page(host,
              R"x(<div data-model="m" data-on-click="other()"><p data-if="shown")x"
              R"x( data-on-press="press()" data-on-release="release()"></p>)x" +
                  button("a", "") + "</div>",
              "p { margin: 0; height: 100px }");
    const auto drag_to_button = [&] {
        page.press_at(10.0F, 10.0F);
        (void)page.screen().move(10.0F, 110.0F);
        page.release();
    };
    drag_to_button();
    CHECK(page.log() == "press(), release(), other()");

    page.then = [&](std::string_view name) {
        if (name == "release") {
            page.shown = false;
            page.update();
        }
    };
    drag_to_button();

    CHECK(page.log() == "press(), release(), other(), press(), release()");
}

namespace {

// A range of 100 x 20 px that calls input, change, press, release and click.
constexpr std::string_view range_page =
    R"x(<input id="r" type="range" data-on-input="input()" data-on-change="change()")x"
    R"x( data-on-press="press()" data-on-release="release()" data-on-click="click()">)x";
constexpr std::string_view range_css =
    "#r { display: block; margin: 0; width: 100px; height: 20px }";

} // namespace

TEST_CASE("press: a range gives input before the press, and change before the release") {
    TestHost host;
    const Page page(host, range_page, range_css);

    page.press_at(90.0F, 10.0F);
    CHECK(page.log() == "input(), press()");
    page.release();

    CHECK(page.log() == "input(), press(), change(), release(), click()");
}

TEST_CASE("press: a new press in the change function of a range keeps its own release") {
    TestHost host;
    Page page(host, range_page, range_css);
    page.then = [&](std::string_view name) {
        if (name == "change") {
            page.then = nullptr;
            (void)page.screen().press();
        }
    };

    page.press_at(90.0F, 10.0F);
    page.release();
    CHECK(page.log() == "input(), press(), change(), press(), release(), click()");
    page.release();

    CHECK(page.log() ==
          "input(), press(), change(), press(), release(), click(), release(), click()");
}

TEST_CASE("press: a second press or a release in the input function of a range") {
    TestHost host;
    Page page(host, range_page, range_css);
    page.then = [&](std::string_view name) {
        if (name == "input") {
            (void)page.screen().press();
        }
    };
    page.press_at(90.0F, 10.0F);
    page.release();
    CHECK(page.log() == "input(), press(), change(), release(), click()");

    // The button is up before the press event, so there is no press and no
    // release.
    TestHost other_host;
    Page other(other_host, range_page, range_css);
    other.then = [&](std::string_view name) {
        if (name == "input") {
            other.release();
        }
    };
    other.press_at(90.0F, 10.0F);
    other.release();
    CHECK(other.log() == "input(), change(), click()");
}

TEST_CASE("press: a release and a new press in the input function of a range give one press") {
    TestHost host;
    Page page(host, range_page, range_css);
    page.then = [&](std::string_view name) {
        if (name == "input") {
            page.then = nullptr;
            page.release();
            (void)page.screen().press();
        }
    };

    page.press_at(90.0F, 10.0F);
    CHECK(page.log() == "input(), change(), click(), press()");
    page.release();

    CHECK(page.log() == "input(), change(), click(), press(), release(), click()");
}

namespace {

// Presses and releases a button, and reloads the HTML file in the function
// `when`, or between the press and the release for an empty text.
std::string reload_page(std::string_view when) {
    TestHost host;
    Page page(host, button("a", all_events));
    const auto reload = [&] {
        CHECK(rkui_file_changed(page.get(), "menu.html", 9) == RKUI_OK);
        page.update();
    };
    page.then = [&](std::string_view name) {
        if (name == when) {
            reload();
        }
    };
    page.press_at(10.0F, 10.0F);
    if (when.empty()) {
        reload();
    }
    page.release();
    return page.log();
}

} // namespace

TEST_CASE("press: a reload of the document takes the pressed element away") {
    CHECK(reload_page("") == "press()");
    CHECK(reload_page("press") == "press()");
    CHECK(reload_page("release") == "press(), release()");
}

TEST_CASE("press: data-on-press and data-on-release on html or body give a warning at load") {
    TestHost host;
    const Page page(host, R"x(<html data-on-press="press()"><body data-on-release="release()">)x"
                          R"x(</body></html>)x");

    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:61 data-on-press on html or body has no effect: the UI does not "
          "use the pointer there, so put it on an element that covers the screen\n"
          "warning menu.html:1:93 data-on-release on html or body has no effect: the UI does not "
          "use the pointer there, so put it on an element that covers the screen\n");
    page.press_at(400.0F, 300.0F);
    page.release();
    CHECK(page.log().empty());
}

TEST_CASE("press: a value that is not a call and an unknown event name give a warning at load") {
    TestHost host;
    const Page page(host, R"x(<div data-on-press="1"></div><div data-on-hold="press()"></div>)x");

    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:60 the data-on-press value is not valid: expected a function call, "
          "such as start(1)\n"
          "warning menu.html:1:88 data-on-hold has no effect: the events are data-on-click, "
          "data-on-press, data-on-release, data-on-back, data-on-input, data-on-change and "
          "data-on-animationend\n");
}
