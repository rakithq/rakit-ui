// The values of the CSS math functions, such as calc() and min(). The
// expected values come from getComputedStyle in Chrome 158, except where a
// comment says something else.
#include "draw_list_text.hpp"
#include "input_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::draw_list_text;
using rakit::test::InputFixture;
using rakit::test::TestHost;

namespace {

// The name of a property, its value, and its computed value.
using MathCase = std::array<std::string_view, 3>;

// Checks the computed value of each case, on an element of its own in a box
// of 400 x 200 px with a font size of 20 px. The elements have no boxes, so
// that a percentage stays in the computed value.
void check_values(std::span<const MathCase> cases) {
    std::string html = R"(<div id="p">)";
    std::string css = "#p { width: 400px; height: 200px; font-size: 20px }\n"
                      "#p div { display: none; --n: 3; --m: 1px + 2px; border-style: solid }\n";
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const std::string element_id = "c" + std::to_string(index);
        html += R"(<div id=")" + element_id + R"("></div>)";
        css += "#" + element_id + " { " + std::string(cases[index][0]) + ": " +
               std::string(cases[index][1]) + " }\n";
    }
    TestHost host;
    const InputFixture screen(host, html + "</div>", css);
    REQUIRE(screen.ok());

    for (std::size_t index = 0; index < cases.size(); ++index) {
        const auto& [property, value, expected] = cases[index];
        const std::string computed = screen.computed("c" + std::to_string(index), property);
        if (computed != expected) {
            std::printf("%s: %s gives %s\n", std::string(property).c_str(),
                        std::string(value).c_str(), computed.c_str());
        }
        CHECK(computed == expected);
    }
    CHECK(host.diagnostics.text().empty());
}

// Adds or removes the class "on" of an element, and updates the document.
void turn(const InputFixture& screen, std::string_view element_id, bool add) {
    const rkui_element element = screen.element(element_id);
    CHECK((add ? rkui_element_add_class(screen.get(), element, "on", 2)
               : rkui_element_remove_class(screen.get(), element, "on", 2)) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
}

// The draw list of a box of 100 x 40 px with the declarations `style`. When
// `goal` is not empty, the box goes to these declarations with a transition
// of 1 s, and the draw list is from a quarter of the time.
std::string draw_list_of(std::string_view style, std::string_view goal) {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "#a { width: 100px; height: 40px; background-color: #0f0; "
                              "background-repeat: no-repeat; transition: all 1s linear; " +
                                  std::string(style) + " }\n#a.on { " + std::string(goal) + " }");
    if (!screen.ok()) {
        return "no document";
    }
    CHECK(host.diagnostics.text().empty());
    if (!goal.empty()) {
        turn(screen, "a", true);
        CHECK(rkui_update(screen.get(), 0.25F) == RKUI_OK);
    }
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(screen.get(), &draw_list) == RKUI_OK);
    return draw_list_text(draw_list);
}

} // namespace

TEST_CASE("calc() gives the computed values of a browser") {
    constexpr std::array<MathCase, 115> cases = {
        {
            {"width", "calc(10px + 2em)", "50px"},
            {"width", "calc(100% - 32px)", "calc(100% - 32px)"},
            {"width", "calc(0px)", "0px"},
            {"width", "calc(-10px)", "0px"},
            {"width", "calc(10% - 100px)", "calc(10% - 100px)"},
            {"width", "calc(-infinity * 1px)", "0px"},
            {"width", "calc(NaN * 1px)", "0px"},
            {"width", "calc(1px / 1px * 1px)", "1px"},
            {"width", "calc(50% + 1px * NaN)", "0%"},
            {"width", "calc(1px * hypot(infinity, NaN))", "0px"},
            {"width", "calc(1px * pow(NaN, 0))", "0px"},
            {"width", "calc(1px * pow(1, NaN))", "0px"},
            {"width", "calc(1px * max(1, NaN))", "0px"},
            {"width", "calc(1px * clamp(1, 2, NaN))", "0px"},
            {"width", "calc(1px * clamp(NaN, 2, 3))", "0px"},
            {"width", "calc(100% + 0px * infinity)", "0%"},
            {"width", "calc(0px / 0 + 10%)", "0%"},
            {"width", "calc(0% * infinity + 10px)", "0%"},
            {"margin-left", "calc(-infinity * 0% - 10%)", "0%"},
            // The largest percentage of the library, and below the largest
            // number of a timing function. Those of a browser are larger.
            {"width", "calc(10% * infinity)", "16777216%"},
            {"width", "calc(10% / 0)", "16777216%"},
            {
                "transition-timing-function",
                "cubic-bezier(0.5, calc(infinity), 0.5, calc(-2e7))",
                "cubic-bezier(0.5, 1000000, 0.5, -1000000)",
            },
            {"background-color", "color-mix(in srgb, red calc(50% * 3), blue)", "rgb(255, 0, 0)"},
            {"background-color", "color-mix(in srgb, red calc(-10%), blue)", "rgb(0, 0, 255)"},
            {"width", "calc(10px + -5px)", "5px"},
            {"width", "calc(10px*2)", "20px"},
            {"width", "calc((1px + 2px) * 3)", "9px"},
            {"width", "calc( 10px )", "10px"},
            {"width", "calc(20px * pi)", "62.8319px"},
            {"width", "CALC(10PX + 1PX)", "11px"},
            {"height", "calc(50% + 10px)", "calc(50% + 10px)"},
            {"min-width", "calc(50% + 10px)", "calc(50% + 10px)"},
            {"margin-left", "calc(-1 * 10px)", "-10px"},
            {"padding-left", "calc(-5px)", "0px"},
            {"border-left-width", "calc(1px + 0.6px)", "1px"},
            {"font-size", "calc(1.375rem + 1.5vw)", "34px"},
            {"font-size", "calc(50% + 4px)", "14px"},
            {"font-size", "calc(-1px)", "0px"},
            {"line-height", "calc(1.25 / 0.875)", "28.5714px"},
            {"line-height", "calc(100% + 4px)", "24px"},
            {"line-height", "calc(-1)", "0px"},
            {"letter-spacing", "calc(1em / 10)", "2px"},
            {"opacity", "calc(0.5 * 3)", "1"},
            {"opacity", "calc(50% + 10%)", "0.6"},
            {"z-index", "calc(2.5)", "3"},
            {"z-index", "calc(-2.5)", "-2"},
            {"z-index", "calc(7 / 2)", "4"},
            {"z-index", "calc(infinity)", "2147483647"},
            {"z-index", "calc(NaN)", "0"},
            {"flex-grow", "calc(1 / 3)", "0.333333"},
            {"flex-grow", "calc(-1)", "0"},
            {"font-weight", "calc(300 + 150)", "450"},
            {"font-weight", "calc(2000)", "1000"},
            {"font-weight", "calc(-1)", "1"},
            {"transform-origin", "calc(100% - 4px) 0", "calc(100% - 4px) 0px"},
            {"box-shadow", "0 0 0 calc(2px + 1px) red", "rgb(255, 0, 0) 0px 0px 0px 3px"},
            {"box-shadow", "0 0 calc(-2px) red", "rgb(255, 0, 0) 0px 0px 0px 0px"},
            {"text-shadow", "calc(1px + 1px) 0 red", "rgb(255, 0, 0) 2px 0px 0px"},
            {"background-size", "calc(100% - 4px) auto", "calc(100% - 4px) auto"},
            {"transition-duration", "calc(1s / 4)", "0.25s"},
            {"transition-duration", "calc(150ms - 1s)", "0s"},
            {"transition-delay", "calc(150ms - 1s)", "-0.85s"},
            {
                "transition-timing-function",
                "cubic-bezier(calc(0.2 * 2), 0, 1, calc(1 + 0.5))",
                "cubic-bezier(0.4, 0, 1, 1.5)",
            },
            {"transition-timing-function", "steps(calc(1 + 1.6), start)", "steps(3, start)"},
            {"color", "rgb(calc(100 + 55) 0 0)", "rgb(155, 0, 0)"},
            {"color", "rgb(calc(100%) 0 0)", "rgb(255, 0, 0)"},
            {"color", "rgb(0 0 0 / calc(1 / 2))", "rgba(0, 0, 0, 0.5)"},
            {"color", "rgb(calc(infinity) 0 0)", "rgb(255, 0, 0)"},
            {"color", "hsl(calc(60deg * 2) 100% 50%)", "rgb(0, 255, 0)"},
            {"color", "hsl(calc(60 * 2) calc(50% * 2) 50%)", "rgb(0, 255, 0)"},
            {"top", "calc(10% + 1px)", "calc(10% + 1px)"},
            {"width", "calc(1rem * var(--n))", "48px"},
            {"width", "calc(var(--m) * 2)", "5px"},
            {"width", "calc(1e3px)", "1000px"},
            {"width", "calc(5 / 2 * 10px / 5)", "5px"},
            {"width", "calc(1px - (2px - 3px))", "2px"},
            {"width", "calc(1px + (2px))", "3px"},
            {"font-weight", "calc(NaN)", "1"},
            {"font-weight", "calc(infinity)", "1000"},
            {"flex-grow", "calc(NaN)", "0"},
            {"border-top-width", "calc(NaN * 1px)", "0px"},
            {"border-top-width", "calc(0.3px)", "1px"},
            {"border-top-width", "calc(-0.3px)", "0px"},
            {"z-index", "calc(1.4999999)", "1"},
            {"width", "calc(((((1px)))))", "1px"},
            {"width", "calc(1px - -1px)", "2px"},
            {"width", "calc(2px*-1*-3)", "6px"},
            {"width", "calc(calc(1px) + calc(2px))", "3px"},
            {"width", "calc(100% / 3 - 2 * 1em - 2 * 1px)", "calc(33.3333% - 42px)"},
            {"width", "calc((100% - 10px) / 3)", "calc(33.3333% - 3.33333px)"},
            {"width", "calc(100% - (10% + 10px))", "calc(90% - 10px)"},
            {"color", "rgb(calc(NaN) 0 0)", "rgb(0, 0, 0)"},
            {"color", "hsl(calc(infinity * 1deg) 100% 50%)", "rgb(255, 0, 0)"},
            {"color", "rgb(0 0 0 / calc(50%))", "rgba(0, 0, 0, 0.5)"},
            {"color", "hwb(calc(100grad) 0% 0%)", "rgb(128, 255, 0)"},
            {
                "background-image",
                "linear-gradient(calc(0.25turn), red, blue calc(1 * 50%))",
                "linear-gradient(90deg, rgb(255, 0, 0), rgb(0, 0, 255) 50%)",
            },
            {
                "transition-timing-function",
                "linear(0, calc(1 / 2) calc(20% + 5%), 1)",
                "linear(0 0%, 0.5 25%, 1 100%)",
            },
            {"transition-timing-function", "steps(calc(0))", "steps(1)"},
            {"opacity", "calc(1px / 1em)", "0.05"},
            {"accent-color", "rgb(calc(1) 2 3)", "rgb(1, 2, 3)"},
            {"width", "calc(100px * (10% / 40px))", "25%"},
            {"width", "calc(10% * 10% / 1px)", "calc((10% * 10%) / 1px)"},
            {"width", "calc(1px * 10% / 1px)", "10%"},
            {"letter-spacing", "calc(1em + 1px)", "21px"},
            {"line-height", "calc(10% + 10px)", "12px"},
            {"line-height", "calc(150%)", "30px"},
            {"font-size", "calc(10% + 10px)", "12px"},
            {"transition-duration", "calc(1s + 500ms)", "1.5s"},
            {"transition-timing-function", "steps(calc(2.6), start)", "steps(3, start)"},
            {
                "box-shadow",
                "calc(1px + 1px) 2px calc(-1px) 3px red",
                "rgb(255, 0, 0) 2px 2px 0px 3px",
            },
            {"opacity", "calc(1 * (10% / 5%))", "1"},
            {"width", "calc(-1px / 0)", "0px"},
            {"width", "calc(1px * (0 / 0))", "0px"},
            {"height", "calc(1px / -0)", "0px"},
            {"width", "calc(1px * (1px / 10%))", "calc(1px * (1px / 10%))"},
        },
    };
    check_values(cases);
}

TEST_CASE("min(), max() and clamp() give the computed values of a browser") {
    constexpr std::array<MathCase, 50> cases = {
        {
            {"width", "min(100%, 300px)", "min(100%, 300px)"},
            {"width", "min(100% - 10px, 300px)", "min(100% - 10px, 300px)"},
            {"width", "min(50%, 25%)", "25%"},
            {"width", "min(10px, 20px, 5px)", "5px"},
            {"width", "min(10px)", "10px"},
            {"width", "max(10%, 30px)", "max(10%, 30px)"},
            {"width", "clamp(10px, 50%, 100px)", "clamp(10px, 50%, 100px)"},
            {"width", "clamp(10px, 5px, 3px)", "10px"},
            {"width", "clamp(none, 50%, 100px)", "min(50%, 100px)"},
            {"width", "calc(min(100%, 300px) / 2)", "calc(0.5 * min(100%, 300px))"},
            {"width", "calc(min(100%, 300px) + 10px)", "calc(10px + min(100%, 300px))"},
            {"width", "calc(10px + min(100%, 300px))", "calc(10px + min(100%, 300px))"},
            {"width", "calc(100% - min(10%, 30px))", "calc(100% - min(10%, 30px))"},
            {"width", "calc(100% * min(1, 2))", "100%"},
            {"font-size", "clamp(1rem, 50%, 3rem)", "16px"},
            {
                "background-position",
                "calc(100% - 4px) min(50%, 4px)",
                "calc(100% - 4px) min(50%, 4px)",
            },
            {
                "background-image",
                "linear-gradient(calc(45deg * 2), red calc(10% + 4px), blue min(50%, 9px))",
                "linear-gradient(90deg, rgb(255, 0, 0) calc(10% + 4px), rgb(0, 0, 255) min(50%, "
                "9px))",
            },
            {"background-color", "rgb(clamp(0, 300, 200), 0, 0)", "rgb(200, 0, 0)"},
            {"width", "calc(1px + max(2px, 3px) * 2)", "7px"},
            {"width", "max(0px, 10% - 100px)", "max(0px, 10% - 100px)"},
            {"width", "max(5%, 5px, 3px)", "max(5%, 5px, 3px)"},
            {"width", "max(5%, 3%, 3px)", "max(5%, 3%, 3px)"},
            {"width", "clamp(10%, 5px, 20%)", "clamp(10%, 5px, 20%)"},
            {"width", "clamp(none, 10%, none)", "10%"},
            {"width", "max(min(10%, 20px), 5px)", "max(min(10%, 20px), 5px)"},
            {"width", "calc(-1 * min(10%, 20px))", "calc(-1 * min(10%, 20px))"},
            {"width", "calc(1px - min(10%, 20px))", "calc(1px - min(10%, 20px))"},
            {"width", "calc(min(10%, 20px) * 2 * 3)", "calc(6 * min(10%, 20px))"},
            {
                "width",
                "calc(min(10%, 20px) + max(10%, 20px))",
                "calc(min(10%, 20px) + max(10%, 20px))",
            },
            {"width", "calc(2 * (min(10%, 20px) + 5px))", "calc(2 * (5px + min(10%, 20px)))"},
            {"height", "max(50%, 20px)", "max(50%, 20px)"},
            {"width", "calc(5px + min(10%, 20px))", "calc(5px + min(10%, 20px))"},
            {"width", "calc(5px + min(10%, 20px) + 3px + 5%)", "calc(5% + 8px + min(10%, 20px))"},
            {"width", "calc(5px - min(10%, 20px))", "calc(5px - min(10%, 20px))"},
            {"width", "calc(50% - min(10%, 20px) / 2)", "calc(50% - (0.5 * min(10%, 20px)))"},
            {
                "width",
                "calc(min(10%, 20px) * sign(5% - 1px))",
                "calc(min(10%, 20px) * sign(5% - 1px))",
            },
            {"width", "max(10%, 5px + 2%)", "max(10%, 2% + 5px)"},
            {"width", "clamp(10px, 50%, none)", "max(10px, 50%)"},
            {"width", "calc(min(10%, 20px) - 5px)", "calc(-5px + min(10%, 20px))"},
            {"width", "calc(-5px + min(10%, 20px))", "calc(-5px + min(10%, 20px))"},
            {"line-height", "min(150%, 20px)", "20px"},
            {"font-size", "min(150%, 20px)", "20px"},
            {"border-top-left-radius", "min(50%, 20px)", "min(50%, 20px)"},
            {
                "background-position",
                "right min(50%, 20px) top calc(10px + 5%)",
                "calc(100% - min(50%, 20px)) calc(5% + 10px)",
            },
            {"background-size", "min(50%, 20px) auto", "min(50%, 20px) auto"},
            {"transform-origin", "min(50%, 20px) 0px", "min(50%, 20px) 0px"},
            {
                "background-image",
                "linear-gradient(red calc(10% + 5px), blue min(50%, 30px))",
                "linear-gradient(rgb(255, 0, 0) calc(10% + 5px), rgb(0, 0, 255) min(50%, 30px))",
            },
            {"width", "min(10%, 20px, 30px, 5em)", "min(10%, 20px, 30px, 100px)"},
            {
                "width",
                "calc(min(10%, 20px) + min(10%, 20px))",
                "calc(min(10%, 20px) + min(10%, 20px))",
            },
            {"flex-basis", "min(10%, 5px)", "min(10%, 5px)"},
        },
    };
    check_values(cases);
}

TEST_CASE("round(), mod() and rem() give the computed values of a browser") {
    constexpr std::array<MathCase, 67> cases = {
        {
            {"width", "round(23px, 10px)", "20px"},
            {"width", "round(25px, 10px)", "30px"},
            {"width", "round(up, 21px, 10px)", "30px"},
            {"width", "round(down, 29px, 10px)", "20px"},
            {"width", "round(to-zero, 29px, 10px)", "20px"},
            {"margin-left", "round(-25px, 10px)", "-20px"},
            {"margin-left", "round(-26px, 10px)", "-30px"},
            {"margin-left", "round(up, -21px, 10px)", "-20px"},
            {"margin-left", "round(down, -21px, 10px)", "-30px"},
            {"margin-left", "round(to-zero, -29px, 10px)", "-20px"},
            {"margin-left", "round(-23px, -10px)", "-20px"},
            {"opacity", "round(0.6)", "1"},
            {"opacity", "round(up, 0.2)", "1"},
            {"width", "round(23px, 0px)", "0px"},
            {"width", "round(23px, infinity * 1px)", "0px"},
            {"width", "round(nearest, 23px, 5px)", "25px"},
            {"width", "round(33%, 10px)", "round(33%, 10px)"},
            {"width", "round(up, 33%, 100px)", "round(up, 33%, 100px)"},
            {"width", "round(33%, 10%)", "30%"},
            {"margin-left", "mod(18px, 5px)", "3px"},
            {"margin-left", "mod(-18px, 5px)", "2px"},
            {"margin-left", "mod(18px, -5px)", "-2px"},
            {"margin-left", "rem(18px, 5px)", "3px"},
            {"margin-left", "rem(-18px, 5px)", "-3px"},
            {"margin-left", "rem(18px, -5px)", "3px"},
            {"margin-left", "mod(18px, 0px)", "0px"},
            {"margin-left", "mod(18px, infinity * 1px)", "18px"},
            {"margin-left", "mod(-18px, infinity * 1px)", "0px"},
            {"margin-left", "rem(-18px, infinity * 1px)", "-18px"},
            {"width", "mod(100%, 30px)", "mod(100%, 30px)"},
            {"width", "rem(100%, 30px)", "rem(100%, 30px)"},
            {"z-index", "round(2.5)", "3"},
            {"width", "round(up, 100%, 3em)", "round(up, 100%, 60px)"},
            {"width", "calc(1px * round(2.5, 2))", "2px"},
            {"width", "calc(1px * mod(10, 3))", "1px"},
            {"width", "mod(33%, 10px)", "mod(33%, 10px)"},
            {"width", "rem(33%, 10px)", "rem(33%, 10px)"},
            {"width", "round(nearest, 33%, 10px)", "round(33%, 10px)"},
            {"width", "round(to-zero, 33%, 10px)", "round(to-zero, 33%, 10px)"},
            {"width", "calc(10px * round(1.2, 0.5))", "10px"},
            // Decimal numbers: each one is the nearest double.
            {"width", "round(up, 0.75rem, 0.25rem)", "12px"},
            {"opacity", "round(up, 0.75, 0.25)", "0.75"},
            {"opacity", "round(up, .75e0, 25e-2)", "0.75"},
            {"z-index", "round(up, 1.75 * 4)", "7"},
            {"width", "calc(100px * sign(0.75 - 3 / 4))", "0px"},
            {"margin-left", "calc(100px * round(up, -6.8, 0.2))", "-660px"},
            {"margin-left", "calc(100px * round(up, 14.4, 0.3))", "1470px"},
            {"margin-left", "calc(100px * round(up, 5.1, 0.15))", "510px"},
            {"margin-left", "calc(100px * round(down, 0.6, 0.01))", "59px"},
            {"margin-left", "calc(100px * round(down, -0.75, 0.15))", "-90px"},
            {"margin-left", "calc(100px * mod(1, 0.2))", "20px"},
            {"margin-left", "calc(100px * mod(-1, 0.2))", "0px"},
            {"margin-left", "calc(100px * mod(-1, 0.25))", "0px"},
            {"margin-left", "calc(100px * rem(-1, 0.2))", "-20px"},
            {"margin-left", "calc(100px * rem(7.5, 2))", "150px"},
            {"margin-left", "calc(100px * mod(-7.5, 2))", "50px"},
            {"margin-left", "calc(100px * mod(7.5, -2))", "-50px"},
            {"margin-left", "calc(1px * mod(1e15, 7))", "6px"},
            // The sign of a result of 0.
            {"left", "calc(1px * sign(1 / mod(-2, .5)))", "1px"},
            {"left", "calc(1px * sign(1 / mod(4, -2)))", "-1px"},
            {"left", "calc(1px * sign(1 / rem(-4, 2)))", "-1px"},
            {"left", "calc(1px * sign(1 / rem(4, -2)))", "1px"},
            {"left", "calc(1px * sign(1 / rem(-1 * 0, 5)))", "-1px"},
            {"left", "calc(1px * sign(1 / round(up, -.4, 1)))", "-1px"},
            {"left", "calc(1px * sign(1 / round(-.4, 1)))", "-1px"},
            {"left", "calc(1px * sign(1 / round(to-zero, -.4, 1)))", "-1px"},
            {"left", "calc(1px * sign(1 / round(down, .4, 1)))", "1px"},
        },
    };
    check_values(cases);
}

TEST_CASE("the other math functions give the computed values of a browser") {
    constexpr std::array<MathCase, 37> cases = {
        {
            {"width", "abs(-20px)", "20px"},
            {"width", "abs(10% - 100px)", "abs(10% - 100px)"},
            {"opacity", "abs(-0.5)", "0.5"},
            {"width", "calc(10px * sign(-5px))", "0px"},
            {"width", "calc(10px * sign(5px))", "10px"},
            {"width", "calc(10px * (2 + sign(10% - 5px)))", "calc(10px * (2 + sign(10% - 5px)))"},
            {"width", "calc(10px * sign(0))", "0px"},
            {"width", "calc(100px * sin(30deg))", "50px"},
            {"width", "calc(100px * sin(0.5))", "47.9426px"},
            {"width", "calc(100px * cos(60deg))", "50px"},
            {"width", "calc(100px * tan(45deg))", "100px"},
            {"width", "calc(100px * sin(pi / 2))", "100px"},
            {"width", "calc(100px * sin(infinity))", "0px"},
            {"width", "abs(10%)", "10%"},
            {"width", "hypot(10%, 1em)", "hypot(10%, 20px)"},
            {"width", "calc(1px * tan(-90deg))", "0px"},
            {"opacity", "sign(10%)", "1"},
            {"width", "calc(1px * progress(5px, 5px, 5px))", "0px"},
            {"width", "calc(1px * progress(6px, 5px, 5px))", "1px"},
            {"width", "calc(1px * progress(4px, 5px, 5px))", "0px"},
            {"width", "calc(10px * progress(20px, 0px, 10px))", "10px"},
            {"width", "calc(20px / sign(5% - 1px))", "calc(20px / sign(5% - 1px))"},
            {"width", "hypot(10%, 30px)", "hypot(10%, 30px)"},
            {"width", "calc(sqrt(4) * min(10%, 20px))", "calc(2 * min(10%, 20px))"},
            {"width", "calc(10px * exp(sign(10% - 100px)))", "calc(10px * exp(sign(10% - 100px)))"},
            {
                "width",
                "calc(10px * pow(2, sign(10% + 1px)))",
                "calc(10px * pow(2, sign(10% + 1px)))",
            },
            {"width", "calc(10px * log(8, 2))", "30px"},
            {"width", "calc(10px * (1 + sign(10% - 5px)))", "calc(10px * (1 + sign(10% - 5px)))"},
            {"width", "calc((1 + sign(10% - 5px)) * 10px)", "calc(10px * (1 + sign(10% - 5px)))"},
            {"width", "calc(10px * acos(2) / 1deg)", "0px"},
            {"width", "calc(1px * atan(infinity) / 1deg)", "90px"},
            {"width", "calc(1px * atan2(1, -1) / 1deg)", "135px"},
            {"width", "calc(1px * asin(0.5) / 1deg)", "30px"},
            {"width", "calc(1px * pow(0, 0))", "1px"},
            {"width", "calc(1px * pow(-8, 0.5))", "0px"},
            {"width", "calc(1px * log(e))", "1px"},
            {"width", "calc(1px * log(4, 1))", "0px"},
        },
    };
    check_values(cases);
}

TEST_CASE("a math function that a browser does not accept gives a warning") {
    // random(), sibling-index() and calc-size() are the functions that
    // Chrome has and the library does not.
    using InvalidCase = std::pair<std::string_view, std::string_view>;
    constexpr std::array<InvalidCase, 53> cases = {
        {
            {"width", "calc(1px + 2)"},
            {"width", "calc(2 * 3)"},
            {"width", "calc(0)"},
            {"width", "calc(1px * 1px)"},
            {"width", "calc(10px+5px)"},
            {"width", "calc()"},
            {"width", "calc(10px 5px)"},
            {"width", "min()"},
            {"width", "min(10px, 5)"},
            {"width", "clamp(10px, 50%)"},
            {"width", "calc(1deg * 1)"},
            {"opacity", "calc(50% + 0.1)"},
            {"transform", "rotate(calc(0))"},
            {"color", "rgb(calc(10% + 5) 0 0)"},
            {"overflow", "calc(1)"},
            {"width", "-calc(1px)"},
            {"width", "[calc(1px)]"},
            {"width", "calc([1px])"},
            {"width", "calc(1fr)"},
            {"width", "calc(auto)"},
            {"width", "round(23px)"},
            {"width", "round(23px, 5)"},
            {"width", "round(nearest, , 5px)"},
            {"width", "calc(100px * sin(10px))"},
            {"z-index", "calc(1px)"},
            {"width", "calc(1px--1px)"},
            {"width", "calc(1px -1px)"},
            {"width", "calc(1px +-1px)"},
            {"width", "calc(1px * 2 * 3px)"},
            {"width", "clamp(10px, none, 5px)"},
            {"width", "max(none, 1px)"},
            {"width", "round(1.3px)"},
            {"width", "calc(1px * pow(10%, 2))"},
            {"color", "rgb(calc(none) 0 0)"},
            {"color", "rgb(max(10%, 20) 0 0)"},
            {"background-image", "linear-gradient(calc(0), red, blue)"},
            {"transition-timing-function", "cubic-bezier(calc(2), 0, 1, 1)"},
            {"transition-timing-function", "cubic-bezier(calc(-1), 0, 1, 1)"},
            {"transition-timing-function", "steps(calc(-3), jump-none)"},
            {"width", "calc(1px + 1)"},
            {"transform", "translate(1px, calc(2))"},
            {"overflow-x", "calc(1)"},
            {"width", "calc(5px) 6px"},
            {"background-image", "radial-gradient(circle calc(10% + 5px), red, blue)"},
            {"border-top-width", "calc(10% + 1px)"},
            {"width", "calc(10% * 1px)"},
            {"width", "random(1px, 2px)"},
            {"width", "calc-size(auto, size)"},
            {"width", "calc(1px * sibling-index())"},
            {"width", "asin(1)"},
            {"width", "calc((1px)+ 2px)"},
            {"width", "calc((1px) +(2px))"},
            {"width", "calc(min(1px, 2px)- 2px)"},
        },
    };
    for (const auto& [property_name, value_text] : cases) {
        const std::string property(property_name);
        const std::string value(value_text);
        std::string css = "#a { ";
        css += property;
        css += ": ";
        css += value;
        css += " }";
        TestHost host;
        const InputFixture screen(host, R"(<div id="a"></div>)", css);
        REQUIRE(screen.ok());

        std::string warning = " the value '";
        warning += value;
        warning += "' of '";
        warning += property;
        warning += "' is not";
        const bool warned = host.diagnostics.text().contains(warning);
        if (!warned) {
            std::printf("%s: %s\n%s", property.c_str(), value.c_str(),
                        host.diagnostics.text().c_str());
        }
        CHECK(warned);
    }
}

TEST_CASE("math functions nest to 32 levels, and take 64 arguments") {
    // The limits are of the library: a browser accepts more.
    const auto nested = [](std::size_t depth) {
        std::string value = "calc";
        value.append(depth, '(');
        value += "1px";
        value.append(depth, ')');
        return value;
    };
    const auto smallest_of = [](std::size_t count) {
        std::string value = "min(100%";
        for (std::size_t index = 1; index < count; ++index) {
            value += ", ";
            value += std::to_string(index + 1);
            value += "px";
        }
        value += ')';
        return value;
    };
    TestHost host;
    const InputFixture screen(
        host,
        R"(<div id="a"></div><div id="b"></div>)"
        R"(<div id="c"></div><div id="d"></div>)",
        "div { width: 9px }\n#a { width: " + nested(32) + " }\n#b { width: " + nested(33) +
            " }\n#c { width: " + smallest_of(64) + " }\n#d { width: " + smallest_of(65) + " }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "width") == "1px");
    CHECK(screen.computed("b", "width") == "9px");
    CHECK(screen.computed("c", "width") == "2px");
    CHECK(screen.computed("d", "width") == "9px");
    CHECK(host.diagnostics.text().starts_with("warning menu.css:3:13 the value 'calc((("));
    CHECK(host.diagnostics.text().contains("warning menu.css:5:13 the value 'min(100%, 2px"));
}

TEST_CASE("a math function with var() follows the variable of each element") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="top"><div id="a"></div><div id="b"></div>)"
                              R"(<div id="c"></div></div>)",
                              "#top { --gap: 4px; width: 200px }\n"
                              "#top div { width: calc(100% - var(--gap) * 2); --grow: 2 }\n"
                              "#b { --gap: max(10%, 5px) }\n"
                              "#c { --gap: red }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "width") == "192px");
    CHECK(screen.computed("b", "width") == "160px");
    // The value is not valid at computed-value time, so the width is auto.
    CHECK(screen.computed("c", "width") == "200px");
}

TEST_CASE("a variable can hold a math function, and a part of one") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div><div id="c"></div>)",
                              "#a { --size: calc(10px + 20px); width: var(--size) }\n"
                              "#b { --size: min(50%, 90px); width: var(--size) }\n"
                              "#c { --sum: 1px + 2px; width: calc((var(--sum)) * 3) }");
    REQUIRE(screen.ok());

    CHECK(screen.computed("a", "width") == "30px");
    CHECK(screen.computed("b", "width") == "90px");
    CHECK(screen.computed("c", "width") == "9px");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("each element of a rule keeps the transition times that its math functions give") {
    TestHost host;
    const InputFixture screen(host,
                              R"(<div id="a" class="box"></div><div id="b" class="box"></div>)",
                              ".box { width: 0px; height: 9px; margin-left: calc(1px + 2px); "
                              "transition: width calc(1s / 2) linear, "
                              "height calc(3s - 1s) linear }\n"
                              ".box.on { width: 100px; height: 109px }");
    REQUIRE(screen.ok());
    for (const char* name : {"a", "b"}) {
        CHECK(rkui_element_add_class(screen.get(), screen.element(name), "on", 2) == RKUI_OK);
    }
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.25F) == RKUI_OK);

    for (const char* name : {"a", "b"}) {
        CHECK(screen.computed(name, "transition-duration") == "0.5s, 2s");
        CHECK(screen.computed(name, "width") == "50px");
        CHECK(screen.computed(name, "height") == "21.5px");
    }
}

TEST_CASE("math functions with a percentage paint as the px or percentages that they give") {
    using PaintCase = std::pair<std::string_view, std::string_view>;
    // The box is 100 x 40 px.
    constexpr std::array<PaintCase, 12> cases = {
        {
            // The sign of the sum decides, for a switch with no media query.
            {"margin-left: clamp(0px, (100% - 300px) * infinity, 8px)", "margin-left: 8px"},
            {"margin-left: clamp(0px, (100% - 900px) / 0, 8px)", "margin-left: 0px"},
            {"margin-left: min(9px, (1px * infinity) * (100% - 300px) / 1px)", "margin-left: 9px"},
            {
                "transform: translate(min(50%, 30px), calc(10% - 5px))",
                "transform: translate(30px, -1px)",
            },
            {
                "transform: rotate(30deg); transform-origin: max(10%, 20px) min(100%, 5px)",
                "transform: rotate(30deg); transform-origin: 20px 5px",
            },
            {"border-radius: min(50%, 8px) / max(25%, 8px)", "border-radius: 8px / 10px"},
            {"border-radius: calc(5% - 6px)", "border-radius: 0px"},
            {
                "background-image: linear-gradient(90deg, #f00 min(50%, 30px), #00f calc(100% - "
                "20px))",
                "background-image: linear-gradient(90deg, #f00 30%, #00f 80%)",
            },
            {
                "background-image: radial-gradient(max(10%, 25px) min(50%, 15px) at min(10%, 20px) "
                "calc(50% + 2px), #f00, #00f)",
                "background-image: radial-gradient(25px 15px at 10px 22px, #f00, #00f)",
            },
            {
                "background-image: linear-gradient(#f00, #00f); background-size: min(50%, 30px) "
                "max(10%, 8px); background-position: min(50%, 7px) max(50%, 3px)",
                "background-image: linear-gradient(#f00, #00f); background-size: 30px 8px; "
                "background-position: 7px 16px",
            },
            {
                "background-image: linear-gradient(#f00, #00f); background-size: 50px 20px; "
                "background-position: right min(50%, 7px) bottom max(50%, 3px)",
                "background-image: linear-gradient(#f00, #00f); background-size: 50px 20px; "
                "background-position: 43px 10px",
            },
            {
                "background-image: linear-gradient(#f00, #00f); background-size: calc(10% - 40px) "
                "20px",
                "background-image: linear-gradient(#f00, #00f); background-size: 0px 20px",
            },
        },
    };
    for (const auto& [math, plain] : cases) {
        const std::string actual = draw_list_of(math, {});
        const std::string expected = draw_list_of(plain, {});
        if (actual != expected) {
            std::printf("%s\n%s\n%s\n", std::string(math).c_str(), actual.c_str(),
                        expected.c_str());
        }
        CHECK(actual == expected);
    }
}

TEST_CASE("a transition of a math function paints the values between, as in a browser") {
    // The style before, the goal, and the style after a quarter of the time.
    using MoveCase = std::array<std::string_view, 3>;
    constexpr std::array<MoveCase, 5> cases = {
        {
            {
                "transform: translate(min(50%, 30px), 0px)",
                "transform: translate(10px, max(5%, 12px))",
                "transform: translate(25px, 3px)",
            },
            {
                "transform: translateX(min(50%, 30px))",
                "transform: rotate(90deg)",
                "transform: translateX(22.5px) rotate(22.5deg)",
            },
            {"border-radius: min(50%, 12px)", "border-radius: 4px", "border-radius: 10px"},
            {
                "transform: scale(2); transform-origin: min(50%, 30px) 0px",
                "transform-origin: 10px max(50%, 8px)",
                "transform: scale(2); transform-origin: 25px 5px",
            },
            {
                "background-image: linear-gradient(#f00, #00f); background-size: 50px 20px; "
                "background-position: right min(50%, 10px) top 0px",
                "background-position: 20px 0px",
                "background-image: linear-gradient(#f00, #00f); background-size: 50px 20px; "
                "background-position: 35px 0px",
            },
        },
    };
    for (const auto& [from, goal, quarter] : cases) {
        const std::string actual = draw_list_of(from, goal);
        const std::string expected = draw_list_of(quarter, {});
        if (actual != expected) {
            std::printf("%s\n%s\n%s\n", std::string(from).c_str(), actual.c_str(),
                        expected.c_str());
        }
        CHECK(actual == expected);
    }
}

TEST_CASE("a transition of a math function that turns back starts from its value now") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "#a { width: min(100%, 300px); height: 9px; "
                              "transition: width 1s linear }\n"
                              "#a.on { width: min(100%, 100px) }");
    REQUIRE(screen.ok());
    turn(screen, "a", true);
    CHECK(rkui_update(screen.get(), 0.5F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "200px");

    // The way back is a half of the way, so it takes a half of the time.
    turn(screen, "a", false);
    CHECK(screen.computed("a", "width") == "200px");
    CHECK(rkui_update(screen.get(), 0.25F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "250px");
    turn(screen, "a", true);
    CHECK(rkui_update(screen.get(), 0.375F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "175px");
    CHECK(rkui_update(screen.get(), 0.375F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "100px");
}

TEST_CASE("a transition to a new math function in each frame moves with no jump") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "#a { width: min(100%, 100px); height: 9px; "
                              "transition: width 0.5s linear }");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    double before = 100.0;
    std::size_t jumps = 0;
    for (int number = 1; number < 600; ++number) {
        const std::string style = "width: min(100%, " + std::to_string(100 + number) + "px)";
        CHECK(rkui_element_set_attribute(screen.get(), element, "style", 5, style.data(),
                                         style.size()) == RKUI_OK);
        CHECK(rkui_update(screen.get(), 0.016F) == RKUI_OK);
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        CHECK(rkui_element_get_layout(screen.get(), element, &layout) == RKUI_OK);
        const auto width = static_cast<double>(layout.border_box.width);
        jumps += width < before || width > before + 1.5 ? 1 : 0;
        before = width;
    }
    CHECK(jumps == 0);
    CHECK(before > 600.0);
}

TEST_CASE("a document with too many different math functions gives a warning") {
    constexpr int count = 65600;
    std::string html;
    for (int number = 0; number < count; ++number) {
        html += "<i style=\"width: min(100%, ";
        html += std::to_string(number);
        html += "px)\"></i>";
    }
    html += R"html(<i style="background: red min(10%, 0.5px) 0 / min(20%, 0.5px)"></i>)html";
    TestHost host;
    const InputFixture screen(host, html, "");
    REQUIRE(screen.ok());

    CHECK(host.diagnostics.text().contains(
        "the document has too many different math functions with a percentage: the value "
        "'min(100%, 65599px)' of 'width' has no effect"));
    CHECK(host.diagnostics.text().contains(
        "the document has too many different math functions with a percentage: the value "
        "'red min(10%, 0.5px) 0 / min(20%, 0.5px)' of 'background' has no effect"));
}

TEST_CASE("a percentage of background-position waits for the size, which can be negative") {
    constexpr std::array<MathCase, 9> cases = {
        {
            {"background-position", "min(0%, 100%) 0px", "min(0%, 100%) 0px"},
            {"background-position", "clamp(0%, 100%, 100%) 0px", "clamp(0%, 100%, 100%) 0px"},
            {"background-position", "calc(20% + 10%) max(10%, 5%)", "30% max(10%, 5%)"},
            {"background-position", "calc(2 * min(10%, 20%)) 0%", "calc(2 * min(10%, 20%)) 0%"},
            {"background-position", "abs(-10%) 0%", "abs(-10%) 0%"},
            {"background-position", "round(33%, 10%) 0%", "round(33%, 10%) 0%"},
            {"background-position", "calc(10px * sign(10%)) 0%", "calc(10px * sign(10%)) 0%"},
            // Other properties have a basis that is never negative.
            {"width", "min(0%, 100%)", "0%"},
            {"width", "min(0%, 10px)", "min(0%, 10px)"},
        },
    };
    check_values(cases);

    // The image is 200 px wide in a box of 100 px: 100% is -100px.
    constexpr std::string_view image = "background-image: linear-gradient(#f00, #00f); "
                                       "background-size: 200px 20px; ";
    using PaintCase = std::pair<std::string_view, std::string_view>;
    constexpr std::array<PaintCase, 4> positions = {
        {
            {"background-position: min(0%, 100%) 0px", "background-position: -100px 0px"},
            {"background-position: max(0%, 100%) 0px", "background-position: 0px 0px"},
            {"background-position: clamp(0%, 100%, 100%) 0px", "background-position: 0px 0px"},
            {"background-position: abs(50%) 0px", "background-position: 50px 0px"},
        },
    };
    for (const auto& [math, plain] : positions) {
        CHECK(draw_list_of(std::string(image) + std::string(math), {}) ==
              draw_list_of(std::string(image) + std::string(plain), {}));
    }
}

TEST_CASE("the text of a math function with a percentage of a number can be read again") {
    // A browser keeps 100% / 1000px as the author wrote it, and accepts no
    // product of an angle and a percentage.
    constexpr std::array<MathCase, 6> cases = {
        {
            {
                "width",
                "calc(100px * clamp(0, 100% / 1000px, 1))",
                "calc(100px * clamp(0, 0.1% / 1px, 1))",
            },
            {
                "width",
                "calc(100px * clamp(0, 0.1% / 1px, 1))",
                "calc(100px * clamp(0, 0.1% / 1px, 1))",
            },
            {
                "width",
                "calc(100px * max(2 * sin(50% / 100px), 1 + 10% / 10px))",
                "calc(100px * max(2 * sin(0.5% / 1px), 1% / 1px + 1))",
            },
            {
                "width",
                "calc(100px * max(2 * sin(0.5% / 1px), 1% / 1px + 1))",
                "calc(100px * max(2 * sin(0.5% / 1px), 1% / 1px + 1))",
            },
            {
                "width",
                "calc(100px * sin(1deg * 10% / 1px + 5deg))",
                "calc(100px * sin(10% * 1deg / 1px + 5deg))",
            },
            {
                "width",
                "calc(100px * sin(10% * 1deg / 1px + 5deg))",
                "calc(100px * sin(10% * 1deg / 1px + 5deg))",
            },
        },
    };
    check_values(cases);
}

// Gives the element "other" a math function that the document does not have.
static void add_formula(const InputFixture& screen, int number) {
    const std::string style = "width: min(100%, " + std::to_string(200 + number) + "px)";
    CHECK(rkui_element_set_attribute(screen.get(), screen.element("other"), "style", 5,
                                     style.data(), style.size()) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
}

TEST_CASE("math functions stay as they are when the library frees others") {
    TestHost host;
    const InputFixture screen(
        host, R"(<div id="hover"></div><div id="a"></div><div id="b"></div><div id="other"></div>)",
        "#hover { width: 20px; height: 10px }\n"
        "#hover:hover { width: 21px }\n"
        "#a, #b { width: 100px; height: 40px; background-repeat: no-repeat }\n"
        "#a { border-radius: min(50%, 8px) / max(25%, 7px); "
        "background-image: linear-gradient(90deg, #f00 min(50%, 31px), #00f max(9%, 81px)); "
        "background-size: min(50%, 32px) max(10%, 9px); "
        "background-position: min(50%, 6px) max(50%, 5px); "
        "transform: translate(min(50%, 33px), max(1%, 4px)) rotate(30deg); "
        "transform-origin: max(10%, 21px) min(100%, 3px) }\n"
        "#b { background-image: radial-gradient(max(10%, 25px) min(50%, 15px) at min(10%, 9px) "
        "max(5%, 12px), #f00, #00f); margin-left: min(50%, 16px) }");
    REQUIRE(screen.ok());
    const auto paint = [&screen] {
        rkui_draw_list draw_list{};
        draw_list.struct_size = sizeof(rkui_draw_list);
        CHECK(rkui_render(screen.get(), &draw_list) == RKUI_OK);
        // Only the first frame says that the list changed.
        const std::string text = draw_list_text(draw_list);
        return text.substr(text.find("vertices"));
    };
    const std::string expected = paint();
    std::size_t differences = 0;
    for (int number = 0; number < 600; ++number) {
        add_formula(screen, number);
        // A change of :hover computes one style again, and keeps the others.
        static_cast<void>(screen.move(5.0F, number % 2 == 0 ? 5.0F : 300.0F));
        CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
        differences += paint() == expected ? 0U : 1U;
    }
    CHECK(differences == 0);
}

TEST_CASE("a transition of math functions turns back in less time after the library frees others") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div><div id="other"></div>)",
                              "#a, #b { height: 9px; transition: all 1s linear }\n"
                              "#a { width: min(100%, 300px) }\n"
                              "#a.on { width: min(100%, 100px) }\n"
                              "#b { width: 100px; transform: translate(min(50%, 30px), 0px) }\n"
                              "#b.on { transform: translate(min(50%, 10px), 0px) }");
    REQUIRE(screen.ok());
    turn(screen, "a", true);
    turn(screen, "b", true);
    CHECK(rkui_update(screen.get(), 0.25F) == RKUI_OK);
    for (int number = 0; number < 600; ++number) {
        add_formula(screen, number);
    }
    turn(screen, "a", false);
    turn(screen, "b", false);
    CHECK(rkui_update(screen.get(), 0.25F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "300px");
    CHECK(screen.computed("b", "transform") == "translate(min(50%, 30px), 0px)");
}

TEST_CASE("math functions that change again and again do not need more and more memory") {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div><div id="b"></div>)",
                              "#a, #b { height: 9px; transition: width 1s linear }\n"
                              "#b { width: min(50%, 70px) }");
    REQUIRE(screen.ok());
    const rkui_element element = screen.element("a");
    std::size_t early_bytes = 0;
    constexpr int changes = 3000;
    for (int number = 0; number < changes; ++number) {
        const std::string style = "width: min(100%, " + std::to_string(100 + number) + "px)";
        CHECK(rkui_element_set_attribute(screen.get(), element, "style", 5, style.data(),
                                         style.size()) == RKUI_OK);
        CHECK(rkui_update(screen.get(), 0.5F) == RKUI_OK);
        if (number == changes / 3) {
            early_bytes = host.allocator.live_bytes(RKUI_MEMORY_TAG_DOCUMENT);
        }
    }
    CHECK(rkui_update(screen.get(), 2.0F) == RKUI_OK);

    CHECK(host.allocator.live_bytes(RKUI_MEMORY_TAG_DOCUMENT) <= early_bytes + (early_bytes / 4));
    CHECK(screen.computed("a", "width") == "800px");
    CHECK(screen.computed("b", "width") == "70px");
}

// Starts a transition of a math function with `allowed` more allocations of
// the host, and then ends it with all its memory. Gives true when the first
// allocations were enough.
static bool start_with_allocations(std::size_t allowed) {
    TestHost host;
    const InputFixture screen(host, R"(<div id="a"></div>)",
                              "#a { width: min(100%, 300px); height: 9px; "
                              "transition: width 1s linear }\n"
                              "#a.on { width: max(10%, 100px) }");
    if (!screen.ok()) {
        return false;
    }
    const rkui_element element = screen.element("a");
    host.allocator.fail_after(allowed);
    const rkui_result added = rkui_element_add_class(screen.get(), element, "on", 2);
    const rkui_result updated = rkui_update(screen.get(), 0.0F);
    host.allocator.fail_after(std::numeric_limits<std::size_t>::max());
    CHECK((updated == RKUI_OK || updated == RKUI_ERROR_OUT_OF_MEMORY));

    if (added != RKUI_OK) {
        CHECK(rkui_element_add_class(screen.get(), element, "on", 2) == RKUI_OK);
    }
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_update(screen.get(), 2.0F) == RKUI_OK);
    CHECK(screen.computed("a", "width") == "100px");
    CHECK(host.allocator.errors() == 0);
    return added == RKUI_OK && updated == RKUI_OK;
}

TEST_CASE("a math function without host memory gives an error, and works after it") {
    constexpr std::size_t enough = 1000;
    std::size_t allowed = 0;
    while (allowed < enough && !start_with_allocations(allowed)) {
        ++allowed;
    }
    CHECK(allowed > 0);
    CHECK(allowed < enough);
}
