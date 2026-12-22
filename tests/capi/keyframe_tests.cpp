#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The eight animation longhands of an element, in one line, as the computed
// values of a browser.
std::string animation_values(const InputFixture& screen, std::string_view element_id) {
    constexpr std::array<std::string_view, 8> names = {
        "animation-name",      "animation-duration",        "animation-timing-function",
        "animation-delay",     "animation-iteration-count", "animation-direction",
        "animation-fill-mode", "animation-play-state",
    };
    std::string text;
    for (const std::string_view name : names) {
        text += text.empty() ? "" : " | ";
        text += screen.computed(element_id, name);
    }
    return text;
}

} // namespace

// The expected values come from getComputedStyle in Chrome 158.
TEST_CASE("the animation properties give their computed values as in a browser") {
    using Case = std::pair<std::string_view, std::string_view>;
    constexpr std::array<Case, 15> cases = {
        {
            {"", "none | 0s | ease | 0s | 1 | normal | none | running"},
            {
                "animation: 3s ease-in 1s 2 reverse both paused slidein",
                "slidein | 3s | ease-in | 1s | 2 | reverse | both | paused",
            },
            {
                "animation: 'quoted name' 1s, k 2s infinite alternate",
                "quoted\\ name, k | 1s, 2s | ease, ease | 0s, 0s | 1, infinite | normal, "
                "alternate | none, none | running, running",
            },
            {"animation: 'none' 1s", R"("none" | 1s | ease | 0s | 1 | normal | none | running)"},
            {"animation: both both 1s", "both | 1s | ease | 0s | 1 | normal | both | running"},
            {
                "animation: paused running 1s",
                "running | 1s | ease | 0s | 1 | normal | none | paused",
            },
            {
                "animation: linear 1s linear",
                "linear | 1s | linear | 0s | 1 | normal | none | running",
            },
            {
                "animation: k 1s calc(1s + 500ms) calc(1 + 1)",
                "k | 1s | ease | 1.5s | 2 | normal | none | running",
            },
            {
                "animation: k 1.5s steps(4, jump-none) -250ms",
                "k | 1.5s | steps(4, jump-none) | -0.25s | 1 | normal | none | running",
            },
            {
                "animation: Infinite 1s ALTERNATE",
                "none | 1s | ease | 0s | infinite | alternate | none | running",
            },
            {
                "animation-name: none, a; animation-duration: 1s, 20ms",
                "none, a | 1s, 0.02s | ease | 0s | 1 | normal | none | running",
            },
            {
                "animation-iteration-count: 0.5, infinite, 0; animation-direction: "
                "alternate-reverse",
                "none | 0s | ease | 0s | 0.5, infinite, 0 | alternate-reverse | none | running",
            },
            {
                "animation-iteration-count: calc(-3); animation-fill-mode: forwards, none, "
                "backwards",
                "none | 0s | ease | 0s | 0 | normal | forwards, none, backwards | running",
            },
            {
                "--n: k; --t: 2s; animation: var(--t) linear infinite var(--n)",
                "k | 2s | linear | 0s | infinite | normal | none | running",
            },
            {
                "animation-name: auto, 'a.b', '-9', '-'; animation-play-state: paused, running",
                R"(auto, a\.b, -\39 , \- | 0s | ease | 0s | 1 | normal | none | paused, running)",
            },
        },
    };
    for (const auto& [css, values] : cases) {
        TestHost host;
        const InputFixture screen(host, R"(<div id="a"></div>)", "#a { " + std::string(css) + " }");
        REQUIRE(screen.ok());
        CHECK(animation_values(screen, "a") == values);
        CHECK(host.diagnostics.text().empty());
    }
}

TEST_CASE("an animation value that a browser does not accept gives a warning and no animation") {
    constexpr std::array<std::string_view, 16> values = {
        "animation: 1s 2s 3s k",
        "animation: k k 1s",
        "animation: 2 k 1s 3",
        "animation: -1 k 1s",
        "animation: -1s k",
        "animation: k 1s,",
        "animation: k 1s auto",
        "animation: inherit k",
        "animation-name: initial, a",
        "animation-name: default",
        "animation-name: a b",
        "animation-name: ''",
        "animation-duration: -1s",
        "animation-duration: auto",
        "animation-iteration-count: -1",
        "animation-iteration-count: 50%",
    };
    for (const std::string_view value : values) {
        TestHost host;
        const InputFixture screen(host, R"(<div id="a"></div>)",
                                  "#a { " + std::string(value) + " }");
        REQUIRE(screen.ok());
        CHECK(animation_values(screen, "a") ==
              "none | 0s | ease | 0s | 1 | normal | none | running");
        CHECK(host.diagnostics.text().contains("is not supported: use "));
    }
}

TEST_CASE("a @keyframes rule gives a warning for each part that has no effect") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="a"></div>)",
        "@keyframes a { from { opacity: 0 } 50%, 75% { opacity: 1 } "
        "TO { animation-timing-function: linear; border: 1px solid red } }\n"
        "@keyframes 'b c' { to { opacity: var(--x) } }\n"
        "@keyframes none { to { opacity: 0 } }\n"
        "@keyframes { to { opacity: 0 } }\n"
        "@keyframes a b { to { opacity: 0 } }\n"
        "@keyframes k;\n"
        "@keyframes k { 0 { opacity: 0 } 50%, 120% { opacity: 0 } to { opacity: 0 } }\n"
        "@keyframes k { to { display: none; opacity: 1 !important; --x: 1; animation-name: k; "
        "transition: none; opacity: red } }\n"
        "@keyframes k { @media all { to { opacity: 0 } } to { opacity: 0 } }\n"
        "#a { @keyframes k { to { opacity: 0 } } }\n"
        "@keyframes 'a\\62 ' { to { opacity: 0 } }\n"
        "@keyframes k { from { background: url(a.png) } 50% { background: red } "
        "to { background: linear-gradient(red, blue); font: italic 20px x } }\n"
        "@keyframes k { to { font: 20px x } }\n");
    REQUIRE(screen.ok());
    const std::string name = " the @keyframes rule needs one name that is not a keyword such as "
                             "none or inherit: it has no effect\n";
    const std::string selector = "' is not valid: use from, to, or percentages from 0% to 100%, "
                                 "separated by commas\n";
    const std::string property = "' has no effect in a keyframe\n";
    CHECK(host.diagnostics.text() ==
          "warning menu.css:3:1" + name + "warning menu.css:4:1" + name + "warning menu.css:5:1" +
              name + "warning menu.css:6:1 the @keyframes rule has no block: it has no effect\n" +
              "warning menu.css:7:16 the keyframe selector '0" + selector +
              "warning menu.css:7:33 the keyframe selector '50%, 120%" + selector +
              "warning menu.css:8:21 the property 'display" + property +
              "warning menu.css:8:45 a declaration with !important has no effect in a keyframe\n"
              "warning menu.css:8:59 the property '--x" +
              property + "warning menu.css:8:67 the property 'animation-name" + property +
              "warning menu.css:8:86 the property 'transition" + property +
              "warning menu.css:8:113 the value 'red' of 'opacity' is not supported: use a number "
              "or a percentage\n"
              "warning menu.css:9:16 the at-rule '@media' is not supported\n"
              "warning menu.css:10:6 the at-rule '@keyframes' is not supported in a style rule\n"
              "warning menu.css:11:1" +
              name + "warning menu.css:12:23 the background-image of 'background" + property +
              "warning menu.css:12:77 the background-image of 'background" + property +
              "warning menu.css:12:117 the font-style of 'font" + property);
}

namespace {

// The rules of the tests with a time. #a is 40px x 20px, with a font size of
// 10px, in a box of 640px x 200px with a font size of 20px.
constexpr std::string_view keyframes_css =
    "#p { width: 640px; height: 200px; font-size: 20px; color: rgb(0, 0, 200) }\n"
    "#a { width: 40px; height: 20px; font-size: 10px; --w: 88px }\n"
    "@keyframes k { from { width: 10px } to { width: 110px } }\n"
    "@keyframes K { from { width: 700px } to { width: 700px } }\n"
    "@keyframes mid { 50% { width: 200px } }\n"
    "@keyframes tf { 0% { width: 0px; animation-timing-function: steps(2) } 50% { width: 100px } "
    "100% { width: 300px } }\n"
    "@keyframes tf2 { 0% { opacity: 0.5; animation-timing-function: steps(2) } "
    "100% { width: 300px } }\n"
    "@keyframes wa { from { width: auto } to { width: 100px } }\n"
    "@keyframes dup { 0% { width: 1px; height: 5px } 0% { width: 50px } "
    "100% { width: 50px; height: 5px } }\n"
    "@keyframes ord { 100% { width: 200px } 0% { width: 100px } }\n"
    "@keyframes twoa { 0%, 100% { width: 11px; height: 11px } }\n"
    "@keyframes sixty { from { width: 0px } 60% { width: 0px; "
    "animation-timing-function: step-start } to { width: 100px } }\n"
    "@keyframes twob { 0%, 100% { width: 22px } }\n"
    "@keyframes mid2 { 50% { width: 100px } }\n"
    "@keyframes em { 0%, 100% { font-size: 40px; width: 2em; height: 50% } }\n"
    "@keyframes em0 { from { font-size: 10px; width: 1em } to { font-size: 30px; width: 3em } }\n"
    "@keyframes fs { 0%, 100% { font-size: 40px } }\n"
    "@keyframes cc { 0%, 100% { color: rgb(1, 2, 3); background-color: currentcolor } }\n"
    "@keyframes ct { from { color: currentcolor } to { color: rgb(100, 0, 0) } }\n"
    "@keyframes inh { 0%, 100% { width: inherit; height: initial; opacity: unset } }\n"
    "@keyframes v { 0%, 100% { width: var(--w); height: var(--nope) } }\n"
    "@keyframes step { from { width: 0px } to { width: 100px } }\n"
    "@keyframes tr { from { transform: translate(10px) } "
    "to { transform: rotate(90deg) translate(100%) } }\n"
    "@keyframes border { 0%, 100% { border: 3px solid red; margin: 1px 2px } }\n"
    "@keyframes late { from { width: 10px } to { width: 110px } }\n"
    "@keyframes late { from { width: 510px } to { width: 610px } }\n"
    "@layer x { @keyframes ly { 0%, 100% { width: 3px } } }\n"
    "@keyframes ly { 0%, 100% { width: 4px } }\n"
    "@layer y { @keyframes ly { 0%, 100% { width: 5px } } }\n"
    "@media (max-width: 10px) { @keyframes md { 0%, 100% { width: 7px } } }\n";

// The declarations of #a, the time after the start, property names with a space
// between them, and their values.
using TimedCase = std::tuple<std::string_view, float, std::string_view, std::string_view>;

// The values of #a at a time of its animation.
std::string values_at(std::string_view css, float seconds, std::string_view properties) {
    TestHost host;
    const InputFixture screen(host, R"(<div id="p"><div id="a"></div></div>)",
                              std::string(keyframes_css) + "#a { " + std::string(css) + " }");
    if (!screen.ok()) {
        return "no document";
    }
    CHECK(rkui_update(screen.get(), seconds) == RKUI_OK);
    std::string values;
    for (std::string_view left = properties; !left.empty();) {
        const std::size_t end = std::min(left.find(' '), left.size());
        values += values.empty() ? "" : " | ";
        values += screen.computed("a", left.substr(0, end));
        left.remove_prefix(std::min(end + 1, left.size()));
    }
    return values;
}

template <std::size_t Count> void check_times(const std::array<TimedCase, Count>& cases) {
    for (const auto& [css, seconds, properties, expected] : cases) {
        const std::string values = values_at(css, seconds, properties);
        if (values != expected) {
            std::printf("  %.*s at %g s: %s, not %.*s\n", static_cast<int>(css.size()), css.data(),
                        static_cast<double>(seconds), values.c_str(),
                        static_cast<int>(expected.size()), expected.data());
        }
        CHECK(values == expected);
    }
}

} // namespace

// The values of each table come from getComputedStyle in Chrome 158, with the
// currentTime of the animation at the same time.
TEST_CASE("an animation shows the value between its keyframes") {
    check_times(std::array<TimedCase, 20>{
        {
            {"animation: k 1s linear", 0.0F, "width", "10px"},
            {"animation: k 1s linear", 0.25F, "width", "35px"},
            {"animation: k 1s", 0.5F, "width", "90.2403px"},
            {"animation: K 1s linear", 0.25F, "width", "700px"},
            {"animation: mid 1s linear", 0.25F, "width", "120px"},
            {"animation: mid 1s linear", 0.75F, "width", "120px"},
            {"animation: tf 1s linear", 0.24F, "width", "0px"},
            {"animation: tf 1s linear", 0.26F, "width", "50px"},
            {"animation: tf 1s linear", 0.75F, "width", "200px"},
            {"animation: tf2 1s linear", 0.25F, "width opacity", "105px | 0.5"},
            {"animation: tf2 1s linear", 0.5F, "width opacity", "170px | 0.75"},
            {"animation: wa 1s linear", 0.49F, "width", "640px"},
            {"animation: wa 1s linear", 0.51F, "width", "100px"},
            {"animation: dup 1s linear", 0.5F, "width height", "50px | 5px"},
            {"animation: ord 1s linear", 0.25F, "width", "125px"},
            {"animation: late 1s linear", 0.25F, "width", "535px"},
            {"animation: ly 1s linear", 0.25F, "width", "4px"},
            {"animation: md 1s linear", 0.25F, "width", "40px"},
            {"animation: nosuch 1s linear", 0.25F, "width", "40px"},
            {
                "animation: tr 1s linear",
                0.5F,
                "transform",
                "matrix(0.707107, 0.707107, -0.707107, 0.707107, 5, 20)",
            },
        },
    });
}

TEST_CASE("the values of a keyframe use the element, as in a browser") {
    check_times(std::array<TimedCase, 13>{
        {
            {"animation: em 1s linear", 0.5F, "font-size width height", "40px | 80px | 100px"},
            {"animation: em0 1s linear", 0.5F, "font-size width", "20px | 40px"},
            {"width: 3em; animation: fs 1s linear", 0.5F, "font-size width", "40px | 120px"},
            {
                "animation: cc 1s linear",
                0.5F,
                "color background-color",
                "rgb(1, 2, 3) | rgb(1, 2, 3)",
            },
            {"animation: ct 1s linear", 0.5F, "color", "rgb(50, 0, 100)"},
            {"animation: inh 1s linear", 0.5F, "width height opacity", "640px | 0px | 1"},
            {"animation: v 1s linear", 0.5F, "width height", "88px | 0px"},
            {
                "border-style: solid; animation: border 1s linear",
                0.5F,
                "border-top-width border-top-color margin-left",
                "3px | rgb(255, 0, 0) | 2px",
            },
            {"width: 5px !important; animation: k 1s linear", 0.5F, "width", "5px"},
            {"animation: twoa 1s linear, twob 1s linear", 0.5F, "width height", "22px | 11px"},
            {"animation: twob 1s linear, twoa 1s linear", 0.5F, "width height", "11px | 11px"},
            {"animation: twob 1s linear, mid2 1s linear", 0.25F, "width", "61px"},
            {"--t: 1s; animation: var(--t) linear infinite k", 1.25F, "width", "35px"},
        },
    });
}

TEST_CASE("the delay, the count, the direction and the fill mode work as in a browser") {
    check_times(std::array<TimedCase, 36>{
        {
            {"animation: k 1s linear 100ms 1.5 alternate none", 0.05F, "width", "40px"},
            {"animation: k 1s linear 100ms 1.5 alternate none", 1.5F, "width", "70px"},
            {"animation: k 1s linear 100ms 1.5 alternate none", 3.0F, "width", "40px"},
            {"animation: k 1s linear 100ms 1.5 alternate forwards", 0.05F, "width", "40px"},
            {"animation: k 1s linear 100ms 1.5 alternate forwards", 3.0F, "width", "60px"},
            {"animation: k 1s linear 100ms 1.5 alternate backwards", 0.05F, "width", "10px"},
            {"animation: k 1s linear 100ms 1.5 alternate backwards", 3.0F, "width", "40px"},
            {"animation: k 1s linear 100ms 1.5 alternate both", 0.05F, "width", "10px"},
            {"animation: k 1s linear 100ms 1.5 alternate both", 3.0F, "width", "60px"},
            {"animation: k 1s linear 3.5 both", 1.25F, "width", "35px"},
            {"animation: k 1s linear 3.5 both", 3.5F, "width", "60px"},
            {"animation: k 1s linear 3.5 reverse both", 0.25F, "width", "85px"},
            {"animation: k 1s linear 3.5 reverse both", 3.5F, "width", "60px"},
            {"animation: k 1s linear 3.5 alternate both", 0.25F, "width", "35px"},
            {"animation: k 1s linear 3.5 alternate both", 1.25F, "width", "85px"},
            {"animation: k 1s linear 3.5 alternate both", 2.25F, "width", "35px"},
            {"animation: k 1s linear 3.5 alternate-reverse both", 0.25F, "width", "85px"},
            {"animation: k 1s linear 3.5 alternate-reverse both", 1.25F, "width", "35px"},
            {"animation: k 1s linear -250ms", 0.0F, "width", "35px"},
            {"animation: k 1s linear infinite alternate", 1001.25F, "width", "85px"},
            {"animation: k 0s both", 0.0F, "width", "110px"},
            {"animation: k 0s infinite both", 0.0F, "width", "110px"},
            {"animation: k 0s reverse both", 0.005F, "width", "10px"},
            {"animation: k 0s 0.25 linear both", 0.005F, "width", "35px"},
            {"animation: k 1s 0 linear both", 0.005F, "width", "10px"},
            {"animation: k 0s 3 linear alternate both", 0.005F, "width", "110px"},
            {"animation: k 0s 2 linear alternate both", 0.005F, "width", "10px"},
            {"animation: step 1s steps(4, jump-start) 1s both", 0.5F, "width", "0px"},
            {"animation: step 1s steps(4, jump-start) 1s both reverse", 0.5F, "width", "100px"},
            {"animation: step 1s steps(4) both", 0.25F, "width", "25px"},
            {"animation: step 1s steps(4) both", 1.0F, "width", "100px"},
            {"animation: step 1s steps(4) reverse both", 0.25F, "width", "75px"},
            {"animation: step 1s steps(4) reverse both", 0.251F, "width", "50px"},
            {"animation: step 1s steps(4) forwards", 1.5F, "width", "100px"},
            {"animation: k 1s linear paused", 0.5F, "width", "10px"},
            {"animation: k 1s linear -250ms paused", 0.5F, "width", "35px"},
        },
    });
}

namespace {

void step(const InputFixture& screen, float seconds) {
    CHECK(rkui_update(screen.get(), seconds) == RKUI_OK);
}

// Adds or removes a class of the element with the id `element_id`. The
// change shows at the next update.
void set_class(const InputFixture& screen, std::string_view element_id, std::string_view name,
               bool add) {
    const rkui_element element = screen.element(element_id);
    CHECK((add ? rkui_element_add_class(screen.get(), element, name.data(), name.size())
               : rkui_element_remove_class(screen.get(), element, name.data(), name.size())) ==
          RKUI_OK);
}

// A document with #a in #p and the rules of keyframes_css.
class Scene {
  public:
    explicit Scene(std::string_view css)
        : screen_(host_, R"(<div id="p"><div id="a"></div></div>)",
                  std::string(keyframes_css) + std::string(css)) {
        CHECK(screen_.ok());
    }

    [[nodiscard]] const InputFixture& screen() const { return screen_; }
    // Changes the class `name` of #a in an update that moves no time.
    void set(std::string_view name, bool add) const {
        set_class(screen_, "a", name, add);
        step(screen_, 0.0F);
    }
    void wait(float seconds) const { step(screen_, seconds); }
    [[nodiscard]] std::string value(std::string_view property) const {
        return screen_.computed("a", property);
    }
    TestHost& host() { return host_; }

  private:
    TestHost host_;
    InputFixture screen_;
};

} // namespace

TEST_CASE("an animation starts with its name, and a change of its settings keeps its time") {
    const Scene scene("#a.on { animation: k 1s linear forwards }\n"
                      "#a.slow { animation-duration: 2s }\n"
                      "#a.late { animation-delay: 500ms }\n"
                      "#a.paused { animation-play-state: paused }\n");
    scene.wait(5.0F);
    CHECK(scene.value("width") == "40px");
    scene.set("on", true);
    CHECK(scene.value("width") == "10px");
    scene.wait(0.5F);
    CHECK(scene.value("width") == "60px");
    scene.set("slow", true);
    CHECK(scene.value("width") == "35px");
    scene.set("paused", true);
    scene.wait(3.0F);
    CHECK(scene.value("width") == "35px");
    scene.set("paused", false);
    scene.wait(0.5F);
    CHECK(scene.value("width") == "60px");
    scene.set("late", true);
    CHECK(scene.value("width") == "35px");
    scene.set("late", false);
    scene.set("slow", false);
    CHECK(scene.value("width") == "110px");
    // A longer duration makes a finished animation run again.
    scene.wait(0.5F);
    CHECK(scene.value("width") == "110px");
    scene.set("slow", true);
    CHECK(scene.value("width") == "85px");
    // The class goes away and comes back: a new animation.
    scene.set("on", false);
    CHECK(scene.value("width") == "40px");
    scene.set("on", true);
    CHECK(scene.value("width") == "10px");
}

TEST_CASE("the animations of a list keep their time by their names, in the order of the list") {
    const Scene scene("#a { animation-duration: 10s; animation-timing-function: linear }\n"
                      "#a.one { animation-name: k }\n"
                      "#a.two { animation-name: ord, k, k }\n"
                      "#a.three { animation-name: k, k }\n"
                      "#a.four { animation-name: k }\n");
    scene.set("one", true);
    scene.wait(5.0F);
    CHECK(scene.value("width") == "60px");
    // The first k keeps the time, and the last one, which wins, is new.
    scene.set("two", true);
    CHECK(scene.value("width") == "10px");
    scene.wait(1.0F);
    CHECK(scene.value("width") == "20px");
    scene.set("three", true);
    CHECK(scene.value("width") == "20px");
    scene.set("four", true);
    CHECK(scene.value("width") == "70px");
}

TEST_CASE("display none stops the animations of an element, and they start again after it") {
    const Scene scene("#a { animation: k 1s linear infinite }\n"
                      "#a.off, #p.off { display: none }\n");
    scene.wait(0.5F);
    CHECK(scene.value("width") == "60px");
    scene.set("off", true);
    CHECK(scene.value("width") == "40px");
    scene.wait(0.25F);
    scene.set("off", false);
    CHECK(scene.value("width") == "10px");
    scene.wait(0.5F);
    set_class(scene.screen(), "p", "off", true);
    scene.wait(0.0F);
    set_class(scene.screen(), "p", "off", false);
    scene.wait(0.0F);
    CHECK(scene.value("width") == "10px");
}

TEST_CASE("the animations of a new document start at its first update") {
    TestHost host;
    host.files.add("a.html", R"(<link rel="stylesheet" href="a.css"><div id="a"></div>)");
    host.files.add("a.css", std::string(keyframes_css) + "#a { animation: k 1s linear }");
    const rakit::test::TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "a.html", 6, &document) == RKUI_OK);
    rkui_element element = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "a", 1, &element) == RKUI_OK);
    const auto width = [&] {
        std::array<char, 32> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(context.get(), element, "width", 5, buffer.data(),
                                              buffer.size(), &length) == RKUI_OK);
        return std::string(buffer.data(), length);
    };
    CHECK(rkui_update(context.get(), 0.75F) == RKUI_OK);
    CHECK(width() == "10px");
    CHECK(rkui_update(context.get(), 0.25F) == RKUI_OK);
    CHECK(width() == "35px");
}

TEST_CASE("an animated property starts no transition, and a running transition wins") {
    const Scene scene("#a { transition: width 1s linear, height 1s linear }\n"
                      "#a.big { width: 440px; height: 420px }\n"
                      "#a.on { animation: k 1s linear }\n");
    // Chrome 158: only the height has a transition.
    scene.set("on", true);
    scene.wait(0.25F);
    scene.set("big", true);
    CHECK(scene.value("width") == "35px");
    scene.wait(0.25F);
    CHECK(scene.value("width") == "60px");
    CHECK(scene.value("height") == "120px");
    // The end of the animation starts no transition.
    scene.set("on", false);
    CHECK(scene.value("width") == "440px");
    scene.wait(1.0F);
    // The transition runs before the animation starts, and wins over it.
    scene.set("big", false);
    scene.wait(0.25F);
    CHECK(scene.value("width") == "340px");
    scene.set("on", true);
    CHECK(scene.value("width") == "340px");
    scene.wait(0.25F);
    CHECK(scene.value("width") == "240px");
}

TEST_CASE("the children of an animated element follow its font size and its color") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="p"><div id="a"><div id="b"><p id="c">x</p></div></div></div>)",
        std::string(keyframes_css) +
            "@keyframes big { from { font-size: 10px } to { font-size: 30px } }\n"
            "@keyframes twice { from { font-size: 2em } to { font-size: 2em } }\n"
            "@keyframes wide { from { width: 1em } to { width: 1em } }\n"
            "@keyframes red { from { color: rgb(0, 0, 0) } to { color: rgb(200, 0, 0) } }\n"
            "#a { animation: big 1s linear, red 1s linear }\n"
            "#b { animation: twice 1s linear; height: 1em; background-color: currentcolor }\n"
            "#c { animation: wide 1s linear; margin: 0px }\n");
    REQUIRE(screen.ok());
    step(screen, 0.5F);
    CHECK(screen.computed("a", "font-size") == "20px");
    CHECK(screen.computed("b", "font-size") == "40px");
    CHECK(screen.computed("b", "height") == "40px");
    CHECK(screen.computed("c", "width") == "40px");
    CHECK(screen.computed("c", "color") == "rgb(100, 0, 0)");
    CHECK(screen.computed("b", "background-color") == "rgb(100, 0, 0)");
}

TEST_CASE("a hover on another element keeps the time of an animation") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="b"></div><div id="p"><div id="a"></div></div>)",
        std::string(keyframes_css) +
            "@keyframes var { from { width: var(--from); animation-timing-function: var(--t) } "
            "to { width: 100px } }\n"
            "#b { width: 50px; height: 50px }\n#b:hover { width: calc(1em + 60px); --z: 1 }\n"
            "#a { --from: 0px; --t: linear(0, 0.5 20%, 1); animation: var 1s infinite }\n"
            "#p:hover #a { --from: 50px }\n");
    REQUIRE(screen.ok());
    step(screen, 0.2F);
    CHECK(screen.computed("a", "width") == "50px");
    (void)screen.move(10.0F, 10.0F);
    step(screen, 0.0F);
    CHECK(screen.computed("a", "width") == "50px");
    (void)screen.move(300.0F, 100.0F);
    step(screen, 0.0F);
    CHECK(screen.computed("a", "width") == "75px");
    step(screen, 0.4F);
    CHECK(screen.computed("a", "width") == "87.5px");
}

TEST_CASE("an animation follows its element when a binding changes the nodes before it") {
    TestHost host;
    std::uint8_t top = 0;
    rkui_model model = 0;
    const InputFixture screen(
        host,
        R"(<div data-model="m"><p data-if="top">Top</p><div id="a"></div><div id="b" data-if="top"></div></div>)",
        std::string(keyframes_css) + "#a, #b { animation: k 1s linear infinite }\n",
        [&](rkui_context* context) {
            REQUIRE(rkui_model_create(context, "m", 1, &model) == RKUI_OK);
            rkui_binding binding{};
            binding.struct_size = sizeof(rkui_binding);
            binding.type = RKUI_BINDING_BOOLEAN;
            binding.data = &top;
            REQUIRE(rkui_model_bind(context, model, "top", 3, &binding) == RKUI_OK);
        });
    REQUIRE(screen.ok());
    step(screen, 0.25F);
    top = 1;
    REQUIRE(rkui_model_mark_dirty(screen.get(), model, nullptr, 0) == RKUI_OK);
    step(screen, 0.25F);
    // The new element shows its start.
    CHECK(screen.computed("a", "width") == "60px");
    CHECK(screen.computed("b", "width") == "10px");
    step(screen, 0.25F);
    CHECK(screen.computed("a", "width") == "85px");
    CHECK(screen.computed("b", "width") == "35px");
}

TEST_CASE("a changed style sheet keeps the time of a running animation") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="p"><div id="a"></div></div>)",
                              std::string(keyframes_css) +
                                  "#a { animation: k 1s linear infinite }\n");
    REQUIRE(screen.ok());
    step(screen, 0.25F);
    host.files.add("menu.css", "@keyframes k { from { width: 0px } to { width: 400px } }\n"
                               "#a { height: 10px; animation: 1s linear infinite k }\n");
    REQUIRE(rkui_file_changed(screen.get(), "menu.css", 8) == RKUI_OK);
    step(screen, 0.0F);
    CHECK(screen.computed("a", "width") == "100px");
    step(screen, 0.25F);
    CHECK(screen.computed("a", "width") == "200px");
    // With no rule for the name, there is no animation.
    host.files.add("menu.css", "#a { width: 7px; animation: 1s linear infinite k }\n");
    REQUIRE(rkui_file_changed(screen.get(), "menu.css", 8) == RKUI_OK);
    step(screen, 0.25F);
    CHECK(screen.computed("a", "width") == "7px");
}

TEST_CASE("a frame of an endless animation makes a new draw list with no allocation") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="p"><div id="a"></div></div>)",
        std::string(keyframes_css) +
            "@keyframes spin { to { transform: rotate(360deg) } }\n"
            "@keyframes glow { 50% { opacity: 0.5; background-color: red } }\n"
            "#a { background-color: blue; animation: spin 1s linear infinite, glow 1s infinite }");
    REQUIRE(screen.ok());
    step(screen, 0.1F);
    const std::size_t allocations = host.allocator.total_allocations();
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    for (int frame = 0; frame < 20; ++frame) {
        step(screen, 0.07F);
        REQUIRE(rkui_render(screen.get(), &draw_list) == RKUI_OK);
        CHECK(draw_list.changed == 1);
    }
    CHECK(host.allocator.total_allocations() == allocations);
}

TEST_CASE("a paused, finished or waiting animation gives no new draw list") {
    for (const std::string_view css : {
             "animation: k 1s linear infinite paused",
             "animation: k 100ms linear forwards",
             "animation: k 100ms linear",
             "animation: k 1s linear 60s both",
         }) {
        const Scene scene("#a { background-color: red; " + std::string(css) + " }");
        scene.wait(0.5F);
        rkui_draw_list draw_list{};
        draw_list.struct_size = sizeof(rkui_draw_list);
        REQUIRE(rkui_render(scene.screen().get(), &draw_list) == RKUI_OK);
        scene.wait(0.5F);
        REQUIRE(rkui_render(scene.screen().get(), &draw_list) == RKUI_OK);
        CHECK(draw_list.changed == 0);
    }
}

TEST_CASE("an update that has no memory for an animation fails, and the next one shows it") {
    for (std::size_t allowed = 0; allowed < 96; ++allowed) {
        Scene scene("#a.on { animation: var(--n) 1s linear; --n: k }\n");
        set_class(scene.screen(), "a", "on", true);
        scene.host().allocator.fail_after(allowed);
        const rkui_result result = rkui_update(scene.screen().get(), 0.0F);
        scene.host().allocator.fail_after(1000000);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        scene.wait(0.0F);
        CHECK(scene.value("width") == "10px");
        CHECK(scene.value("animation-name") == "k");
        scene.wait(0.25F);
        CHECK(scene.value("width") == "35px");
    }
}

TEST_CASE("a hover that has no memory leaves the animation values of the last styles") {
    for (std::size_t allowed = 0; allowed < 160; ++allowed) {
        TestHost host;
        const InputFixture screen(host, R"(<div id="p"><div id="a"></div></div>)",
                                  std::string(keyframes_css) +
                                      "#p { width: 50px; height: 50px }\n"
                                      "#a { --n: k; animation: var(--n) 1s linear infinite }\n"
                                      "#p:hover #a { opacity: 0.5 }\n");
        REQUIRE(screen.ok());
        step(screen, 0.25F);
        // Each hover adds tokens, so one of them moves the token list.
        for (std::size_t hover = 0; hover < allowed / 40; ++hover) {
            (void)screen.move(10.0F, 10.0F);
            step(screen, 0.0F);
            (void)screen.move(300.0F, 300.0F);
            step(screen, 0.0F);
        }
        (void)screen.move(10.0F, 10.0F);
        host.allocator.fail_after(allowed % 40);
        const rkui_result result = rkui_update(screen.get(), 0.0F);
        host.allocator.fail_after(1000000);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        // Reads the styles with no update before it: they stay valid.
        std::array<char, 8> name{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(screen.get(), screen.element("a"), "animation-name",
                                              14, name.data(), name.size(), &length) == RKUI_OK);
        CHECK(std::string_view(name.data()) == "k");
        step(screen, 0.25F);
        CHECK(screen.computed("a", "width") == "60px");
        CHECK(screen.computed("a", "opacity") == "0.5");
    }
}

TEST_CASE("a hover that has no memory does not end an endless animation") {
    for (std::size_t allowed = 0; allowed < 60; ++allowed) {
        TestHost host;
        const InputFixture screen(host, R"(<div id="p"><div id="a"></div></div>)",
                                  std::string(keyframes_css) +
                                      "#p { width: 50px; height: 50px }\n"
                                      "#a { animation: k 2s linear infinite }\n"
                                      "#p:hover #a { animation: late 100ms linear }\n");
        REQUIRE(screen.ok());
        std::uint32_t ends = 0;
        rkui_listener listener = 0;
        const auto count = [](void* user_data, const rkui_event* event) {
            CHECK(std::string_view(event->animation_name, event->animation_name_length) == "late");
            ++*static_cast<std::uint32_t*>(user_data);
        };
        CHECK(rkui_element_add_listener(screen.get(), screen.element("a"), RKUI_EVENT_ANIMATION_END,
                                        count, &ends, &listener) == RKUI_OK);
        step(screen, 1.0F);
        (void)screen.move(10.0F, 10.0F);
        host.allocator.fail_after(allowed);
        const rkui_result result = rkui_update(screen.get(), 0.0F);
        host.allocator.fail_after(1000000);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        step(screen, 0.0F);
        CHECK(ends == 0);
        step(screen, 0.05F);
        CHECK(screen.computed("a", "width") == "560px");
        step(screen, 0.05F);
        CHECK(ends == 1);
    }
}

TEST_CASE("an animation of another element does not change how a transition turns back") {
    // The width depends on the font size of the parent, which moves too.
    const auto widths = [](std::string_view other) {
        TestHost host;
        const InputFixture screen(
            host, R"(<div id="p" class="big"><div id="a"></div></div><div id="b"></div>)",
            std::string(keyframes_css) +
                "#p { font-size: 10px; transition: font-size 1s linear }\n"
                "#p.big { font-size: 20px }\n"
                "#a { font-size: inherit; width: 10em; transition: width 200ms linear }\n"
                "#b { " +
                std::string(other) + " }\n");
        CHECK(screen.ok());
        std::string values = screen.computed("a", "width");
        const auto add = [&] { values += " " + screen.computed("a", "width"); };
        set_class(screen, "p", "big", false);
        step(screen, 0.0F);
        step(screen, 0.5F);
        add();
        set_class(screen, "p", "big", true);
        step(screen, 0.0F);
        add();
        step(screen, 0.1F);
        add();
        return values;
    };
    const std::string alone = widths("");
    CHECK(alone.starts_with("200px 150px 150px "));
    CHECK(widths("animation: k 1s linear infinite") == alone);
}

TEST_CASE("a mix of transforms follows the size of the box, also when it is paused") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "@keyframes m { from { transform: scale(1) } "
                              "to { transform: translateX(100%) } }\n"
                              "#a { width: 200px; height: 20px; "
                              "animation: m 1s linear -500ms paused }\n"
                              "#a.wide { width: 400px }\n");
    REQUIRE(screen.ok());
    // The first frame has the first layout.
    step(screen, 0.0F);
    CHECK(screen.computed("a", "transform") == "matrix(1, 0, 0, 1, 100, 0)");
    set_class(screen, "a", "wide", true);
    step(screen, 0.0F);
    CHECK(screen.computed("a", "transform") == "matrix(1, 0, 0, 1, 200, 0)");
}

TEST_CASE("waiting keyframes with min() keep their values when a sweep frees formulas") {
    // The hover adds so many formulas that the next update frees the ones
    // with no use. No style uses the ones of #a while it waits for its delay.
    std::string html = R"(<div id="w">)";
    for (int number = 1; number <= 300; ++number) {
        html += "<p style=\"--n: " + std::to_string(number) + "px\"></p>";
    }
    html += R"(</div><div id="p"><div id="a"></div></div>)";
    TestHost host;
    const InputFixture screen(
        host, html,
        "#w { width: 50px; height: 50px }\n"
        "#w:hover p { width: min(50%, var(--n)); margin-left: min(40%, var(--n)); "
        "padding-left: min(30%, var(--n)) }\n"
        "#p { width: 400px }\n"
        "@keyframes f { from { width: min(50%, 1000px) } to { width: min(25%, 900px) } }\n"
        "#a { height: 20px; animation: f 10s 1s linear }\n");
    REQUIRE(screen.ok());
    step(screen, 0.0F);
    (void)screen.move(10.0F, 10.0F);
    step(screen, 0.0F);
    step(screen, 0.5F);
    step(screen, 5.5F);
    CHECK(screen.computed("a", "width") == "150px");
}

TEST_CASE("a time that is exactly at a step or a keyframe shows the new step") {
    // The floats of these times and durations are not exact: a small error
    // must not show the image before, for example of a sprite sheet.
    check_times(std::array<TimedCase, 9>{
        {
            {"animation: step 600ms steps(6)", 0.1F, "width", "16.6667px"},
            {"animation: step 600ms steps(6)", 0.2F, "width", "33.3333px"},
            {"animation: step 600ms steps(6)", 0.3F, "width", "50px"},
            {"animation: step 600ms steps(6)", 0.4F, "width", "66.6667px"},
            {"animation: step 600ms steps(6)", 0.5F, "width", "83.3333px"},
            {"animation: step 700ms steps(7)", 0.3F, "width", "42.8571px"},
            {"animation: step 700ms steps(7)", 0.6F, "width", "85.7143px"},
            {"animation: sixty 625ms linear", 0.375F, "width", "100px"},
            {"animation: sixty 700ms linear", 0.42F, "width", "100px"},
        },
    });
}

namespace {

// Records the animation end events as "id name elapsed".
struct EndRecorder {
    const InputFixture* screen = nullptr;
    std::vector<std::string> lines;

    static void record(void* user_data, const rkui_event* event) {
        auto* self = static_cast<EndRecorder*>(user_data);
        CHECK(event->type == RKUI_EVENT_ANIMATION_END);
        CHECK(event->property_name == nullptr);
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
                              std::string(event->animation_name, event->animation_name_length) +
                              " " + elapsed.data());
    }

    void listen(const InputFixture& fixture, std::string_view element_id) {
        screen = &fixture;
        rkui_listener listener = 0;
        CHECK(rkui_element_add_listener(fixture.get(), fixture.element(element_id),
                                        RKUI_EVENT_ANIMATION_END, &EndRecorder::record, this,
                                        &listener) == RKUI_OK);
    }
};

// Damage numbers in a list: the function removes the number of its item.
struct Hits {
    std::vector<double> ids;
    rkui_context* context = nullptr;
    rkui_model model = 0;
    static std::uint32_t count(void* user_data) {
        return static_cast<std::uint32_t>(static_cast<Hits*>(user_data)->ids.size());
    }
    static void bind_item(void* user_data, std::uint32_t index, rkui_item* item) {
        rkui_binding binding{};
        binding.struct_size = sizeof(rkui_binding);
        binding.type = RKUI_BINDING_DOUBLE;
        binding.data = &static_cast<Hits*>(user_data)->ids.at(index);
        CHECK(rkui_item_bind(item, "id", 2, &binding) == RKUI_OK);
    }
    static void remove(void* user_data, const rkui_call* call) {
        auto* self = static_cast<Hits*>(user_data);
        CHECK(call->argument_count == 1);
        std::erase(self->ids, call->arguments[0].number);
        CHECK(rkui_model_mark_dirty(self->context, self->model, nullptr, 0) == RKUI_OK);
    }
};

} // namespace

// The elapsed times come from animationend.elapsedTime in Chrome 158.
TEST_CASE("the end of an animation gives one animation end event that goes up to the parents") {
    using Case = std::pair<std::string_view, std::string_view>;
    constexpr std::array<Case, 11> cases = {
        {
            {"animation: k 100ms", "a k 0.1"},
            {"animation: k 50ms 2", "a k 0.1"},
            {"animation: k 100ms -50ms", "a k 0.1"},
            {"animation: k 100ms -500ms forwards", "a k 0.1"},
            {"animation: k 0s", "a k 0"},
            {"animation: k 0s infinite", "a k 0"},
            {"animation: k 1s 0", "a k 0"},
            {"animation: k 0s 60ms both", "a k 0"},
            {"animation: k 100ms infinite", ""},
            {"animation: k 100ms paused", ""},
            {"animation: nosuch 100ms", ""},
        },
    };
    for (const auto& [css, expected] : cases) {
        const Scene scene("#a.on { " + std::string(css) + " }");
        EndRecorder ends;
        ends.listen(scene.screen(), "p");
        scene.set("on", true);
        scene.wait(0.05F);
        scene.wait(0.05F);
        scene.wait(0.05F);
        scene.wait(3.0F);
        std::string lines;
        for (const std::string& line : ends.lines) {
            lines += line;
        }
        CHECK(lines == expected);
    }
}

TEST_CASE("each animation of an element gives its own end event, and a new start gives a new one") {
    const Scene scene("#a.on { animation: k 1s linear, twob 500ms }\n#a.gone { display: none }");
    EndRecorder ends;
    ends.listen(scene.screen(), "a");
    scene.set("on", true);
    scene.wait(0.5F);
    CHECK((ends.lines == std::vector<std::string>{"a twob 0.5"}));
    scene.wait(0.5F);
    CHECK((ends.lines == std::vector<std::string>{"a twob 0.5", "a k 1"}));
    scene.set("on", false);
    scene.set("on", true);
    scene.wait(0.25F);
    scene.set("gone", true);
    scene.wait(5.0F);
    CHECK(ends.lines.size() == 2);
    scene.set("gone", false);
    scene.wait(1.0F);
    CHECK(ends.lines.size() == 4);
}

TEST_CASE("frames that add up to the end of an iteration show the start of the next one") {
    // 20 frames of the float 0.04 are a little less than 800ms: a sprite
    // sheet must not show the empty place after its last image.
    const Scene scene("#a.loop { animation: step 800ms steps(8) infinite }\n"
                      "#a.wait { animation: step 1s 800ms steps(8) both }\n"
                      "#a.once { animation: step 800ms steps(8) }\n");
    EndRecorder ends;
    ends.listen(scene.screen(), "a");
    const auto play = [&scene](std::string_view name) {
        scene.set(name, true);
        for (int frame = 0; frame < 19; ++frame) {
            scene.wait(0.04F);
        }
        const std::string before = scene.value("width");
        scene.wait(0.04F);
        return before + " " + scene.value("width");
    };
    CHECK(play("loop") == "87.5px 0px");
    scene.wait(0.1F);
    CHECK(scene.value("width") == "12.5px");
    scene.set("loop", false);
    CHECK(play("wait") == "0px 0px");
    scene.wait(0.125F);
    CHECK(scene.value("width") == "12.5px");
    scene.set("wait", false);
    CHECK(ends.lines.empty());
    CHECK(play("once") == "87.5px 40px");
    CHECK((ends.lines == std::vector<std::string>{"a step 0.8"}));
}

TEST_CASE("an ended animation with a new end gives one more end event") {
    const Scene scene("#a { animation: k 1s linear forwards }\n"
                      "#a.more { animation-iteration-count: 3 }\n");
    EndRecorder ends;
    ends.listen(scene.screen(), "a");
    scene.wait(1.5F);
    scene.set("more", true);
    // One long update goes over the new end. No update before it: value()
    // makes one.
    scene.wait(5.0F);
    CHECK((ends.lines == std::vector<std::string>{"a k 1", "a k 3"}));
    scene.set("more", false);
    scene.wait(1.0F);
    CHECK(ends.lines.size() == 2);
}

TEST_CASE("data-on-animationend runs after the listeners, before the update changes the nodes") {
    TestHost host;
    Hits hits{.ids = {1.0, 2.0, 3.0}};
    const InputFixture screen(
        host,
        R"html(<div id="list" data-model="m"><p class="hit" data-for="hit in hits"
id="h{{hit.id}}" data-on-animationend="remove_hit(hit.id)"></p></div>)html",
        "@keyframes rise { to { opacity: 0 } }\n"
        ".hit { height: 10px; margin: 0px; animation: rise 1s linear }\n#h3 { animation: none }\n",
        [&hits](rkui_context* context) {
            hits.context = context;
            REQUIRE(rkui_model_create(context, "m", 1, &hits.model) == RKUI_OK);
            rkui_binding list{};
            list.struct_size = sizeof(rkui_binding);
            list.type = RKUI_BINDING_LIST;
            list.list.user_data = &hits;
            list.list.count = &Hits::count;
            list.list.bind_item = &Hits::bind_item;
            REQUIRE(rkui_model_bind(context, hits.model, "hits", 4, &list) == RKUI_OK);
            REQUIRE(rkui_register_function(context, "remove_hit", 10, &Hits::remove, &hits) ==
                    RKUI_OK);
        });
    REQUIRE(screen.ok());
    EndRecorder ends;
    ends.listen(screen, "list");
    step(screen, 0.5F);
    CHECK(hits.ids.size() == 3);
    step(screen, 0.5F);
    // Both ends came in one update, and each function got its own item.
    CHECK((hits.ids == std::vector<double>{3.0}));
    CHECK((ends.lines == std::vector<std::string>{"h1 rise 1", "h2 rise 1"}));
    CHECK(screen.computed("list", "height") == "10px");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("an update that has no memory for an animation end event fails and gives it later") {
    for (std::size_t allowed = 0; allowed < 4; ++allowed) {
        Scene scene("#a.on { animation: k 1s linear }");
        EndRecorder ends;
        ends.listen(scene.screen(), "p");
        scene.set("on", true);
        scene.wait(0.5F);
        scene.host().allocator.fail_after(allowed);
        const rkui_result result = rkui_update(scene.screen().get(), 0.5F);
        scene.host().allocator.fail_after(1000000);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        scene.wait(0.5F);
        CHECK((ends.lines == std::vector<std::string>{"a k 1"}));
    }
}

TEST_CASE("a transition turns back from its shown border width next to an animation") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="a"></div><div id="b"></div>)",
        "@keyframes k { to { opacity: 0 } }\n#a { animation: k 1s linear infinite }\n"
        "#b { border: 1px solid red; transition: border-top-width 1s linear }\n"
        "#b.on { border-top-width: 5px }\n");
    REQUIRE(screen.ok());
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 640.0F;
    viewport.height = 480.0F;
    viewport.pixel_ratio = 2.0F;
    REQUIRE(rkui_set_viewport(screen.get(), &viewport) == RKUI_OK);
    step(screen, 0.0F);
    set_class(screen, "b", "on", true);
    step(screen, 0.0F);
    step(screen, 0.4F);
    // 2.6px, on whole pixels of the screen.
    CHECK(screen.computed("b", "border-top-width") == "2.5px");
    set_class(screen, "b", "on", false);
    step(screen, 0.0F);
    CHECK(screen.computed("b", "border-top-width") == "2.5px");
}

TEST_CASE("the function of an animation end event can call rkui_update") {
    struct Nested {
        const InputFixture* screen = nullptr;
        int calls = 0;
        static void end(void* user_data, const rkui_call* /*call*/) {
            auto* self = static_cast<Nested*>(user_data);
            ++self->calls;
            CHECK(rkui_update(self->screen->get(), 1.0F) == RKUI_OK);
        }
    };
    TestHost host;
    Nested nested;
    const InputFixture screen(
        host, R"html(<div id="a" data-on-animationend="end()"></div><div id="b"></div>)html",
        "@keyframes k { to { width: 100px } }\n"
        "#a { width: 0px; animation: k 1s linear, k 2s linear }\n"
        "#b { width: 0px; animation: k 4s linear }\n",
        [&nested](rkui_context* context) {
            REQUIRE(rkui_register_function(context, "end", 3, &Nested::end, &nested) == RKUI_OK);
        });
    REQUIRE(screen.ok());
    nested.screen = &screen;
    step(screen, 0.0F);
    step(screen, 1.0F);
    // The first end moves the time to the second one, and that one again.
    CHECK(nested.calls == 2);
    CHECK(screen.computed("a", "width") == "0px");
    CHECK(screen.computed("b", "width") == "75px");
}

TEST_CASE("a listener of an animation end event can start the next animation or unload") {
    struct Chain {
        const Scene* scene = nullptr;
        bool unload = false;
        int calls = 0;
        static void next(void* user_data, const rkui_event* event) {
            auto* self = static_cast<Chain*>(user_data);
            ++self->calls;
            if (self->unload) {
                CHECK(rkui_document_unload(self->scene->screen().get(), event->document) ==
                      RKUI_OK);
                return;
            }
            set_class(self->scene->screen(), "a", "second", true);
        }
    };
    for (const bool unload : {false, true}) {
        const Scene scene("#a.on { animation: k 1s linear, twoa 1s }\n"
                          "#a.second { animation: ord 1s linear }");
        Chain chain{.scene = &scene, .unload = unload};
        rkui_listener listener = 0;
        REQUIRE(rkui_element_add_listener(scene.screen().get(), scene.screen().element("a"),
                                          RKUI_EVENT_ANIMATION_END, &Chain::next, &chain,
                                          &listener) == RKUI_OK);
        scene.set("on", true);
        scene.wait(1.0F);
        CHECK(chain.calls == (unload ? 1 : 2));
        if (!unload) {
            CHECK(scene.value("width") == "100px");
        }
    }
}

TEST_CASE("the animation end events of an unloaded document do not go to a new one") {
    struct Swap {
        const InputFixture* screen = nullptr;
        EndRecorder ends;
        static void replace(void* user_data, const rkui_event* event) {
            auto* self = static_cast<Swap*>(user_data);
            rkui_context* const context = self->screen->get();
            CHECK(rkui_document_unload(context, event->document) == RKUI_OK);
            rkui_document next = 0;
            REQUIRE(rkui_document_load(context, "menu.html", 9, &next) == RKUI_OK);
            rkui_element element = 0;
            REQUIRE(rkui_document_query_selector(context, next, "#a", 2, &element) == RKUI_OK);
            rkui_listener listener = 0;
            CHECK(rkui_element_add_listener(context, element, RKUI_EVENT_ANIMATION_END,
                                            &EndRecorder::record, &self->ends,
                                            &listener) == RKUI_OK);
        }
    };
    const Scene scene("#a { animation: k 1s, twoa 1s }\n");
    Swap swap;
    swap.screen = &scene.screen();
    swap.ends.screen = &scene.screen();
    rkui_listener listener = 0;
    REQUIRE(rkui_element_add_listener(scene.screen().get(), scene.screen().element("a"),
                                      RKUI_EVENT_ANIMATION_END, &Swap::replace, &swap,
                                      &listener) == RKUI_OK);
    scene.wait(0.0F);
    scene.wait(1.0F);
    CHECK(swap.ends.lines.empty());
    scene.wait(0.0F);
    scene.wait(1.0F);
    CHECK(swap.ends.lines.size() == 2);
}
