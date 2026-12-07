#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <string>
#include <string_view>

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
