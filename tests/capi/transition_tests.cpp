#include "draw_list_text.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

using rakit::test::draw_list_text;
using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The four transition longhands of an element, in one line, as the computed
// values of a browser.
std::string transition_values(const InputFixture& screen, std::string_view element_id) {
    return "P[" + screen.computed(element_id, "transition-property") + "] D[" +
           screen.computed(element_id, "transition-duration") + "] T[" +
           screen.computed(element_id, "transition-timing-function") + "] L[" +
           screen.computed(element_id, "transition-delay") + "]";
}

// Moves the time forward by `seconds` with one update.
void step(const InputFixture& screen, float seconds) {
    CHECK(rkui_update(screen.get(), seconds) == RKUI_OK);
}

// A button whose :hover style changes the background color in 1 s with a
// linear timing function.
constexpr std::string_view hover_html = R"(<div id="play"></div>)";
constexpr std::string_view hover_css =
    "#play { width: 100px; height: 50px; background-color: #000; "
    "transition: background-color 1s linear }\n"
    "#play:hover { background-color: #fff }";

// Adds or removes a class of the element with the id `element_id`. The
// change shows at the next update.
void set_class(const InputFixture& screen, std::string_view element_id, std::string_view name,
               bool add) {
    const rkui_element element = screen.element(element_id);
    CHECK((add ? rkui_element_add_class(screen.get(), element, name.data(), name.size())
               : rkui_element_remove_class(screen.get(), element, name.data(), name.size())) ==
          RKUI_OK);
}

} // namespace

// The expected values come from getComputedStyle in Chrome 158.
TEST_CASE("the transition properties give their computed values as in a browser") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="a"></div><div id="b"></div><div id="c"></div><div id="d"></div>)"
        R"(<div id="e"></div><div id="f"></div>)",
        "#a { transition: opacity 250ms ease-in 0.1s, width 2s steps(4), color 1s "
        "cubic-bezier(0.1, 0.2, 0.3, 1.5) -1s, foo 1s linear(0, 0.25 25% 50%, 1) }\n"
        "#b { transition-property: all; transition-duration: 1s }\n"
        "#c { transition: none }\n"
        "#e { transition: 1s, opacity }\n"
        "#f { transition-timing-function: step-start, step-end, steps(3, jump-both), "
        "steps(2, start), linear(0, 1), linear(0.2, 0.8 70%) }");
    REQUIRE(screen.ok());

    CHECK(transition_values(screen, "a") ==
          "P[opacity, width, color, foo] D[0.25s, 2s, 1s, 1s] T[ease-in, steps(4), "
          "cubic-bezier(0.1, 0.2, 0.3, 1.5), linear(0 0%, 0.25 25%, 0.25 50%, 1 100%)] "
          "L[0.1s, 0s, -1s, 0s]");
    CHECK(transition_values(screen, "b") == "P[all] D[1s] T[ease] L[0s]");
    CHECK(transition_values(screen, "c") == "P[none] D[0s] T[ease] L[0s]");
    CHECK(transition_values(screen, "d") == "P[all] D[0s] T[ease] L[0s]");
    CHECK(transition_values(screen, "e") == "P[all, opacity] D[1s, 0s] T[ease, ease] L[0s, 0s]");
    CHECK(transition_values(screen, "f") ==
          "P[all] D[0s] T[steps(1, start), steps(1), steps(3, jump-both), steps(2, start), "
          "linear(0 0%, 1 100%), linear(0.2 0%, 0.8 70%)] L[0s]");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a transition value that a browser does not accept gives a warning and no transition") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="a"></div><div id="b"></div><div id="c"></div>)"
                              R"(<div id="d"></div><div id="e"></div><div id="f"></div>)"
                              R"(<div id="g"></div><div id="h"></div><div id="i"></div>)",
                              "#a { transition-duration: 0 }\n"
                              "#b { transition: none, opacity 1s }\n"
                              "#c { transition-property: initial, opacity }\n"
                              "#d { transition-timing-function: steps(1, jump-none) }\n"
                              "#e { transition-timing-function: linear(0) }\n"
                              "#f { transition-timing-function: cubic-bezier(1.5, 0, 0, 1) }\n"
                              "#g { transition-duration: -1s }\n"
                              "#h { transition: opacity 1s 2s 3s }\n"
                              "#i { transition: opacity 1s, }");
    REQUIRE(screen.ok());

    for (const char* element_id : {"a", "b", "c", "d", "e", "f", "g", "h", "i"}) {
        CHECK(transition_values(screen, element_id) == "P[all] D[0s] T[ease] L[0s]");
    }
    const std::string timing = "' of 'transition-timing-function' is not supported: use timing "
                               "functions such as ease, linear, cubic-bezier(), steps() or "
                               "linear() with up to 128 points, separated by commas\n";
    const std::string shorthand = "' of 'transition' is not supported: use transitions of a "
                                  "property, a duration, a timing function and a delay, "
                                  "separated by commas\n";
    const std::string duration = "' of 'transition-duration' is not supported: use times of 0 or "
                                 "more in s or ms, separated by commas\n";
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1:27 the value '0" + duration +
              "warning menu.css:2:18 the value 'none, opacity 1s" + shorthand +
              "warning menu.css:3:27 the value 'initial, opacity' of 'transition-property' is not "
              "supported: use none, all, or property names separated by commas\n"
              "warning menu.css:4:34 the value 'steps(1, jump-none)" +
              timing + "warning menu.css:5:34 the value 'linear(0)" + timing +
              "warning menu.css:6:34 the value 'cubic-bezier(1.5, 0, 0, 1)" + timing +
              "warning menu.css:7:27 the value '-1s" + duration +
              "warning menu.css:8:18 the value 'opacity 1s 2s 3s" + shorthand +
              "warning menu.css:9:18 the value 'opacity 1s," + shorthand);
}

TEST_CASE("a transition value with var() keeps its items after the substitution") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="top"><div id="a"></div></div>)",
                              "#top { --time: 250ms; --curve: steps(2, start) }\n"
                              "#a { transition: opacity var(--time) var(--curve), width 1s; "
                              "transition-delay: var(--time) }");
    REQUIRE(screen.ok());

    CHECK(transition_values(screen, "a") ==
          "P[opacity, width] D[0.25s, 1s] T[steps(2, start), ease] L[0.25s]");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a hover starts a transition whose values follow the time that the updates give") {
    TestHost host;
    const InputFixture screen(host, hover_html, hover_css);
    REQUIRE(screen.ok());

    CHECK(screen.move(20.0F, 20.0F) == 1);
    // The update that finds the change starts the transition at time 0.
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
    step(screen, 0.25F);
    CHECK(screen.computed("play", "background-color") == "rgb(64, 64, 64)");
    step(screen, 0.25F);
    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");
    step(screen, 0.5F);
    CHECK(screen.computed("play", "background-color") == "rgb(255, 255, 255)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("an update with no time holds the values of a transition") {
    TestHost host;
    const InputFixture screen(host, hover_html, hover_css);
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");

    for (int frame = 0; frame < 10; ++frame) {
        step(screen, 0.0F);
    }

    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");
    step(screen, 0.25F);
    CHECK(screen.computed("play", "background-color") == "rgb(191, 191, 191)");
}

TEST_CASE("a transition back to its start before its end is shorter by the part that it ran") {
    TestHost host;
    const InputFixture screen(host, hover_html, hover_css);
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");

    // Back to the start from the current value, in half the time.
    CHECK(screen.move(20.0F, 300.0F) == 0);
    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");
    step(screen, 0.25F);
    CHECK(screen.computed("play", "background-color") == "rgb(64, 64, 64)");
    step(screen, 0.25F);
    CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
}

TEST_CASE("a new target during a transition starts a new transition from the current value") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)",
                              "#box { width: 100px; height: 10px; transition: width 1s linear }\n"
                              "#box.wide { width: 200px }\n"
                              "#box.wider { width: 300px }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "wide", true);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "150px");

    set_class(screen, "box", "wider", true);
    step(screen, 0.0F);
    CHECK(screen.computed("box", "width") == "150px");
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "225px");
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "300px");
}

TEST_CASE("transition timing functions, delays and steps give the values of a browser") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="eased"></div><div id="later"></div><div id="early"></div>)"
        R"(<div id="stepped"></div>)",
        "div { opacity: 1 }\n"
        "#eased { transition: opacity 1s ease }\n"
        "#later { transition: opacity 1s linear 0.5s }\n"
        "#early { transition: opacity 1s linear -0.5s }\n"
        "#stepped { transition: opacity 1s steps(4) }\n"
        "div.gone { opacity: 0 }");
    REQUIRE(screen.ok());
    for (const char* element_id : {"eased", "later", "early", "stepped"}) {
        set_class(screen, element_id, "gone", true);
    }
    step(screen, 0.0F);
    CHECK(screen.computed("later", "opacity") == "1");
    CHECK(screen.computed("early", "opacity") == "0.5");

    step(screen, 0.25F);

    CHECK(screen.computed("eased", "opacity") == "0.591489");
    CHECK(screen.computed("later", "opacity") == "1");
    CHECK(screen.computed("early", "opacity") == "0.25");
    CHECK(screen.computed("stepped", "opacity") == "0.75");
    step(screen, 0.5F);
    CHECK(screen.computed("later", "opacity") == "0.75");
    CHECK(screen.computed("early", "opacity") == "0");
    CHECK(screen.computed("stepped", "opacity") == "0.25");
}

TEST_CASE("a transition of a length goes from px to a percentage through a mix of both") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="frame"><div id="box"></div></div>)",
                              "#frame { width: 400px }\n"
                              "#box { width: 100px; height: 10px; padding-left: 10px; "
                              "transition: width 1s linear, padding-left 1s linear }\n"
                              "#box.half { width: 50%; padding-left: 10% }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "half", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("box", "width") == "150px");
    CHECK(screen.computed("box", "padding-left") == "25px");
    CHECK(screen.layout("box").border_box.width == 175.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "200px");
}

TEST_CASE("a transition of transform lists with other functions mixes them as a matrix") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="same"></div><div id="other"></div>)",
        "div { width: 100px; height: 10px; transition: transform 1s linear }\n"
        "#same { transform: translate(0px, 0px) rotate(0deg) }\n"
        "#same.on { transform: translate(40px, 10%) rotate(90deg) }\n"
        "#other { transform: scale(1) }\n"
        "#other.on { transform: rotate(10deg) scale(1.1) }");
    REQUIRE(screen.ok());
    set_class(screen, "same", "on", true);
    set_class(screen, "other", "on", true);
    step(screen, 0.0F);

    step(screen, 0.25F);

    CHECK(screen.computed("same", "transform") == "translate(10px, 2.5%) rotate(22.5deg)");
    CHECK(screen.computed("other", "transform") ==
          "matrix(1.02402, 0.0447099, -0.0447099, 1.02402, 0, 0)");
    step(screen, 0.75F);
    CHECK(screen.computed("other", "transform") == "rotate(10deg) scale(1.1, 1.1)");
}

TEST_CASE("an element with display none has no transitions, and display none stops them") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)",
                              "#box { width: 100px; height: 10px; transition: width 1s linear }\n"
                              "#box.wide { width: 200px }\n"
                              "#box.hidden { display: none }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "wide", true);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "150px");

    set_class(screen, "box", "hidden", true);
    step(screen, 0.0F);
    CHECK(screen.computed("box", "width") == "200px");
    set_class(screen, "box", "wide", false);
    step(screen, 0.25F);
    CHECK(screen.computed("box", "width") == "100px");
    // The element shows again with its new value: it had no box before.
    set_class(screen, "box", "hidden", false);
    set_class(screen, "box", "wide", true);
    step(screen, 0.0F);
    CHECK(screen.computed("box", "width") == "200px");
}

TEST_CASE("children that inherit a color get the values of the transition of their parent") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="menu"><p id="plain">Play</p><p id="own">Quit</p></div>)",
                              "#menu { color: #000; transition: color 1s linear }\n"
                              "#menu.lit { color: #fff }\n"
                              "#own { color: #f00 }");
    REQUIRE(screen.ok());
    set_class(screen, "menu", "lit", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("menu", "color") == "rgb(128, 128, 128)");
    CHECK(screen.computed("plain", "color") == "rgb(128, 128, 128)");
    CHECK(screen.computed("own", "color") == "rgb(255, 0, 0)");
}

TEST_CASE("a transition of font-size changes the em lengths of the element and its children") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="title"><div id="inner"></div></div>)",
                              "#title { font-size: 10px; padding-left: 2em; "
                              "transition: font-size 1s linear }\n"
                              "#title.big { font-size: 20px }\n"
                              "#inner { padding-left: 1em }");
    REQUIRE(screen.ok());
    set_class(screen, "title", "big", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("title", "font-size") == "15px");
    CHECK(screen.computed("title", "padding-left") == "30px");
    CHECK(screen.computed("inner", "padding-left") == "15px");
    step(screen, 0.5F);
    CHECK(screen.computed("inner", "padding-left") == "20px");
}

TEST_CASE("a transition of all properties and of a shorthand name changes each longhand") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="a"></div><div id="b"></div>)",
        "#a { margin-top: 0px; display: block; transition: all 1s linear }\n"
        "#b { margin-top: 0px; margin-left: 0px; "
        "transition: margin 1s linear, margin-left 0s }\n"
        "#a.on, #b.on { margin-top: 20px; margin-left: 20px; display: flex }");
    REQUIRE(screen.ok());
    set_class(screen, "a", "on", true);
    set_class(screen, "b", "on", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("a", "margin-top") == "10px");
    // A property with no transition changes at once.
    CHECK(screen.computed("a", "display") == "flex");
    CHECK(screen.computed("b", "margin-top") == "10px");
    CHECK(screen.computed("b", "margin-left") == "20px");
}

TEST_CASE("shadow lists of other lengths and a position from the right side mix as in a browser") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)",
                              "#box { width: 100px; height: 10px; box-shadow: 0px 0px 0px #000; "
                              "background-position: right 10px top 0px; "
                              "transition: box-shadow 1s linear, background-position 1s linear }\n"
                              "#box.on { box-shadow: 10px 20px 4px #fff, 2px 2px 2px #f00; "
                              "background-position: 0% 0% }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "on", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("box", "box-shadow") ==
          "rgb(128, 128, 128) 5px 10px 2px 0px, rgba(255, 0, 0, 0.5) 1px 1px 1px 0px");
    CHECK(screen.computed("box", "background-position") == "calc(50% - 5px) 0px");
}

TEST_CASE("a viewport change that changes a value starts its transition") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)",
                              "#box { width: 50vw; height: 10px; transition: width 1s linear }");
    REQUIRE(screen.ok());
    CHECK(screen.computed("box", "width") == "400px");
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(rkui_viewport);
    viewport.width = 400.0F;
    viewport.height = 600.0F;
    REQUIRE(rkui_set_viewport(screen.get(), &viewport) == RKUI_OK);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("box", "width") == "300px");
}

namespace {

// Records each transition end event as "target-id property elapsed" with
// the id of the target element, and the element of the listener.
struct EndRecorder {
    const InputFixture* screen = nullptr;
    std::vector<std::string> lines;
    rkui_element current = 0;

    static void record(void* user_data, const rkui_event* event) {
        auto* self = static_cast<EndRecorder*>(user_data);
        REQUIRE(event->struct_size >= sizeof(rkui_event));
        std::array<char, 64> target_id{};
        std::size_t length = 0;
        std::uint32_t found = 0;
        CHECK(rkui_element_get_attribute(self->screen->get(), event->target, "id", 2,
                                         target_id.data(), target_id.size(), &length,
                                         &found) == RKUI_OK);
        std::array<char, 32> elapsed{};
        std::snprintf(elapsed.data(), elapsed.size(), "%g",
                      static_cast<double>(event->elapsed_time));
        self->lines.push_back(std::string(target_id.data(), length) + " " +
                              std::string(event->property_name, event->property_name_length) + " " +
                              elapsed.data());
        self->current = event->current_element;
    }
};

} // namespace

TEST_CASE("the end of a transition gives a transition end event that goes up to the parents") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="menu"><div id="play"></div></div>)",
        "#play { width: 100px; height: 50px; background-color: #000; opacity: 1; "
        "transition: background-color 1s linear, opacity 0.5s linear 0.25s }\n"
        "#play:hover { background-color: #fff; opacity: 0.5 }");
    REQUIRE(screen.ok());
    EndRecorder ends{.screen = &screen, .lines = {}, .current = 0};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("menu"),
                                      RKUI_EVENT_TRANSITION_END, &EndRecorder::record, &ends,
                                      &listener) == RKUI_OK);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);

    step(screen, 0.5F);
    CHECK(ends.lines.empty());
    step(screen, 0.25F);
    CHECK(ends.lines.size() == 1);
    CHECK(ends.lines.at(0) == "play opacity 0.5");
    CHECK(ends.current == screen.element("menu"));
    step(screen, 0.25F);
    REQUIRE(ends.lines.size() == 2);
    CHECK(ends.lines.at(1) == "play background-color 1");
    // A transition that stops before its end gives no event.
    CHECK(screen.move(20.0F, 300.0F) == 0);
    step(screen, 0.0F);
    step(screen, 0.1F);
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);
    CHECK(ends.lines.size() == 2);
}

TEST_CASE("a frame of a running paint transition makes a new draw list with no allocation") {
    TestHost host;
    const InputFixture screen(host, hover_html, hover_css);
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);
    step(screen, 0.1F);
    const std::size_t allocations = host.allocator.total_allocations();

    step(screen, 0.1F);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(screen.get(), &draw_list) == RKUI_OK);

    CHECK(draw_list.changed == 1);
    CHECK(host.allocator.total_allocations() == allocations);
    step(screen, 0.0F);
    REQUIRE(rkui_render(screen.get(), &draw_list) == RKUI_OK);
    CHECK(draw_list.changed == 0);
}

TEST_CASE("a transition follows its element when a binding changes the nodes before it") {
    TestHost host;
    std::uint8_t top = 0;
    rkui_model model = 0;
    const InputFixture screen(
        host, R"(<div data-model="menu"><p data-if="top">Top</p><div id="play"></div></div>)",
        "p { height: 0px; margin: 0px }\n"
        "#play { width: 100px; height: 50px; background-color: #000; "
        "transition: background-color 1s linear }\n"
        "#play:hover { background-color: #fff }",
        [&](rkui_context* context) {
            REQUIRE(rkui_model_create(context, "menu", 4, &model) == RKUI_OK);
            rkui_binding binding{};
            binding.struct_size = sizeof(rkui_binding);
            binding.type = RKUI_BINDING_BOOLEAN;
            binding.data = &top;
            REQUIRE(rkui_model_bind(context, model, "top", 3, &binding) == RKUI_OK);
        });
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");

    top = 1;
    REQUIRE(rkui_model_mark_dirty(screen.get(), model, nullptr, 0) == RKUI_OK);
    step(screen, 0.25F);

    CHECK(screen.computed("play", "background-color") == "rgb(191, 191, 191)");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("transition inherit takes the transition values of a parent that uses var()") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="p"><div id="c"></div></div>)",
                              "#p { --time: 1s; transition: opacity var(--time) linear }\n"
                              "#c { transition: inherit }");
    REQUIRE(screen.ok());

    CHECK(transition_values(screen, "c") == "P[opacity] D[1s] T[linear] L[0s]");
}

TEST_CASE("a currentcolor value follows the color transition and has no transition of its own") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="menu"><div id="e"></div><div id="cur"></div></div>)",
                              "#menu { color: #000 }\n"
                              "#e { color: #000; width: 10px; height: 10px; border: 1px solid; "
                              "box-shadow: 1px 1px currentcolor; text-shadow: 1px 1px; "
                              "transition: all 1s linear, color 2s linear }\n"
                              "#e.on { color: #fff }\n"
                              "#menu.on { color: #fff; transition: color 1s linear }\n"
                              "#cur { color: currentcolor }");
    REQUIRE(screen.ok());
    EndRecorder ends{.screen = &screen, .lines = {}, .current = 0};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("menu"),
                                      RKUI_EVENT_TRANSITION_END, &EndRecorder::record, &ends,
                                      &listener) == RKUI_OK);
    set_class(screen, "e", "on", true);
    set_class(screen, "menu", "on", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("e", "color") == "rgb(64, 64, 64)");
    CHECK(screen.computed("e", "border-top-color") == "rgb(64, 64, 64)");
    CHECK(screen.computed("e", "box-shadow") == "rgb(64, 64, 64) 1px 1px 0px 0px");
    CHECK(screen.computed("e", "text-shadow") == "rgb(64, 64, 64) 1px 1px 0px");
    // A child with color: currentcolor takes the color of its parent.
    CHECK(screen.computed("cur", "color") == "rgb(128, 128, 128)");
    step(screen, 1.5F);
    REQUIRE(ends.lines.size() == 2);
    CHECK(ends.lines.at(0) == "menu color 1");
    CHECK(ends.lines.at(1) == "e color 2");
}

TEST_CASE("a transition past its end values keeps paddings and gaps of 0 or more") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="frame"><div id="box"><div id="a"></div>)"
                              R"(<div id="b"></div></div></div>)",
                              "#frame { width: 400px }\n"
                              "#box { display: flex; height: 10px; padding-left: 10px; "
                              "column-gap: 10px; transition: padding-left 1s "
                              "cubic-bezier(0.5, -1.5, 0.5, 2.5), column-gap 1s "
                              "cubic-bezier(0.5, -1.5, 0.5, 2.5) }\n"
                              "#box.on { padding-left: 50%; column-gap: 50% }\n"
                              "#a, #b { width: 10px; height: 10px }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "on", true);
    step(screen, 0.0F);

    step(screen, 0.2F);

    CHECK(screen.computed("box", "padding-left") == "0px");
    CHECK(screen.layout("b").border_box.x == screen.layout("a").border_box.x + 10.0F);
}

TEST_CASE("an update that has no memory for a transition end event fails and gives it later") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="menu"><div id="play"></div></div>)",
        "#play { width: 10px; height: 10px; opacity: 1; transition: opacity 0.5s linear }\n"
        "#play.on { opacity: 0 }");
    REQUIRE(screen.ok());
    EndRecorder ends{.screen = &screen, .lines = {}, .current = 0};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("menu"),
                                      RKUI_EVENT_TRANSITION_END, &EndRecorder::record, &ends,
                                      &listener) == RKUI_OK);
    set_class(screen, "play", "on", true);
    step(screen, 0.0F);
    step(screen, 0.25F);

    host.allocator.fail_after(0);
    CHECK(rkui_update(screen.get(), 0.5F) == RKUI_ERROR_OUT_OF_MEMORY);
    host.allocator.fail_after(1000000);
    step(screen, 0.0F);

    REQUIRE(ends.lines.size() == 1);
    CHECK(ends.lines.at(0) == "play opacity 0.5");
}

TEST_CASE("an update that has no memory for the start of a transition fails, never shows its end") {
    for (std::size_t allowed = 0; allowed < 64; ++allowed) {
        TestHost host;
        const InputFixture screen(host, hover_html, hover_css);
        REQUIRE(screen.ok());
        CHECK(screen.move(20.0F, 20.0F) == 1);

        host.allocator.fail_after(allowed);
        const rkui_result result = rkui_update(screen.get(), 0.0F);
        host.allocator.fail_after(1000000);

        std::array<char, 64> buffer{};
        std::size_t length = 0;
        REQUIRE(rkui_element_get_computed_style(screen.get(), screen.element("play"),
                                                "background-color", 16, buffer.data(),
                                                buffer.size(), &length) == RKUI_OK);
        if (result == RKUI_OK) {
            CHECK(std::string(buffer.data(), length) == "rgb(0, 0, 0)");
        } else {
            CHECK(result == RKUI_ERROR_OUT_OF_MEMORY);
        }
        step(screen, 0.0F);
        CHECK(screen.computed("play", "background-color") == "rgb(0, 0, 0)");
    }
}

TEST_CASE(
    "background follows a color transition, and a transition of background changes its color") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="e"></div><div id="g"></div><div id="h"></div>)",
        "#e { color: #000; background: none currentcolor 0 0; transition: color 1s linear }\n"
        "#e.on { color: #fff }\n"
        "#g { color: #000; transition: color 1s linear; "
        "background: linear-gradient(currentcolor, red) #00f }\n"
        "#g.on { color: #fff }\n"
        "#h { background: #000 0 0; transition: background 1s linear }\n"
        "#h.on { background: #fff 10px 20px }");
    REQUIRE(screen.ok());
    for (const std::string_view element : {"e", "g", "h"}) {
        set_class(screen, element, "on", true);
    }
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("e", "background-color") == "rgb(128, 128, 128)");
    // currentcolor in the gradient is not the color of the background.
    CHECK(screen.computed("g", "background-color") == "rgb(0, 0, 255)");
    CHECK(screen.computed("h", "background-color") == "rgb(128, 128, 128)");
    CHECK(screen.computed("h", "background-position") == "5px 10px");
}

TEST_CASE("background-color and accent-color of currentcolor follow a color transition") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"><div id="child"></div></div>)",
                              "#e { color: #000; background-color: currentcolor; "
                              "accent-color: currentcolor; transition: color 1s linear }\n"
                              "#e.on { color: #fff }\n"
                              "#child { background-color: currentcolor }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("e", "background-color") == "rgb(128, 128, 128)");
    CHECK(screen.computed("e", "accent-color") == "rgb(128, 128, 128)");
    CHECK(screen.computed("child", "background-color") == "rgb(128, 128, 128)");
}

// The expected values come from Chrome 158. A color that is not in the legacy
// syntax of CSS makes the transition mix in oklab (CSS Color 4, section 12).
TEST_CASE("a color transition mixes in oklab when one of its colors is not a legacy color") {
    // The first color, the last color and the color in the middle.
    constexpr std::array<std::tuple<std::string_view, std::string_view, std::string_view>, 15>
        cases = {
            {
                {"red", "blue", "rgb(128, 0, 128)"},
                {"#f00", "hsl(240 100% 50%)", "rgb(128, 0, 128)"},
                {"rgb(255 0 0)", "hwb(240 0% 0%)", "rgb(128, 0, 128)"},
                {"red", "rgb(0 0 255 / 0)", "rgba(255, 0, 0, 0.5)"},
                {"oklch(0.628 0.2577 29.23)", "blue", "rgb(140, 83, 162)"},
                {"red", "oklab(0.452 -0.0325 -0.3115)", "rgb(140, 83, 162)"},
                {"lab(54.29 80.81 69.89)", "#00f", "rgb(140, 83, 162)"},
                {"red", "lch(29.57 131.2 301.36)", "rgb(140, 83, 162)"},
                {"color(srgb 1 0 0)", "blue", "rgb(140, 83, 162)"},
                {"red", "color-mix(in srgb, blue, blue)", "rgb(140, 83, 162)"},
                {"oklch(0.628 0.2577 29.23)", "transparent", "rgba(255, 0, 0, 0.5)"},
                // A color with none is not a legacy color, in each function.
                {"red", "rgb(none 128 0)", "rgb(166, 105, 0)"},
                {"red", "hsl(120 none 40%)", "rgb(183, 85, 73)"},
                {"red", "hwb(120 none 20%)", "rgb(192, 144, 0)"},
                {"red", "hwb(120 0% 20%)", "rgb(128, 102, 0)"},
            },
    };
    for (const auto& [from, goal, expected] : cases) {
        TestHost host;
        const InputFixture screen(host, R"(<div id="e"></div>)",
                                  std::string("#e { width: 10px; height: 10px; "
                                              "transition: all 1s linear; background-color: ") +
                                      std::string(from) + "; box-shadow: 0 0 " + std::string(from) +
                                      " }\n#e.on { background-color: " + std::string(goal) +
                                      "; box-shadow: 0 0 " + std::string(goal) + " }");
        REQUIRE(screen.ok());
        set_class(screen, "e", "on", true);
        step(screen, 0.0F);

        step(screen, 0.5F);

        const std::string middle = screen.computed("e", "background-color");
        if (middle != expected) {
            std::printf("%s to %s: %s\n", std::string(from).c_str(), std::string(goal).c_str(),
                        middle.c_str());
        }
        CHECK(middle == expected);
        CHECK(screen.computed("e", "box-shadow") == middle + " 0px 0px 0px 0px");
    }
}

TEST_CASE("a color transition that stops in the middle of an oklab mix goes on in oklab") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"></div>)",
                              "#e { width: 10px; height: 10px; background-color: red; "
                              "transition: background-color 1s linear }\n"
                              "#e.on { background-color: color(srgb 0 0 1) }\n"
                              "#e.next { background-color: lime }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);
    step(screen, 0.5F);
    set_class(screen, "e", "next", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    // From rgb(140, 83, 162) to lime. Chrome gives rgb(125, 174, 131): it
    // starts from the color before the rounding to bytes. The mix in sRGB
    // is rgb(70, 169, 81).
    CHECK(screen.computed("e", "background-color") == "rgb(124, 174, 130)");
}

TEST_CASE("a color-mix() with currentcolor follows a color transition") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="e"><div id="child"></div><div id="mixed"></div><div id="own"></div></div>)",
        "#e { color: #000; background-color: color-mix(in srgb, currentcolor, #00f); "
        "accent-color: color-mix(in srgb, currentcolor, #00f); "
        "border: 1px solid color-mix(in srgb, currentcolor, #00f); "
        "text-shadow: 1px 1px color-mix(in srgb, currentcolor, #00f); "
        "box-shadow: 1px 1px color-mix(in srgb, currentcolor, #00f); "
        "transition: all 2s linear, color 1s linear }\n"
        "#e.on { color: #fff }\n"
        "#child { background-color: color-mix(in srgb, currentcolor, #00f) }\n"
        "#mixed { color: color-mix(in srgb, currentcolor, #00f) }\n"
        "#own { color: #f00 }");
    REQUIRE(screen.ok());
    EndRecorder ends{.screen = &screen, .lines = {}, .current = 0};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("e"), RKUI_EVENT_TRANSITION_END,
                                      &EndRecorder::record, &ends, &listener) == RKUI_OK);
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);

    step(screen, 0.4F);

    CHECK(screen.computed("e", "color") == "rgb(102, 102, 102)");
    CHECK(screen.computed("e", "background-color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("e", "accent-color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("e", "border-top-color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("e", "text-shadow") == "rgb(51, 51, 179) 1px 1px 0px");
    CHECK(screen.computed("e", "box-shadow") == "rgb(51, 51, 179) 1px 1px 0px 0px");
    // The children that inherit the color follow it too.
    CHECK(screen.computed("child", "background-color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("child", "text-shadow") == "rgb(51, 51, 179) 1px 1px 0px");
    CHECK(screen.computed("mixed", "color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("mixed", "text-shadow") == "rgb(26, 26, 217) 1px 1px 0px");
    // An inherited mix uses the color of the child.
    CHECK(screen.computed("own", "text-shadow") == "rgb(128, 0, 128) 1px 1px 0px");
    // Only the color has a transition: the mixes do not change.
    step(screen, 0.6F);
    CHECK(screen.computed("e", "background-color") == "rgb(128, 128, 255)");
    REQUIRE(ends.lines.size() == 1);
    CHECK(ends.lines.at(0) == "e color 1");
}

TEST_CASE("a transition to a color-mix() with currentcolor follows a color transition") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"></div>)",
                              "#e { width: 10px; height: 10px; color: #000; "
                              "background-color: #f00; box-shadow: 0 0 #f00; "
                              "transition: all 1s linear }\n"
                              "#e.on { color: #fff; "
                              "background-color: color-mix(in srgb, currentcolor, #000); "
                              "box-shadow: 0 0 color-mix(in srgb, currentcolor, #000) }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);

    // The color is rgb(102, 102, 102), so the mix is rgb(51, 51, 51) now.
    step(screen, 0.4F);

    CHECK(screen.computed("e", "color") == "rgb(102, 102, 102)");
    CHECK(screen.computed("e", "background-color") == "rgb(171, 55, 43)");
    CHECK(screen.computed("e", "box-shadow") == "rgb(171, 55, 43) 0px 0px 0px 0px");
    step(screen, 0.6F);
    CHECK(screen.computed("e", "background-color") == "rgb(128, 128, 128)");
}

TEST_CASE("a color-mix() with currentcolor that stays the same has no transition") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"></div>)",
                              "#e { width: 10px; height: 10px; "
                              "background-color: color-mix(in srgb, currentcolor, red); "
                              "box-shadow: 0 0 color-mix(in srgb, currentcolor, red); "
                              "transition: all 1s linear }\n"
                              "#e:hover { width: 20px }");
    REQUIRE(screen.ok());
    EndRecorder ends{.screen = &screen, .lines = {}, .current = 0};
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(screen.get(), screen.element("e"), RKUI_EVENT_TRANSITION_END,
                                      &EndRecorder::record, &ends, &listener) == RKUI_OK);
    CHECK(screen.move(5.0F, 5.0F) == 1);
    step(screen, 0.0F);

    step(screen, 1.0F);

    REQUIRE(ends.lines.size() == 1);
    CHECK(ends.lines.at(0) == "e width 1");
}

// As in Chrome, the alpha value stops at 1, and the premultiplied lightness
// goes on: the gray gets lighter.
TEST_CASE("an oklab transition past its end values keeps the alpha from 0 to 1") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="e"></div>)",
        "#e { width: 10px; height: 10px; "
        "background-color: oklab(0.5 0 0 / 0.5); "
        "transition: background-color 1s cubic-bezier(0.5, -1.5, 0.5, 2.5) }\n"
        "#e.on { background-color: oklab(0.5 0 0) }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);

    step(screen, 0.8F);

    CHECK(screen.computed("e", "background-color") == "rgb(124, 124, 124)");
}

// A transition keeps the color that its start value has when it starts. Chrome
// resolves a start value with currentcolor at each frame.
TEST_CASE("a transition from a color-mix() with currentcolor starts from its color") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div>)",
                              "div { color: #000; width: 10px; height: 10px; "
                              "transition: all 1s linear }\n"
                              "div.on { color: #fff }\n"
                              "#a { background-color: color-mix(in srgb, currentcolor, red) }\n"
                              "#a.on { background-color: blue }\n"
                              "#b { background-color: currentcolor }\n"
                              "#b.on { background-color: color-mix(in srgb, currentcolor, red) }");
    REQUIRE(screen.ok());
    set_class(screen, "a", "on", true);
    set_class(screen, "b", "on", true);
    step(screen, 0.0F);
    CHECK(screen.computed("a", "background-color") == "rgb(128, 0, 0)");
    CHECK(screen.computed("b", "background-color") == "rgb(0, 0, 0)");

    step(screen, 0.4F);

    CHECK(screen.computed("a", "background-color") == "rgb(91, 55, 115)");
    CHECK(screen.computed("b", "background-color") == "rgb(47, 7, 7)");
    step(screen, 0.6F);
    CHECK(screen.computed("a", "background-color") == "rgb(0, 0, 255)");
    CHECK(screen.computed("b", "background-color") == "rgb(255, 128, 128)");
}

TEST_CASE("a color-mix() with currentcolor follows the color during a font-size transition") {
    // A font-size transition runs the cascade in each frame.
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"><p id="child">x</p></div>)",
                              "#e { font-size: 10px; color: #000; background-color: red; "
                              "border: 1px solid color-mix(in srgb, currentcolor, #00f); "
                              "text-shadow: 1px 1px color-mix(in srgb, currentcolor, #00f); "
                              "transition: all 1s linear }\n"
                              "#e.on { font-size: 20px; color: #fff; "
                              "background-color: color-mix(in srgb, currentcolor, #000) }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);

    step(screen, 0.4F);

    CHECK(screen.computed("e", "font-size") == "14px");
    CHECK(screen.computed("e", "background-color") == "rgb(171, 55, 43)");
    CHECK(screen.computed("e", "border-top-color") == "rgb(51, 51, 179)");
    CHECK(screen.computed("child", "text-shadow") == "rgb(51, 51, 179) 1px 1px 0px");
}

TEST_CASE("two color-mix() values with the same start number stay apart during a transition") {
    // The numbers of these two mixes start from the same hash (color_mixes.cpp),
    // so the second one gets another number. The font-size transition runs a
    // cascade in each frame. A class change computes all styles again, and a
    // hover only the styles that it changes.
    for (const bool by_hover : {false, true}) {
        TestHost host;
        const InputFixture screen(host, R"(<p id="e">x</p>)",
                                  "#e { height: 50px; font-size: 10px; color: #000; "
                                  "background-color: color-mix(in srgb, currentcolor, #129); "
                                  "transition: all 1s linear }\n"
                                  "#e.on, #e:hover { font-size: 20px; "
                                  "background-color: color-mix(in srgb, currentcolor, #22b) }");
        REQUIRE(screen.ok());
        if (by_hover) {
            CHECK(screen.move(20.0F, 20.0F) == 1);
        } else {
            set_class(screen, "e", "on", true);
        }
        step(screen, 0.0F);

        step(screen, 0.5F);

        // From rgb(9, 17, 77) to rgb(17, 17, 94) in oklab.
        CHECK(screen.computed("e", "font-size") == "15px");
        CHECK(screen.computed("e", "background-color") == "rgb(13, 17, 85)");
        step(screen, 0.5F);
        CHECK(screen.computed("e", "background-color") == "rgb(17, 17, 94)");
    }
}

TEST_CASE("a transition back to a color-mix() with currentcolor is as long as the way there") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="e"></div>)",
                              "#e { color: #000; width: 10px; height: 10px; "
                              "background-color: color-mix(in srgb, currentcolor, red); "
                              "transition: background-color 1s linear }\n"
                              "#e.on { background-color: blue }");
    REQUIRE(screen.ok());
    set_class(screen, "e", "on", true);
    step(screen, 0.0F);
    step(screen, 0.25F);
    CHECK(screen.computed("e", "background-color") != "rgb(128, 0, 0)");
    set_class(screen, "e", "on", false);
    step(screen, 0.0F);

    step(screen, 0.25F);

    CHECK(screen.computed("e", "background-color") == "rgb(128, 0, 0)");
}

// Chrome 158 mixes with currentcolor at each frame: at 0.5 s it gives
// rgb(191, 64, 64) for both borders. The library keeps colors in bytes, so a
// time with a color of whole bytes (0.4 s: rgb(102, 102, 102)) gives the
// same values as Chrome.
TEST_CASE("a transition between currentcolor and a color follows the color transition") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="b"></div><div id="c"></div><div id="s"></div>)",
                              "div { width: 10px; height: 10px; color: #000; border: 2px solid; "
                              "transition: all 1s linear }\n"
                              "#b.on { color: #fff; border-color: #f00 }\n"
                              "#c { border-color: #f00 }\n"
                              "#c.on { color: #fff; border-color: currentcolor }\n"
                              "#s { box-shadow: 0px 0px currentcolor; transition: all 1s linear, "
                              "color 2s linear }\n"
                              "#s.on { color: #fff; box-shadow: 4px 4px currentcolor }");
    REQUIRE(screen.ok());
    for (const char* element_id : {"b", "c", "s"}) {
        set_class(screen, element_id, "on", true);
    }
    step(screen, 0.0F);

    step(screen, 0.4F);

    CHECK(screen.computed("b", "color") == "rgb(102, 102, 102)");
    CHECK(screen.computed("b", "border-top-color") == "rgb(163, 61, 61)");
    CHECK(screen.computed("c", "border-top-color") == "rgb(194, 41, 41)");
    CHECK(screen.computed("s", "box-shadow") == "rgb(51, 51, 51) 1.6px 1.6px 0px 0px");
}

TEST_CASE("a linear() timing function with a number past the largest value is not valid") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div><div id="c"></div>)",
                              "#a { transition-timing-function: linear(0, 1e39, 1) }\n"
                              "#b { transition-timing-function: linear(0 -1e39%, 1) }\n"
                              "#c { width: 10px; transition: width 1s linear(0, 1e39, 1) }\n"
                              "#c.on { width: 20px }");
    REQUIRE(screen.ok());
    set_class(screen, "c", "on", true);
    step(screen, 0.0F);
    step(screen, 0.25F);

    CHECK(screen.computed("a", "transition-timing-function") == "ease");
    CHECK(screen.computed("b", "transition-timing-function") == "ease");
    CHECK(screen.computed("c", "transition-timing-function") == "ease");
    CHECK(screen.computed("c", "width") == "20px");
    CHECK(host.diagnostics.text().contains("linear(0, 1e39, 1)"));
}

TEST_CASE("during the delay of a transition, the value is at the start of its timing function") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div>)",
                              "div { opacity: 0 }\n"
                              "#a { transition: opacity 1s linear(0.5, 1) 1s }\n"
                              "#b { transition: opacity 1s steps(2, jump-start) 1s }\n"
                              "div.on { opacity: 1 }");
    REQUIRE(screen.ok());
    set_class(screen, "a", "on", true);
    set_class(screen, "b", "on", true);
    step(screen, 0.0F);

    step(screen, 0.5F);

    CHECK(screen.computed("a", "opacity") == "0.5");
    CHECK(screen.computed("b", "opacity") == "0");
}

TEST_CASE("a property that leaves transition-property stops its transition at once") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)",
                              "#box { width: 100px; height: 10px; transition: width 1s linear }\n"
                              "#box.wide { width: 200px }\n"
                              "#box.still { transition: none }");
    REQUIRE(screen.ok());
    set_class(screen, "box", "wide", true);
    step(screen, 0.0F);
    step(screen, 0.5F);
    CHECK(screen.computed("box", "width") == "150px");

    set_class(screen, "box", "still", true);
    step(screen, 0.0F);

    CHECK(screen.computed("box", "width") == "200px");
}

TEST_CASE("a border width snaps to whole device pixels, as in a browser") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div>)",
                              "div { width: 10px; height: 10px }\n"
                              "#a { border: 1.5px solid #000 }\n"
                              "#b { border: 0.25px solid #000 }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "border-top-width") == "1px");
    CHECK(screen.computed("b", "border-top-width") == "1px");
    CHECK(screen.layout("a").border_box.width == 12.0F);
}

namespace {

// The draw list of a document with one element `#box` and `css`, after
// `class_name` (when not empty) goes on the element and the time moves
// 0.5 s.
std::string half_way_draw_list(std::string_view css, std::string_view class_name) {
    TestHost host;
    const InputFixture screen(host, R"(<div id="box"></div>)", css);
    if (!screen.ok()) {
        return "no document";
    }
    if (!class_name.empty()) {
        set_class(screen, "box", class_name, true);
    }
    step(screen, 0.0F);
    step(screen, 0.5F);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(screen.get(), &draw_list) == RKUI_OK);
    return draw_list_text(draw_list);
}

} // namespace

TEST_CASE("the draw list half way through a transition is the draw list of the half way style") {
    const std::string box = "#box { width: 100px; height: 40px; background-color: #f00; ";
    // A matrix of the parts of two transform lists.
    CHECK(half_way_draw_list(box + "transform: scale(1); transition: transform 1s linear }\n"
                                   "#box.on { transform: rotate(10deg) scale(1.1) }",
                             "on") ==
          half_way_draw_list(box + "transform: rotate(5deg) scale(1.05) }", ""));
    // A mixed radius: calc(25% + 0px).
    CHECK(half_way_draw_list(box + "border-top-left-radius: 0px; "
                                   "transition: border-top-left-radius 1s linear }\n"
                                   "#box.on { border-top-left-radius: 50% }",
                             "on") ==
          half_way_draw_list(box + "border-top-left-radius: 25% }", ""));
    // A background position from the right side.
    const std::string image = box + "background-image: linear-gradient(#f00, #00f); "
                                    "background-size: 50px 20px; background-repeat: no-repeat; ";
    CHECK(half_way_draw_list(image + "background-position: right 10px top 0px; "
                                     "transition: background-position 1s linear }\n"
                                     "#box.on { background-position: right 0px top 0px }",
                             "on") ==
          half_way_draw_list(image + "background-position: right 5px top 0px }", ""));
}

TEST_CASE("time moves for running transitions also when the host has no memory") {
    TestHost host;
    const InputFixture screen(host, hover_html, hover_css);
    REQUIRE(screen.ok());
    CHECK(screen.move(20.0F, 20.0F) == 1);
    step(screen, 0.0F);

    host.allocator.fail_after(0);
    (void)rkui_update(screen.get(), 0.5F);
    host.allocator.fail_after(1000000);

    CHECK(screen.computed("play", "background-color") == "rgb(128, 128, 128)");
}

// The expected values come from Chrome 158.
TEST_CASE("transition matrices, alpha and inset shadows mix as in a browser") {
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="flip"></div><div id="turn"></div><div id="pre"></div><div id="ins"></div>)",
        "div { width: 100px; height: 10px; transition: all 1s linear }\n"
        "#flip { transform: rotate(0deg) }\n"
        "#flip.on { transform: scale(-1, 1) rotate(20deg) }\n"
        "#turn { transform: rotate(170deg) scale(1) }\n"
        "#turn.on { transform: scale(1) rotate(-170deg) }\n"
        "#pre { background-color: #f000 }\n"
        "#pre.on { background-color: #00f }\n"
        "#ins { box-shadow: 0px 0px 4px #000 }\n"
        "#ins.on { box-shadow: inset 0px 0px 4px #000 }");
    REQUIRE(screen.ok());
    for (const char* element_id : {"flip", "turn", "pre", "ins"}) {
        set_class(screen, element_id, "on", true);
    }
    step(screen, 0.0F);

    step(screen, 0.5F);

    // A flip goes through a scale of 0; two angles near the half turn go the
    // short way around.
    CHECK(screen.computed("flip", "transform") == "matrix(0, 0, 0.173648, 0.984808, 0, 0)");
    CHECK(screen.computed("turn", "transform") == "matrix(-1, 0, 0, -1, 0, 0)");
    // Premultiplied alpha: a transparent red adds no red.
    CHECK(screen.computed("pre", "background-color") == "rgba(0, 0, 255, 0.5)");
    // An inset shadow and an outer one cannot mix: the value changes at once.
    CHECK(screen.computed("ins", "box-shadow") == "rgb(0, 0, 0) 0px 0px 4px 0px inset");
}

TEST_CASE("a transition back with a negative delay makes the delay shorter too, as Chrome") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="neg"></div>)",
                              "#neg { width: 10px; height: 10px; opacity: 1; "
                              "transition: opacity 1s linear -0.5s }\n"
                              "#neg.on { opacity: 0 }");
    REQUIRE(screen.ok());
    set_class(screen, "neg", "on", true);
    step(screen, 0.0F);
    step(screen, 0.25F);
    CHECK(screen.computed("neg", "opacity") == "0.25");

    // Duration 0.75 s and delay -0.375 s: the reverse starts half way.
    set_class(screen, "neg", "on", false);
    step(screen, 0.0F);
    CHECK(screen.computed("neg", "opacity") == "0.625");
    step(screen, 0.2F);
    CHECK(screen.computed("neg", "opacity") == "0.825");
}

TEST_CASE("a linear() input of a transition below an input before it becomes that input") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "#a { transition-timing-function: linear(0, 0.5 80%, 0.3 40%, 1) }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "transition-timing-function") ==
          "linear(0 0%, 0.5 80%, 0.3 80%, 1 100%)");
}
