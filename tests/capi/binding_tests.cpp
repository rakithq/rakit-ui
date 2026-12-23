// Tests of data models and bindings through the C API: {{ }}, data-model,
// data-if, data-for, data-class-NAME and host functions in expressions.
#include "binding_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::bind_text;
using rakit::test::binding_of;
using rakit::test::BindingFixture;
using rakit::test::messages;
using rakit::test::same;
using rakit::test::Show;
using rakit::test::SlotList;
using rakit::test::TestContext;
using rakit::test::TestHost;
using rakit::test::TextList;

TEST_CASE("{{ }} in text shows the values of a model: numbers, texts and booleans") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="hud" data-model="player">{{name}} has {{score}} points,
{{lives}} lives, {{speed}} speed, {{ratio}} ratio, alive: {{alive}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model player = screen.model("player");
    const char* name = "Ana";
    const std::int32_t score = 1200;
    const double lives = 3.0;
    const float speed = 1.5F;
    const double ratio = 0.25;
    const bool alive = true;
    bind_text(screen.get(), player, "name", name);
    bind(screen.get(), player, "score", RKUI_BINDING_INT32, &score);
    bind(screen.get(), player, "lives", RKUI_BINDING_DOUBLE, &lives);
    bind(screen.get(), player, "speed", RKUI_BINDING_FLOAT, &speed);
    bind(screen.get(), player, "ratio", RKUI_BINDING_DOUBLE, &ratio);
    bind(screen.get(), player, "alive", RKUI_BINDING_BOOLEAN, &alive);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("hud"),
               "Ana has 1200 points,\n3 lives, 1.5 speed, 0.25 ratio, alive: true"));
    CHECK(messages(host).empty());
}

TEST_CASE("a host value that changes shows after the next update") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="score" data-model="hud">Score: {{score}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model hud = screen.model("hud");
    std::int32_t score = 10;
    bind(screen.get(), hud, "score", RKUI_BINDING_INT32, &score);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("score"), "Score: 10"));
    score = 25;
    CHECK(same(screen.text("score"), "Score: 10"));
    REQUIRE(screen.update());
    CHECK(same(screen.text("score"), "Score: 25"));
}

TEST_CASE("a text value that changes shows after the next update, also a longer one") {
    // "Bo" to "Cy" keeps the length.
    TestHost host;
    BindingFixture screen(host, R"(<p id="name" data-model="hud">{{name}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model hud = screen.model("hud");
    std::array<char, 32> name{"Bo"};
    bind_text(screen.get(), hud, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("name"), "Bo"));
    std::snprintf(name.data(), name.size(), "Bartholomew");
    REQUIRE(screen.update());
    CHECK(same(screen.text("name"), "Bartholomew"));
    std::snprintf(name.data(), name.size(), "Bo");
    REQUIRE(screen.update());
    CHECK(same(screen.text("name"), "Bo"));
    std::snprintf(name.data(), name.size(), "Cy");
    REQUIRE(screen.update());
    CHECK(same(screen.text("name"), "Cy"));
}

TEST_CASE("{{ }} in an attribute value gives the value, also in class and style") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<div data-model="ui"><div id="box" title="Level {{level}} of 9"
class="panel {{theme}}" style="width: {{width}}px"></div></div>)",
                          ".panel { height: 10px } .dark { background-color: #010203 }");
    REQUIRE(screen.ok());
    const rkui_model panel = screen.model("ui");
    const std::int32_t level = 4;
    const char* theme = "dark";
    double width = 120.0;
    bind(screen.get(), panel, "level", RKUI_BINDING_INT32, &level);
    bind_text(screen.get(), panel, "theme", theme);
    bind(screen.get(), panel, "width", RKUI_BINDING_DOUBLE, &width);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("box", "title"), "Level 4 of 9"));
    CHECK(same(screen.attribute("box", "class"), "panel dark"));
    CHECK(same(screen.style("box", "background-color"), "rgb(1, 2, 3)"));
    CHECK(same(screen.style("box", "width"), "120px"));
    width = 64.0;
    REQUIRE(screen.update());
    CHECK(same(screen.style("box", "width"), "64px"));
}

TEST_CASE("text changes keep the values of a bound style attribute, and an attribute change "
          "after them takes effect") {
    // The bound style attribute has its text in the bound tree, so the
    // style must stay valid when only text changes make new trees.
    TestHost host;
    BindingFixture screen(host,
                          R"(<div data-model="ui"><p id="label" style="font-family: {{family}};
width: {{width}}px">{{name}}</p></div>)",
                          "", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model model = screen.model("ui");
    const char* family = "Gamer Sans";
    std::array<char, 32> name{"Bo"};
    double width = 120.0;
    bind_text(screen.get(), model, "family", family);
    bind_text(screen.get(), model, "name", name.data());
    bind(screen.get(), model, "width", RKUI_BINDING_DOUBLE, &width);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const auto show = [&](const char* next) {
        std::snprintf(name.data(), name.size(), "%s", next);
        CHECK(screen.update());
        CHECK(same(screen.text("label"), next));
        CHECK(same(screen.style("label", "font-family"), "\"Gamer Sans\""));
        CHECK(same(screen.style("label", "width"), "120px"));
    };
    show("Cy");
    show("Dee");
    show("Bartholomew");
    width = 64.0;
    REQUIRE(screen.update());
    CHECK(same(screen.style("label", "width"), "64px"));
    CHECK(same(screen.style("label", "font-family"), "\"Gamer Sans\""));
}

TEST_CASE("a number shows in the form of JavaScript, and a float as its shortest text") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="n">
<p id="a">{{a}}</p><p id="b">{{b}}</p><p id="c">{{c}}</p><p id="d">{{d}}</p>
<p id="e">{{e}}</p><p id="f">{{f}}</p><p id="g">{{g}}</p><p id="h">{{h}}</p>
<p id="i">{{i}}</p><p id="j">{{j}}</p><p id="k">{{k}}</p><p id="l">{{l}}</p>
<p id="m">{{m}}</p><p id="o">{{o}}</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model numbers = screen.model("n");
    const std::array values = {
        0.1 + 0.2,
        1e21,
        123456789012345680000.0,
        1e-7,
        0.000001,
        -0.0,
        -1.5,
        std::numeric_limits<double>::quiet_NaN(),
        -std::numeric_limits<double>::infinity(),
        5e-324,
        1.7976931348623157e308,
        100.0,
    };
    const std::string_view names = "abcdefghijkl";
    for (std::size_t index = 0; index < values.size(); ++index) {
        bind(screen.get(), numbers, names.substr(index, 1), RKUI_BINDING_DOUBLE, &values.at(index));
    }
    const float tenth = 0.1F;
    const float large = 3.4028235e38F;
    bind(screen.get(), numbers, "m", RKUI_BINDING_FLOAT, &tenth);
    bind(screen.get(), numbers, "o", RKUI_BINDING_FLOAT, &large);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "0.30000000000000004"));
    CHECK(same(screen.text("b"), "1e+21"));
    CHECK(same(screen.text("c"), "123456789012345680000"));
    CHECK(same(screen.text("d"), "1e-7"));
    CHECK(same(screen.text("e"), "0.000001"));
    CHECK(same(screen.text("f"), "0"));
    CHECK(same(screen.text("g"), "-1.5"));
    CHECK(same(screen.text("h"), "NaN"));
    CHECK(same(screen.text("i"), "-Infinity"));
    CHECK(same(screen.text("j"), "5e-324"));
    CHECK(same(screen.text("k"), "1.7976931348623157e+308"));
    CHECK(same(screen.text("l"), "100"));
    CHECK(same(screen.text("m"), "0.1"));
    CHECK(same(screen.text("o"), "3.4028235e+38"));
}

TEST_CASE("a float binding is the value of its shortest text in an expression") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="n">{{volume == 0.1}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model numbers = screen.model("n");
    const float volume = 0.1F;
    bind(screen.get(), numbers, "volume", RKUI_BINDING_FLOAT, &volume);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "true"));
}

TEST_CASE("a manual binding gets a new value only after mark_dirty of its name") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{a}}</p><p id="c">{{c}}</p>
</div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::int32_t manual = 1;
    std::int32_t checked = 1;
    bind(screen.get(), menu, "a", RKUI_BINDING_INT32, &manual, RKUI_BINDING_MANUAL);
    bind(screen.get(), menu, "c", RKUI_BINDING_INT32, &checked);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    manual = 2;
    checked = 2;
    REQUIRE(screen.update());
    CHECK(same(screen.text("a") + screen.text("c"), "12"));
    CHECK(rkui_model_mark_dirty(screen.get(), menu, "a", 1) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a") + screen.text("c"), "22"));
    CHECK(rkui_model_mark_dirty(screen.get(), menu, "x", 1) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("mark_dirty with no name marks all manual bindings of the model") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{a}}</p><p id="b">{{b}}</p>
</div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::int32_t first = 1;
    std::int32_t second = 1;
    bind(screen.get(), menu, "a", RKUI_BINDING_INT32, &first, RKUI_BINDING_MANUAL);
    bind(screen.get(), menu, "b", RKUI_BINDING_INT32, &second, RKUI_BINDING_MANUAL);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    first = 3;
    second = 3;
    REQUIRE(screen.update());
    CHECK(same(screen.text("a") + screen.text("b"), "11"));
    CHECK(rkui_model_mark_dirty(screen.get(), menu, nullptr, 0) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a") + screen.text("b"), "33"));
}

TEST_CASE("names with dots are names of a model, and an inner data-model hides the outer one") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="settings"><p id="a">{{audio.music}}</p>
<div data-model="hud"><p id="b">{{score}}</p><p id="c">{{audio.music}}</p></div></div>)");
    REQUIRE(screen.ok());
    const rkui_model settings = screen.model("settings");
    const rkui_model hud = screen.model("hud");
    const double music = 0.75;
    const std::int32_t score = 9;
    bind(screen.get(), settings, "audio.music", RKUI_BINDING_DOUBLE, &music);
    bind(screen.get(), hud, "score", RKUI_BINDING_INT32, &score);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "0.75"));
    CHECK(same(screen.text("b"), "9"));
    CHECK(same(screen.text("c"), ""));
    CHECK(same(messages(host), "error screen.html:2:58 the value 'audio.music' is not "
                               "bound in the model 'hud'\n"));
}

TEST_CASE("a model made after the load shows its values at the next update") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="late">{{x}}</p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), ""));
    const rkui_model late = screen.model("late");
    const std::int32_t count = 5;
    bind(screen.get(), late, "x", RKUI_BINDING_INT32, &count);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "5"));
}

TEST_CASE("an unknown model gives one error at data-model, and its bindings report nothing") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="nope">{{x}} {{y}}</p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    CHECK(messages(host).empty());
    REQUIRE(screen.update());
    REQUIRE(screen.update());
    CHECK(same(messages(host), "error screen.html:1:64 the model 'nope' is not registered\n"));
}

TEST_CASE("an unknown value gives one error until the value is found, then again when lost") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">[{{x}}]</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("a"), "[]"));
    const std::int32_t count = 1;
    bind(screen.get(), menu, "x", RKUI_BINDING_INT32, &count);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "[1]"));
    CHECK(rkui_model_bind(screen.get(), menu, "x", 1, nullptr) == RKUI_OK);
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("a"), "[]"));
    const std::string error =
        "error screen.html:1:70 the value 'x' is not bound in the model 'm'\n";
    CHECK(same(messages(host), error + error));
}

TEST_CASE("a destroyed model shows no values, and its handle is not valid") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{x}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::int32_t count = 1;
    bind(screen.get(), menu, "x", RKUI_BINDING_INT32, &count);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "1"));
    CHECK(rkui_model_destroy(screen.get(), menu) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), ""));
    CHECK(rkui_model_destroy(screen.get(), menu) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_model_bind(screen.get(), menu, "x", 1, nullptr) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_model_mark_dirty(screen.get(), menu, nullptr, 0) == RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_model_destroy(screen.get(), 0) == RKUI_OK);
    // A model with the same name is a new model.
    const rkui_model again = screen.model("m");
    CHECK(again != menu);
    CHECK(rkui_model_destroy(screen.get(), screen.document()) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("model create and destroy reject arguments that are not valid") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model menu = 7;
    CHECK(rkui_model_create(nullptr, "m", 1, &menu) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(menu == 0);
    CHECK(rkui_model_create(context.get(), "m", 0, &menu) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_model_create(context.get(), nullptr, 1, &menu) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_model_create(context.get(), "m", 1, nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    REQUIRE(rkui_model_create(context.get(), "m", 1, &menu) == RKUI_OK);
    rkui_model twice = 7;
    CHECK(rkui_model_create(context.get(), "m", 1, &twice) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(twice == 0);
    CHECK(rkui_model_destroy(nullptr, menu) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("model bind and mark_dirty reject arguments that are not valid") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(context.get(), "m", 1, &menu) == RKUI_OK);
    const std::int32_t value = 0;
    rkui_binding binding = binding_of(RKUI_BINDING_INT32, &value);
    CHECK(rkui_model_bind(nullptr, menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_model_bind(context.get(), menu, "x", 0, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_model_bind(context.get(), menu, nullptr, 1, &binding) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    binding.type = RKUI_BINDING_LIST + 1;
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    binding = binding_of(RKUI_BINDING_INT32, &value, 4);
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    binding = binding_of(RKUI_BINDING_INT32, nullptr);
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    binding = binding_of(RKUI_BINDING_LIST, nullptr);
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    binding = binding_of(RKUI_BINDING_INT32, &value);
    binding.struct_size = offsetof(rkui_binding, capacity) - 1;
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_STRUCT_SIZE);
    // The first version of the struct had no capacity.
    binding.struct_size = offsetof(rkui_binding, capacity);
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_OK);
    // A text that the library can write needs room for the zero.
    std::array<char, 4> text{};
    binding = binding_of(RKUI_BINDING_STRING, text.data(), RKUI_BINDING_WRITABLE);
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_ARGUMENT);
    binding.struct_size = sizeof(rkui_binding) + 1;
    CHECK(rkui_model_bind(context.get(), menu, "x", 1, &binding) == RKUI_ERROR_INVALID_STRUCT_SIZE);
    // Removing a name with no binding does nothing.
    CHECK(rkui_model_bind(context.get(), menu, "y", 1, nullptr) == RKUI_OK);
    CHECK(rkui_model_mark_dirty(nullptr, menu, nullptr, 0) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_model_mark_dirty(context.get(), menu, nullptr, 1) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("a binding with no data-model around it gives a warning at load") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">{{x}}</p><p title="{{y}}" data-if="z"></p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::string warning =
        " a binding needs an element with data-model around it: it shows no value\n";
    CHECK(same(messages(host), "warning screen.html:1:52" + warning + "warning screen.html:1:71" +
                                   warning + "warning screen.html:1:87" + warning));
    CHECK(same(screen.text("a"), ""));
}

TEST_CASE("a {{ }} with a bad expression or no end gives a warning and shows as written") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{x y}} and {{x</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::int32_t count = 1;
    bind(screen.get(), menu, "x", RKUI_BINDING_INT32, &count);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(messages(host),
               "warning screen.html:1:71 the {{ }} expression is not valid: expected an operator "
               "or the end\n"
               "warning screen.html:1:79 the binding has no '}}': it shows as written\n"));
    CHECK(same(screen.text("a"), "{{x y}} and {{x"));
}

TEST_CASE("a text that is not valid UTF-8 shows U+FFFD for each bad byte, with one warning") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{name}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::array<char, 4> name{'a', '\xFF', 'b', '\0'};
    bind_text(screen.get(), menu, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "a\xEF\xBF\xBD"
                                 "b"));
    CHECK(same(messages(host), "warning :0:0 the text of 'name' in the model 'm' is not "
                               "valid UTF-8: each bad byte shows as U+FFFD\n"));
}

TEST_CASE("get_attribute follows the buffer rules of get_computed_style") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" Title="Hello">Hi <b>there</b>!</p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "TITLE"), "Hello"));
    CHECK(same(screen.attribute("a", "lang"), "(none)"));
    CHECK(same(screen.text("a"), "Hi there!"));
    const rkui_element paragraph = screen.element("a");
    std::array<char, 4> small{'x', 'x', 'x', 'x'};
    std::size_t length = 0;
    std::uint32_t has = 0;
    CHECK(rkui_element_get_attribute(screen.get(), paragraph, "title", 5, small.data(),
                                     small.size(), &length, &has) == RKUI_OK);
    CHECK(length == 5);
    CHECK(has == 1);
    CHECK(small[0] == 'x');
    CHECK(rkui_element_get_attribute(screen.get(), paragraph, "title", 5, nullptr, 0, &length,
                                     nullptr) == RKUI_OK);
    CHECK(rkui_element_get_attribute(nullptr, paragraph, "title", 5, nullptr, 0, &length, &has) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(length == 0);
    CHECK(has == 0);
    CHECK(rkui_element_get_attribute(screen.get(), paragraph, "title", 5, nullptr, 1, &length,
                                     &has) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_attribute(screen.get(), paragraph, nullptr, 0, nullptr, 0, &length,
                                     &has) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_attribute(screen.get(), paragraph, "title", 5, nullptr, 0, nullptr,
                                     &has) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_attribute(screen.get(), paragraph + 1, "title", 5, nullptr, 0, &length,
                                     &has) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("get_text follows the buffer rules of get_computed_style") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a">Hi <b>there</b>!</p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element paragraph = screen.element("a");
    std::array<char, 4> small{'x', 'x', 'x', 'x'};
    std::size_t length = 0;
    CHECK(rkui_element_get_text(screen.get(), paragraph, small.data(), small.size(), &length) ==
          RKUI_OK);
    CHECK(length == 9);
    CHECK(small[0] == 'x');
    CHECK(rkui_element_get_text(nullptr, paragraph, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_text(screen.get(), paragraph, nullptr, 1, &length) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_text(screen.get(), paragraph, nullptr, 0, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_text(screen.get(), 0, nullptr, 0, &length) == RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("an update with bound values that did not change allocates nothing and draws nothing") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{name}} {{x}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::int32_t count = 1;
    const char* name = "Ana";
    bind(screen.get(), menu, "x", RKUI_BINDING_INT32, &count);
    bind_text(screen.get(), menu, "name", name);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    const std::size_t before = host.allocator.total_allocations();
    REQUIRE(screen.update());
    CHECK(host.allocator.total_allocations() == before);
    CHECK(rkui_render(screen.get(), &list) == RKUI_OK);
    CHECK(list.changed == 0);
}

namespace {

// An inventory of 5 columns with an item whose place is in the model.
struct GridFixture {
    std::int32_t column = 2;
    std::int32_t row = 1;
    std::int32_t width = 3;
    TestHost host;
    BindingFixture screen{host, R"html(<body style="margin: 0"><div data-model="bag"
style="display: grid; width: 100px; grid-template-columns: repeat(5, 1fr); grid-auto-rows: 20px">
<p id="item" style="margin: 0; grid-column: {{x}} / span {{width}}; grid-row: {{y}}"></p>
<p id="other" style="margin: 0"></p></div></body>)html"};

    GridFixture() {
        REQUIRE(screen.ok());
        const rkui_model bag = screen.model("bag");
        bind(screen.get(), bag, "x", RKUI_BINDING_INT32, &column);
        bind(screen.get(), bag, "y", RKUI_BINDING_INT32, &row);
        bind(screen.get(), bag, "width", RKUI_BINDING_INT32, &width);
        REQUIRE(screen.load());
        REQUIRE(screen.update());
    }

    [[nodiscard]] rkui_rect box(std::string_view name) const {
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        CHECK(rkui_element_get_layout(screen.get(), screen.element(name), &layout) == RKUI_OK);
        return layout.border_box;
    }
};

} // namespace

TEST_CASE("a bound value gives the place of a grid item") {
    GridFixture bag;
    CHECK(bag.box("item").x == 20.0F);
    CHECK(bag.box("item").width == 60.0F);
    CHECK(bag.box("other").x == 0.0F);
    bag.column = 1;
    bag.width = 2;
    REQUIRE(bag.screen.update());
    CHECK(bag.box("item").x == 0.0F);
    CHECK(bag.box("item").width == 40.0F);
    CHECK(bag.box("other").x == 40.0F);
    CHECK(messages(bag.host).empty());
}

TEST_CASE("an update of a grid with no change allocates nothing and draws nothing") {
    const GridFixture bag;
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(bag.screen.get(), &list) == RKUI_OK);
    const std::size_t before = bag.host.allocator.total_allocations();
    REQUIRE(bag.screen.update());
    CHECK(bag.host.allocator.total_allocations() == before);
    CHECK(rkui_render(bag.screen.get(), &list) == RKUI_OK);
    CHECK(list.changed == 0);
}

namespace {

// Loads a document with bindings and updates it twice with a change between,
// with no memory after `limit` allocations. Gives true when all steps
// worked.
bool bind_with_memory_limit(std::size_t limit) {
    TestHost host;
    host.files.add("screen.html", R"html(<div data-model="m"><p title="{{name}}">{{x}}</p>
<p style="width: {{x}}px">{{name}} {{name}}</p></div>)html");
    bool done = false;
    {
        const TestContext context(host);
        CHECK(context.ok());
        rkui_model menu = 0;
        std::int32_t count = 1;
        std::array<char, 16> name{"Ana"};
        host.allocator.fail_after(limit);
        const rkui_result made = rkui_model_create(context.get(), "m", 1, &menu);
        const rkui_binding number = binding_of(RKUI_BINDING_INT32, &count);
        const rkui_binding text = binding_of(RKUI_BINDING_STRING, name.data());
        const rkui_result bound_x =
            made == RKUI_OK ? rkui_model_bind(context.get(), menu, "x", 1, &number) : made;
        const rkui_result bound_name =
            made == RKUI_OK ? rkui_model_bind(context.get(), menu, "name", 4, &text) : made;
        rkui_document document = 0;
        const rkui_result loaded = rkui_document_load(context.get(), "screen.html", 11, &document);
        const rkui_result first = rkui_update(context.get(), 0.0F);
        count = 22;
        std::snprintf(name.data(), name.size(), "Bartholomew");
        const rkui_result second = rkui_update(context.get(), 0.0F);
        for (const rkui_result result : {made, bound_x, bound_name, loaded, first, second}) {
            CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        }
        done = made == RKUI_OK && bound_x == RKUI_OK && bound_name == RKUI_OK &&
               loaded == RKUI_OK && first == RKUI_OK && second == RKUI_OK;
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    return done;
}

} // namespace

TEST_CASE("out of memory in models, binds, a load or an update with bindings leaks nothing") {
    std::size_t limit = 0;
    while (limit < 2000 && !bind_with_memory_limit(limit)) {
        ++limit;
    }
    CHECK(limit < 2000);
}

TEST_CASE("data-if keeps its element only while the value is true") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="all" data-model="m">A<p id="b" data-if="show">B</p>C
</div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    bool show = false;
    bind(screen.get(), menu, "show", RKUI_BINDING_BOOLEAN, &show);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("all"), "AC\n"));
    CHECK(screen.element("b") == 0);
    show = true;
    REQUIRE(screen.update());
    CHECK(same(screen.text("all"), "ABC\n"));
    CHECK(screen.element("b") != 0);
}

TEST_CASE("a handle of an element that data-if removes is not valid until the element is back") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="b" data-if="show">B</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    bool show = true;
    bind(screen.get(), menu, "show", RKUI_BINDING_BOOLEAN, &show);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element paragraph = screen.element("b");
    REQUIRE(paragraph != 0);
    std::size_t length = 0;
    show = false;
    REQUIRE(screen.update());
    CHECK(rkui_element_get_text(screen.get(), paragraph, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
    show = true;
    REQUIRE(screen.update());
    CHECK(rkui_element_get_text(screen.get(), paragraph, nullptr, 0, &length) == RKUI_OK);
    CHECK(length == 1);
}

TEST_CASE("data-for repeats its element for each item, with the values of the item") {
    TestHost host;
    BindingFixture screen(host, R"(<ul id="list" data-model="m"><li data-for="slot in slots"
id="slot-{{slot.name}}">{{slot.name}}: {{slot.level}};</li></ul>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {3, 7}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Ana: 3;Bo: 7;"));
    CHECK(same(screen.text("slot-Bo"), "Bo: 7;"));
    slots.names.emplace_back("Cy");
    slots.levels.push_back(1);
    slots.levels.at(0) = 4;
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Ana: 4;Bo: 7;Cy: 1;"));
    slots.names.clear();
    slots.levels.clear();
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), ""));
    CHECK(same(messages(host), ""));
}

TEST_CASE("an item with an empty name is the value of the item itself") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><span data-for="size in sizes"
>[{{size}}]</span></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList sizes{.texts = {"1280x720", "1920x1080"}};
    bind_list(screen.get(), menu, "sizes", sizes.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "[1280x720][1920x1080]"));
}

TEST_CASE("data-if on a data-for element can use the item, because data-for comes first") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><span data-for="slot in slots"
data-if="slot.level > 2">{{slot.name}} </span></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo", "Cy"}, .levels = {3, 1, 5}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Ana Cy "));
}

TEST_CASE("data-class-NAME adds the class NAME in lower case while the value is true") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a" class="item"
data-class-isActive="active" data-class-gone="!active"></p><p id="b" data-class-on="active"></p>
</div>)",
                          ".isactive { color: #ff0000 }");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    bool active = true;
    bind(screen.get(), menu, "active", RKUI_BINDING_BOOLEAN, &active);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "class"), "item isactive"));
    CHECK(same(screen.attribute("b", "class"), "on"));
    CHECK(same(screen.style("a", "color"), "rgb(255, 0, 0)"));
    active = false;
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "class"), "item gone"));
    CHECK(same(screen.attribute("b", "class"), "(none)"));
    CHECK(same(screen.style("a", "color"), "rgb(0, 0, 0)"));
}

TEST_CASE("handles of normal elements stay valid when the tree changes, handles of copies not") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="title">{{title}}</p>
<p data-for="slot in slots" id="slot-{{slot.name}}">{{slot.name}}</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::array<char, 16> title{"Load"};
    bind_text(screen.get(), menu, "title", title.data());
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element heading = screen.element("title");
    const rkui_element copy = screen.element("slot-Bo");
    REQUIRE(copy != 0);
    std::size_t length = 0;
    // A change of text only keeps the nodes, so both handles stay valid.
    std::snprintf(title.data(), title.size(), "Save");
    REQUIRE(screen.update());
    CHECK(rkui_element_get_text(screen.get(), copy, nullptr, 0, &length) == RKUI_OK);
    slots.names.emplace_back("Cy");
    REQUIRE(screen.update());
    CHECK(rkui_element_get_text(screen.get(), copy, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(rkui_element_get_text(screen.get(), heading, nullptr, 0, &length) == RKUI_OK);
    CHECK(length == 4);
    CHECK(screen.element("slot-Bo") != 0);
}

TEST_CASE("a data-for with an unknown list or a bad value gives one error or a warning") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p data-for="slot in nothing"></p>
<p data-for="slot of slots"></p><p data-for="slot in slots">{{slot.age}}</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(messages(host),
               "warning screen.html:2:14 the data-for value is not valid: expected 'item in "
               "list', such as 'slot in slots'\n"
               "error screen.html:1:75 the list 'nothing' is not bound in the model 'm'\n"
               "error screen.html:2:63 the item 'slot' has no value 'age'\n"));
}

TEST_CASE("a list shows at most 10000 items, with one warning") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="all" data-model="m"><i data-for="dot in dots"
>.</i></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList dots;
    dots.texts.assign(10'001, "");
    bind_list(screen.get(), menu, "dots", dots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(screen.text("all").size() == 10'000);
    CHECK(same(messages(host), "warning screen.html:1:84 the list 'dots' has more than 10000 "
                               "items: only the first 10000 show\n"));
}

TEST_CASE("a manual list calls its functions only after mark_dirty") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><i data-for="slot in slots"
>{{slot.name}}</i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding(RKUI_BINDING_MANUAL));
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::size_t binds = slots.binds;
    slots.names.emplace_back("Bo");
    REQUIRE(screen.update());
    CHECK(slots.binds == binds);
    CHECK(same(screen.text("list"), "Ana"));
    CHECK(rkui_model_mark_dirty(screen.get(), menu, "slots", 5) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "AnaBo"));
}

TEST_CASE("rkui_item_bind works only during bind_item, and an item cannot have a list") {
    TestHost host;
    BindingFixture screen(host, R"(<p data-model="m"><i data-for="slot in slots"></i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(slots.last_item != nullptr);
    const std::int32_t value = 1;
    const rkui_binding number = binding_of(RKUI_BINDING_INT32, &value);
    CHECK(rkui_item_bind(slots.last_item, "late", 4, &number) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_item_bind(nullptr, "late", 4, &number) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("a list item cannot bind a list") {
    struct Nested {
        rkui_result result = RKUI_OK;
        static std::uint32_t count(void* /*user_data*/) { return 1; }
        static void bind_item(void* user_data, std::uint32_t /*index*/, rkui_item* item) {
            auto* self = static_cast<Nested*>(user_data);
            rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
            list.list.user_data = self;
            list.list.count = &count;
            list.list.bind_item = &bind_item;
            self->result = rkui_item_bind(item, "inner", 5, &list);
        }
    };
    TestHost host;
    BindingFixture screen(host, R"(<p data-model="m"><i data-for="row in rows"></i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    Nested nested;
    rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
    list.list.user_data = &nested;
    list.list.count = &Nested::count;
    list.list.bind_item = &Nested::bind_item;
    bind_list(screen.get(), menu, "rows", list);
    REQUIRE(screen.load());
    CHECK(nested.result == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("when the list changes under a pointer that does not move, the hover follows") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><div data-for="slot in slots"
id="slot-{{slot.name}}"></div></div>)",
                          "body { margin: 0 } div div { height: 20px } "
                          "div div:hover { width: 50px }",
                          Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 25.0F, nullptr) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.style("slot-Bo", "width"), "50px"));
    // A new first item moves Bo down: the pointer is over Ana now.
    slots.names.insert(slots.names.begin(), "Zed");
    REQUIRE(screen.update());
    CHECK(same(screen.style("slot-Ana", "width"), "50px"));
    CHECK(same(screen.style("slot-Bo", "width"), "800px"));
}

TEST_CASE("a click in a data-for copy calls the function with the values of its item") {
    TestHost host;
    BindingFixture screen(host, R"html(<div data-model="m"><div data-for="slot in slots"
data-on-click="pick(slot.name, slot.level, 'x')"></div></div>)html",
                          "body { margin: 0 } div div { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {3, 7}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    struct Picks {
        std::vector<std::string> lines;
        static void record(void* user_data, const rkui_call* call) {
            auto* self = static_cast<Picks*>(user_data);
            self->lines.push_back(
                std::string(call->arguments[0].string, call->arguments[0].string_length) + " " +
                std::to_string(call->arguments[1].number) + " " +
                std::string(call->arguments[2].string, 1));
        }
    };
    Picks picks;
    CHECK(rkui_register_function(screen.get(), "pick", 4, &Picks::record, &picks) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 25.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    REQUIRE(picks.lines.size() == 1);
    CHECK(same(picks.lines[0], "Bo 7.000000 x"));
}

TEST_CASE("a click argument that cannot find its value gives an error and no call") {
    TestHost host;
    BindingFixture screen(
        host, R"html(<div id="go" data-model="m" data-on-click="go(missing)"></div>)html",
        "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    (void)screen.model("m");
    bool called = false;
    CHECK(rkui_register_function(
              screen.get(), "go", 2,
              [](void* user_data, const rkui_call* /*call*/) {
                  *static_cast<bool*>(user_data) = true;
              },
              &called) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(!called);
    CHECK(same(messages(host),
               "error screen.html:1:88 the value 'missing' is not bound in the model 'm'\n"));
}

namespace {

// Host functions for expressions: each one counts its calls and keeps the
// last call.
struct Functions {
    rkui_context* context = nullptr;
    std::size_t calls = 0;
    double seconds_offset = 0.0;
    rkui_document document = 0;
    rkui_element element = 1;
    // The results of calls of the library from a function.
    std::vector<rkui_result> results;
    std::array<char, 16> text{};

    // format_time(seconds) gives "m:ss".
    static void format_time(void* user_data, const rkui_call* call) {
        auto* self = static_cast<Functions*>(user_data);
        ++self->calls;
        self->document = call->document;
        self->element = call->element;
        const int seconds = static_cast<int>(call->arguments[0].number + self->seconds_offset);
        std::snprintf(self->text.data(), self->text.size(), "%d:%02d", seconds / 60, seconds % 60);
        call->result->type = RKUI_VALUE_STRING;
        call->result->string = self->text.data();
        call->result->string_length = std::string_view(self->text.data()).size();
    }

    // twice(x) gives 2x.
    static void twice(void* /*user_data*/, const rkui_call* call) {
        call->result->type = RKUI_VALUE_NUMBER;
        call->result->number = call->arguments[0].number * 2.0;
    }

    // nothing() writes no result.
    static void nothing(void* user_data, const rkui_call* /*call*/) {
        ++static_cast<Functions*>(user_data)->calls;
    }

    // meddle() calls functions that change the context, and one that reads.
    static void meddle(void* user_data, const rkui_call* call) {
        auto* self = static_cast<Functions*>(user_data);
        rkui_model model = 0;
        rkui_element found = 0;
        self->results = {
            rkui_update(self->context, 0.0F),
            rkui_document_unload(self->context, call->document),
            rkui_model_create(self->context, "new", 3, &model),
            rkui_pointer_move(self->context, 1.0F, 1.0F, nullptr),
            rkui_register_function(self->context, "x", 1, &nothing, self),
            rkui_document_find_element_by_id(self->context, call->document, "t", 1, &found),
        };
    }
};

void register_function(rkui_context* context, std::string_view name, rkui_function function,
                       Functions& functions) {
    CHECK(rkui_register_function(context, name.data(), name.size(), function, &functions) ==
          RKUI_OK);
}

} // namespace

TEST_CASE("a call in an expression shows the result of the host function") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="t">{{format_time(seconds)}}</p>
<p id="n">{{twice(seconds) > 100}} {{twice(3)}}</p><p id="z">{{nothing()}}</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const double seconds = 75.0;
    bind(screen.get(), menu, "seconds", RKUI_BINDING_DOUBLE, &seconds);
    Functions functions;
    register_function(screen.get(), "format_time", &Functions::format_time, functions);
    register_function(screen.get(), "twice", &Functions::twice, functions);
    register_function(screen.get(), "nothing", &Functions::nothing, functions);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("t"), "1:15"));
    CHECK(same(screen.text("n"), "true 6"));
    CHECK(same(screen.text("z"), "false"));
}

TEST_CASE("a call in an expression runs at each update, so a new result shows") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="t" data-model="m">{{format_time(seconds)}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const double seconds = 10.0;
    bind(screen.get(), menu, "seconds", RKUI_BINDING_DOUBLE, &seconds);
    Functions functions;
    register_function(screen.get(), "format_time", &Functions::format_time, functions);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::size_t calls = functions.calls;
    functions.seconds_offset = 60.0;
    REQUIRE(screen.update());
    CHECK(functions.calls == calls + 1);
    CHECK(same(screen.text("t"), "1:10"));
}

TEST_CASE("a call in an expression gets the document, and the element when it is not a copy") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="t">{{format_time(1)}}</p>
<p data-for="slot in slots" title="{{format_time(2)}}"></p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    Functions functions;
    register_function(screen.get(), "format_time", &Functions::format_time, functions);
    REQUIRE(screen.load());
    CHECK(functions.document == screen.document());
    CHECK(functions.element == 0);
    REQUIRE(screen.update());
    CHECK(functions.element == 0);
    rkui_element paragraph = 0;
    struct First {
        rkui_element element = 0;
        static void record(void* user_data, const rkui_call* call) {
            auto* self = static_cast<First*>(user_data);
            if (call->arguments[0].number == 1.0) {
                self->element = call->element;
            }
        }
    };
    First first;
    CHECK(rkui_register_function(screen.get(), "format_time", 11, &First::record, &first) ==
          RKUI_OK);
    REQUIRE(screen.update());
    paragraph = screen.element("t");
    CHECK(first.element == paragraph);
}

TEST_CASE("a host function in an expression cannot change the context, but it can read it") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="t" data-model="m">{{meddle()}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    Functions functions;
    functions.context = screen.get();
    register_function(screen.get(), "meddle", &Functions::meddle, functions);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::vector<rkui_result> expected = {
        RKUI_ERROR_BUSY, RKUI_ERROR_BUSY, RKUI_ERROR_BUSY,
        RKUI_ERROR_BUSY, RKUI_ERROR_BUSY, RKUI_OK,
    };
    CHECK(functions.results == expected);
    CHECK(rkui_update(screen.get(), 0.0F) == RKUI_OK);
}

TEST_CASE("bind_item of a list cannot change the context") {
    struct Meddler {
        rkui_context* context = nullptr;
        rkui_model model = 0;
        rkui_result result = RKUI_OK;
        static std::uint32_t count(void* /*user_data*/) { return 1; }
        static void bind_item(void* user_data, std::uint32_t /*index*/, rkui_item* /*item*/) {
            auto* self = static_cast<Meddler*>(user_data);
            self->result = rkui_model_bind(self->context, self->model, "x", 1, nullptr);
        }
    };
    TestHost host;
    const BindingFixture screen(host, R"(<p data-model="m"><i data-for="row in rows"></i></p>)");
    REQUIRE(screen.ok());
    Meddler meddler{.context = screen.get(), .model = screen.model("m")};
    rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
    list.list.user_data = &meddler;
    list.list.count = &Meddler::count;
    list.list.bind_item = &Meddler::bind_item;
    bind_list(screen.get(), meddler.model, "rows", list);
    REQUIRE(screen.update());
    CHECK(meddler.result == RKUI_ERROR_BUSY);
}

TEST_CASE("a call of a function that is not registered gives one error at its name") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="t" data-model="m">[{{ missing(1) }}]</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("t"), "[]"));
    CHECK(same(messages(host), "error screen.html:1:71 the function 'missing' is not "
                               "registered\n"));
}

TEST_CASE("a click argument can call a host function") {
    TestHost host;
    BindingFixture screen(host, R"html(<div id="go" data-model="m"
data-on-click="go(twice(21))"></div>)html",
                          "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    (void)screen.model("m");
    Functions functions;
    register_function(screen.get(), "twice", &Functions::twice, functions);
    struct Last {
        double number = 0.0;
        static void record(void* user_data, const rkui_call* call) {
            static_cast<Last*>(user_data)->number = call->arguments[0].number;
        }
    };
    Last last;
    CHECK(rkui_register_function(screen.get(), "go", 2, &Last::record, &last) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(last.number == 42.0);
}

TEST_CASE("a name that only starts with the item name is a value of the model") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><i data-for="slot in slots"
>{{slots_title}} {{slot.name}};</i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    const char* title = "Saves";
    bind_text(screen.get(), menu, "slots_title", title);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Saves Ana;"));
}

TEST_CASE("}} in a text in quotes does not end a binding") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="t" data-model="m">{{ label('}}') }}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Echo {
        static void echo(void* /*user_data*/, const rkui_call* call) {
            *call->result = call->arguments[0];
        }
    };
    CHECK(rkui_register_function(screen.get(), "label", 5, &Echo::echo, nullptr) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("t"), "}}"));
}

TEST_CASE("the library copies a text result, so a host can use its buffer again") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="t" data-model="m">{{label(1) == label(2)}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Label {
        std::array<char, 32> buffer{};
        static void label(void* user_data, const rkui_call* call) {
            auto* self = static_cast<Label*>(user_data);
            std::snprintf(self->buffer.data(), self->buffer.size(), "n%g",
                          call->arguments[0].number);
            call->result->type = RKUI_VALUE_STRING;
            call->result->string = self->buffer.data();
            call->result->string_length = 2;
        }
    };
    Label label;
    CHECK(rkui_register_function(screen.get(), "label", 5, &Label::label, &label) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("t"), "false"));
}

TEST_CASE("a click function can remove the binding of a text argument and still read it") {
    TestHost host;
    BindingFixture screen(host, R"html(<div id="go" data-model="m"
data-on-click="go(name)"></div>)html",
                          "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::array<char, 8> name{"Ana"};
    bind_text(screen.get(), menu, "name", name.data());
    struct Go {
        rkui_context* context;
        rkui_model model;
        std::string argument;
        static void go(void* user_data, const rkui_call* call) {
            auto* self = static_cast<Go*>(user_data);
            CHECK(rkui_model_bind(self->context, self->model, "name", 4, nullptr) == RKUI_OK);
            CHECK(rkui_update(self->context, 0.0F) == RKUI_OK);
            self->argument.assign(call->arguments[0].string, call->arguments[0].string_length);
        }
    };
    Go clicked{.context = screen.get(), .model = menu, .argument = {}};
    CHECK(rkui_register_function(screen.get(), "go", 2, &Go::go, &clicked) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(same(clicked.argument, "Ana"));
}

TEST_CASE("when an item binds a name twice, the second value wins") {
    struct Twice {
        std::int32_t first = 1;
        std::int32_t second = 2;
        static std::uint32_t count(void* /*user_data*/) { return 1; }
        static void bind_item(void* user_data, std::uint32_t /*index*/, rkui_item* item) {
            const auto* self = static_cast<Twice*>(user_data);
            const rkui_binding first = binding_of(RKUI_BINDING_INT32, &self->first);
            const rkui_binding second = binding_of(RKUI_BINDING_INT32, &self->second);
            CHECK(rkui_item_bind(item, "level", 5, &first) == RKUI_OK);
            CHECK(rkui_item_bind(item, "level", 5, &second) == RKUI_OK);
        }
    };
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><i data-for="row in rows"
>{{row.level}}</i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    Twice twice;
    rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
    list.list.user_data = &twice;
    list.list.count = &Twice::count;
    list.list.bind_item = &Twice::bind_item;
    bind_list(screen.get(), menu, "rows", list);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "2"));
}

TEST_CASE("after the pointer leaves, a change of the nodes gives no hover") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><div data-for="slot in slots"
id="slot-{{slot.name}}"></div></div>)",
                          "body { margin: 0 } div div { height: 20px } "
                          "div div:hover { width: 50px }",
                          Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 25.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_leave(screen.get(), nullptr) == RKUI_OK);
    slots.names.insert(slots.names.begin(), "Zed");
    REQUIRE(screen.update());
    CHECK(same(screen.style("slot-Ana", "width"), "800px"));
}

TEST_CASE("a second bind of a name replaces its pointer") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{score}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::int32_t first = 1;
    const std::int32_t second = 2;
    bind(screen.get(), menu, "score", RKUI_BINDING_INT32, &first);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    bind(screen.get(), menu, "score", RKUI_BINDING_INT32, &second);
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "2"));
}

TEST_CASE("a boolean binding is true for each byte that is not 0") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{flag}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::uint8_t flag = 2;
    bind(screen.get(), menu, "flag", RKUI_BINDING_BOOLEAN, &flag);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "true"));
}

TEST_CASE("a text that changes but stays not valid UTF-8 gives no second warning") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{name}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    std::array<char, 4> name{'a', '\xFF', '\0', '\0'};
    bind_text(screen.get(), menu, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    name.at(0) = 'b';
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "b\xEF\xBF\xBD"));
    CHECK(same(messages(host), "warning :0:0 the text of 'name' in the model 'm' is not "
                               "valid UTF-8: each bad byte shows as U+FFFD\n"));
}

TEST_CASE("the list limit warning comes once while the list is too long, and again later") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><i data-for="dot in dots">{{tick}}</i>
</div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList dots;
    dots.texts.assign(10'001, "");
    std::int32_t tick = 0;
    bind_list(screen.get(), menu, "dots", dots.binding());
    bind(screen.get(), menu, "tick", RKUI_BINDING_INT32, &tick);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    tick = 1;
    REQUIRE(screen.update());
    dots.texts.resize(3);
    REQUIRE(screen.update());
    dots.texts.resize(10'002);
    REQUIRE(screen.update());
    const std::string warning = "warning screen.html:1:75 the list 'dots' has more than 10000 "
                                "items: only the first 10000 show\n";
    CHECK(same(messages(host), warning + warning));
}

TEST_CASE("a call in a data-if runs at each update") {
    TestHost host;
    BindingFixture screen(
        host, R"html(<div id="all" data-model="m"><p data-if="ready()">Go</p></div>)html");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Ready {
        bool ready = false;
        static void ready_now(void* user_data, const rkui_call* call) {
            call->result->boolean = static_cast<Ready*>(user_data)->ready ? 1U : 0U;
        }
    };
    Ready ready;
    CHECK(rkui_register_function(screen.get(), "ready", 5, &Ready::ready_now, &ready) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("all"), ""));
    ready.ready = true;
    REQUIRE(screen.update());
    CHECK(same(screen.text("all"), "Go"));
}

TEST_CASE("a call in an attribute gets the element of the attribute") {
    TestHost host;
    BindingFixture screen(host,
                          R"html(<div data-model="m"><p id="a" title="{{who()}}"></p></div>)html");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Who {
        rkui_element element = 0;
        static void record(void* user_data, const rkui_call* call) {
            static_cast<Who*>(user_data)->element = call->element;
        }
    };
    Who who;
    CHECK(rkui_register_function(screen.get(), "who", 3, &Who::record, &who) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(who.element != 0);
    CHECK(who.element == screen.element("a"));
}

TEST_CASE("a click still comes when the nodes change between the press and the release") {
    TestHost host;
    BindingFixture screen(host, R"html(<div data-model="m"><div id="go" data-on-click="go()"></div>
<p data-for="slot in slots">{{slot.name}}</p></div>)html",
                          "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    int clicks = 0;
    CHECK(rkui_register_function(
              screen.get(), "go", 2,
              [](void* user_data, const rkui_call* /*call*/) { ++*static_cast<int*>(user_data); },
              &clicks) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    slots.names.emplace_back("Bo");
    REQUIRE(screen.update());
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(clicks == 1);
}

TEST_CASE("a list with no items at its first read shows no copies") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><i data-for="slot in slots"
>{{slot.name}}</i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots;
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), ""));
    slots.names.emplace_back("Ana");
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Ana"));
}

namespace {

// Two buttons: a click on "outer" clicks "inner" from its function, then
// reads its own text argument.
struct NestedClicks {
    rkui_context* context = nullptr;
    std::string outer_argument;
    std::string inner_argument;

    static void outer(void* user_data, const rkui_call* call) {
        auto* self = static_cast<NestedClicks*>(user_data);
        CHECK(rkui_pointer_move(self->context, 10.0F, 25.0F, nullptr) == RKUI_OK);
        CHECK(rkui_pointer_button(self->context, RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) ==
              RKUI_OK);
        CHECK(rkui_pointer_button(self->context, RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) ==
              RKUI_OK);
        self->outer_argument.assign(call->arguments[0].string, call->arguments[0].string_length);
    }

    static void inner(void* user_data, const rkui_call* call) {
        static_cast<NestedClicks*>(user_data)->inner_argument.assign(
            call->arguments[0].string, call->arguments[0].string_length);
    }
};

// Clicks "outer" with the texts `first` and `second` in the model, and gives
// the arguments that the two functions saw, as "outer/inner".
std::string nested_click(const char* first, const char* second) {
    TestHost host;
    BindingFixture screen(host,
                          R"html(<div data-model="m"><div id="a" data-on-click="outer(a)"></div>
<div id="b" data-on-click="inner(b)"></div></div>)html",
                          "body { margin: 0 } div div { height: 20px }", Show::boxes);
    if (!screen.ok()) {
        return "(no screen)";
    }
    const rkui_model menu = screen.model("m");
    bind_text(screen.get(), menu, "a", first);
    bind_text(screen.get(), menu, "b", second);
    NestedClicks clicks{.context = screen.get(), .outer_argument = {}, .inner_argument = {}};
    CHECK(rkui_register_function(screen.get(), "outer", 5, &NestedClicks::outer, &clicks) ==
          RKUI_OK);
    CHECK(rkui_register_function(screen.get(), "inner", 5, &NestedClicks::inner, &clicks) ==
          RKUI_OK);
    if (!screen.load() || !screen.update()) {
        return "(no load)";
    }
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    return clicks.outer_argument + "/" + clicks.inner_argument;
}

} // namespace

TEST_CASE("a click inside a click function keeps the text arguments of the outer call") {
    CHECK(same(nested_click("abc", "xyz"), "abc/xyz"));
    CHECK(same(nested_click("abc", "a text that is much longer than the first one"),
               "abc/a text that is much longer than the first one"));
}

TEST_CASE("a press on a data-for copy stays when other nodes change before the release") {
    TestHost host;
    BindingFixture screen(host, R"html(<div data-model="m"><div data-for="slot in slots"
id="slot-{{slot.name}}" data-on-click="pick(slot.name)"></div><p data-if="extra">!</p></div>)html",
                          "body { margin: 0 } div div { height: 20px } "
                          "div div:active { width: 50px }",
                          Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    bool extra = false;
    bind(screen.get(), menu, "extra", RKUI_BINDING_BOOLEAN, &extra);
    std::string picked;
    CHECK(rkui_register_function(
              screen.get(), "pick", 4,
              [](void* user_data, const rkui_call* call) {
                  static_cast<std::string*>(user_data)->assign(call->arguments[0].string,
                                                               call->arguments[0].string_length);
              },
              &picked) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 25.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    extra = true;
    REQUIRE(screen.update());
    CHECK(same(screen.style("slot-Bo", "width"), "50px"));
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(same(picked, "Bo"));
}

TEST_CASE("a copy handle stays not valid after many changes of the nodes") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p data-for="slot in slots"
id="slot-{{slot.name}}"></p><p data-if="flip"></p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    bool flip = false;
    bind(screen.get(), menu, "flip", RKUI_BINDING_BOOLEAN, &flip);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const rkui_element copy = screen.element("slot-Ana");
    REQUIRE(copy != 0);
    std::size_t length = 0;
    // 65536 changes would bring a 16-bit structure check back to its start.
    for (int change = 0; change < 65'536; ++change) {
        flip = !flip;
        REQUIRE(screen.update());
    }
    CHECK(rkui_element_get_text(screen.get(), copy, nullptr, 0, &length) ==
          RKUI_ERROR_INVALID_HANDLE);
}

TEST_CASE("data-class-NAME does not add a class that the element has") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m" class="big hot" data-class-hot="true"
data-class-new="true"></p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "class"), "big hot new"));
}

TEST_CASE("an item name comes before the values of a data-model inside the copy") {
    TestHost host;
    BindingFixture screen(host, R"(<div id="list" data-model="m"><p data-for="slot in slots"
data-model="other">{{slot.name}}={{label}};</p></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const rkui_model other = screen.model("other");
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    const char* label = "x";
    bind_text(screen.get(), other, "label", label);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "Ana=x;"));
}

TEST_CASE("&lt; in text is a < in a binding expression") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{hp &lt; 10}}</p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const std::int32_t health = 4;
    bind(screen.get(), menu, "hp", RKUI_BINDING_INT32, &health);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "true"));
}

TEST_CASE("a comparison of a text with a number shows false and gives one error") {
    TestHost host;
    BindingFixture screen(host, R"html(<div id="all" data-model="m"><p>{{name &lt; 1}}</p>
<p data-if="!(name < 1)">kept</p></div>)html");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const char* name = "x";
    bind_text(screen.get(), menu, "name", name);
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("all"), "false\nkept"));
    CHECK(same(messages(host), "error screen.html:1:81 '<' compares only numbers\n"
                               "error screen.html:2:20 '<' compares only numbers\n"));
}

TEST_CASE("a read of a document from a binding of another document sees a whole tree") {
    TestHost host;
    host.files.add("list.html", R"(<div data-model="m"><p data-for="slot in slots">{{slot.name}}</p>
<p id="last">end</p></div>)");
    host.files.add("probe.html", R"(<p data-model="m">{{probe()}}</p>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(context.get(), "m", 1, &menu) == RKUI_OK);
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(context.get(), menu, "slots", slots.binding());
    struct Probe {
        rkui_context* context = nullptr;
        rkui_document list = 0;
        rkui_result result = RKUI_OK;
        static void probe(void* user_data, const rkui_call* /*call*/) {
            auto* self = static_cast<Probe*>(user_data);
            rkui_element last = 0;
            if (rkui_document_find_element_by_id(self->context, self->list, "last", 4, &last) !=
                    RKUI_OK ||
                last == 0) {
                return;
            }
            std::array<char, 32> value{};
            std::size_t length = 0;
            self->result = rkui_element_get_computed_style(self->context, last, "display", 7,
                                                           value.data(), value.size(), &length);
        }
    };
    Probe probe{.context = context.get()};
    CHECK(rkui_register_function(context.get(), "probe", 5, &Probe::probe, &probe) == RKUI_OK);
    REQUIRE(rkui_document_load(context.get(), "list.html", 9, &probe.list) == RKUI_OK);
    rkui_document probing = 0;
    REQUIRE(rkui_document_load(context.get(), "probe.html", 10, &probing) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    slots.names.assign(400, "Bo");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(probe.result == RKUI_OK);
}

namespace {

// A list of names that does not check the results of rkui_item_bind, for
// tests where the host has no memory.
struct QuietList {
    std::vector<std::string> names;

    static std::uint32_t count(void* user_data) {
        return static_cast<std::uint32_t>(static_cast<QuietList*>(user_data)->names.size());
    }

    static void bind_item(void* user_data, std::uint32_t index, rkui_item* item) {
        const auto* self = static_cast<QuietList*>(user_data);
        const rkui_binding name = binding_of(RKUI_BINDING_STRING, self->names.at(index).c_str());
        (void)rkui_item_bind(item, "name", 4, &name);
    }

    [[nodiscard]] rkui_binding binding() {
        rkui_binding list = binding_of(RKUI_BINDING_LIST, nullptr);
        list.list.user_data = this;
        list.list.count = &count;
        list.list.bind_item = &bind_item;
        return list;
    }
};

} // namespace

namespace {

// Changes a value and a list, and runs an update with no memory after
// `limit` allocations, then one with memory. Gives the text of the value.
std::string text_after_failed_update(std::size_t limit) {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><p id="a">{{count}}</p>
<p data-for="slot in slots">{{slot.name}}</p></div>)");
    const rkui_model menu = screen.model("m");
    std::int32_t count = 1;
    bind(screen.get(), menu, "count", RKUI_BINDING_INT32, &count);
    QuietList slots{.names = {"Ana"}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    if (!screen.ok() || !screen.load() || !screen.update()) {
        return "(no screen)";
    }
    count = 22;
    slots.names.emplace_back("Bo");
    host.allocator.fail_after(limit);
    (void)screen.update();
    host.allocator.fail_after(std::numeric_limits<std::size_t>::max());
    return screen.update() ? screen.text("a") : "(no update)";
}

} // namespace

TEST_CASE("after an update that runs out of memory, the next update shows the new values") {
    for (std::size_t limit = 0; limit < 120; ++limit) {
        const std::string text = text_after_failed_update(limit);
        if (text != "22") {
            std::printf("  limit %zu\n", limit);
            CHECK(same(text, "22"));
            break;
        }
    }
}

TEST_CASE("an unknown model on an element with data-if gives one error") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="nope" data-if="x">B</p>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(messages(host), "error screen.html:1:64 the model 'nope' is not registered\n"));
}

TEST_CASE("data-for with data-model only on the same element gives a warning at load") {
    TestHost host;
    BindingFixture screen(host, R"(<p data-model="m" data-for="slot in slots">{{slot.name}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    CHECK(same(messages(host),
               "warning screen.html:1:70 data-for needs an element with data-model around it: a "
               "data-model on the same element is the model of each copy\n"));
}

TEST_CASE("when a class change moves an element under a pointer that does not move, it gets "
          "the hover") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><div id="one" data-class-tall="tall">
</div><div id="two"></div></div>)",
                          "body { margin: 0 } div div { height: 20px } .tall { height: 40px } "
                          "div div:hover { width: 50px }",
                          Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    bool tall = false;
    bind(screen.get(), menu, "tall", RKUI_BINDING_BOOLEAN, &tall);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 30.0F, nullptr) == RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.style("two", "width"), "50px"));
    tall = true;
    REQUIRE(screen.update());
    CHECK(same(screen.style("one", "width"), "50px"));
    CHECK(same(screen.style("two", "width"), "800px"));
}

TEST_CASE("a text result that is not valid UTF-8 shows U+FFFD, with one warning") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{label()}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    static constexpr std::array<char, 3> bad{'a', '\xFF', 'b'};
    CHECK(rkui_register_function(
              screen.get(), "label", 5,
              [](void* /*user_data*/, const rkui_call* call) {
                  call->result->type = RKUI_VALUE_STRING;
                  call->result->string = bad.data();
                  call->result->string_length = bad.size();
              },
              nullptr) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("a"), "a\xEF\xBF\xBD"
                                 "b"));
    CHECK(same(messages(host), "warning :0:0 the text result of the function 'label' is not "
                               "valid UTF-8: each bad byte shows as U+FFFD\n"));
}

TEST_CASE("a host function in an expression cannot destroy, load or change input and models") {
    struct Meddle {
        rkui_context* context = nullptr;
        rkui_model model = 0;
        std::vector<rkui_result> results;
        static void meddle(void* user_data, const rkui_call* /*call*/) {
            auto* self = static_cast<Meddle*>(user_data);
            rkui_document document = 0;
            rkui_viewport viewport{};
            viewport.struct_size = sizeof(rkui_viewport);
            self->results = {
                rkui_context_destroy(self->context),
                rkui_document_load(self->context, "screen.html", 11, &document),
                rkui_set_viewport(self->context, &viewport),
                rkui_pointer_leave(self->context, nullptr),
                rkui_pointer_button(self->context, RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr),
                rkui_model_destroy(self->context, self->model),
                rkui_model_mark_dirty(self->context, self->model, nullptr, 0),
            };
        }
    };
    TestHost host;
    BindingFixture screen(host, R"(<p data-model="m">{{meddle()}}</p>)");
    REQUIRE(screen.ok());
    Meddle meddle{.context = screen.get(), .model = screen.model("m"), .results = {}};
    CHECK(rkui_register_function(screen.get(), "meddle", 6, &Meddle::meddle, &meddle) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(meddle.results == std::vector<rkui_result>(7, RKUI_ERROR_BUSY));
}

TEST_CASE(
    "an empty data-model, a data-class- with no name and a binding in a link give a warning") {
    TestHost host;
    BindingFixture screen(host, R"(<p data-model=" "></p><div data-model="m"><p data-class-="1"></p>
<link rel="stylesheet" href="{{theme}}.css"></div>)");
    REQUIRE(screen.ok());
    // The link loads the file with this name, as the binding has no effect.
    host.files.add("{{theme}}.css", "");
    REQUIRE(screen.load());
    CHECK(same(messages(host),
               "warning screen.html:1:57 the data-model value is empty: it uses no model\n"
               "warning screen.html:1:100 data-class- needs a class name after it, such as "
               "data-class-active\n"
               "warning screen.html:2:30 a binding in the href of a link has no effect: the style "
               "sheets load with the document\n"));
}

TEST_CASE("a list item text that is not valid UTF-8 shows U+FFFD, with one warning") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="list" data-model="m"><i data-for="size in sizes"
>{{size}}</i></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    TextList sizes{.texts = {std::string("a\xFF")}};
    bind_list(screen.get(), menu, "sizes", sizes.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(screen.text("list"), "a\xEF\xBF\xBD"));
    CHECK(same(messages(host), "warning :0:0 a text of an item of the list 'sizes' is not valid "
                               "UTF-8: each bad byte shows as U+FFFD\n"));
}

TEST_CASE("a click with no memory for its text arguments gives an error and no call") {
    TestHost host;
    BindingFixture screen(host, R"html(<div id="go" data-model="m"
data-on-click="go(name)"></div>)html",
                          "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const char* name = "Ana";
    bind_text(screen.get(), menu, "name", name);
    bool called = false;
    CHECK(rkui_register_function(
              screen.get(), "go", 2,
              [](void* user_data, const rkui_call* /*call*/) {
                  *static_cast<bool*>(user_data) = true;
              },
              &called) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    host.allocator.fail_after(0);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(!called);
    CHECK(same(messages(host), "error screen.html:2:16 out of memory for the arguments: the "
                               "function is not called\n"));
}

TEST_CASE("an element that data-if removes loses the focus") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><button id="go" data-if="show">Go</button>
</div>)",
                          "", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    bool show = true;
    bind(screen.get(), menu, "show", RKUI_BINDING_BOOLEAN, &show);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("go")) == RKUI_OK);
    show = false;
    REQUIRE(screen.update());
    rkui_element focused = 7;
    CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
    CHECK(focused == 0);
}

TEST_CASE("the focus on a data-for copy stays on it when other nodes change, and back reads "
          "its item") {
    TestHost host;
    BindingFixture screen(host, R"html(<div data-model="m"><p data-if="extra">!</p>
<button data-for="slot in slots" id="slot-{{slot.name}}" data-on-back="leave(slot.name)"
>{{slot.name}}</button></div>)html",
                          "button:focus { width: 50px }", Show::boxes);
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    bool extra = false;
    bind(screen.get(), menu, "extra", RKUI_BINDING_BOOLEAN, &extra);
    std::string left;
    CHECK(rkui_register_function(
              screen.get(), "leave", 5,
              [](void* user_data, const rkui_call* call) {
                  static_cast<std::string*>(user_data)->assign(call->arguments[0].string,
                                                               call->arguments[0].string_length);
              },
              &left) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(rkui_set_focus(screen.get(), screen.element("slot-Bo")) == RKUI_OK);
    extra = true;
    REQUIRE(screen.update());
    rkui_element focused = 0;
    CHECK(rkui_get_focus(screen.get(), &focused) == RKUI_OK);
    CHECK(focused == screen.element("slot-Bo"));
    CHECK(same(screen.style("slot-Bo", "width"), "50px"));
    std::uint32_t used = 0;
    CHECK(rkui_back(screen.get(), &used) == RKUI_OK);
    CHECK(used == 1);
    CHECK(same(left, "Bo"));
}

TEST_CASE("a host function in an expression cannot move the focus") {
    struct Meddle {
        rkui_context* context = nullptr;
        std::vector<rkui_result> results;
        static void meddle(void* user_data, const rkui_call* call) {
            auto* self = static_cast<Meddle*>(user_data);
            self->results = {
                rkui_navigate(self->context, RKUI_NAV_DOWN, nullptr),
                rkui_accept(self->context, 1, nullptr),
                rkui_back(self->context, nullptr),
                rkui_set_focus(self->context, call->element),
            };
        }
    };
    TestHost host;
    BindingFixture screen(host, R"(<button data-model="m" title="{{meddle()}}"></button>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    Meddle meddle{.context = screen.get(), .results = {}};
    CHECK(rkui_register_function(screen.get(), "meddle", 6, &Meddle::meddle, &meddle) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(meddle.results == std::vector<rkui_result>(4, RKUI_ERROR_BUSY));
}

TEST_CASE("a function with one bad and one good text result warns once") {
    TestHost host;
    BindingFixture screen(host, R"(<p id="a" data-model="m">{{label(1)}} {{label(2)}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    static constexpr std::array<char, 3> bad{'a', '\xFF', 'b'};
    CHECK(rkui_register_function(
              screen.get(), "label", 5,
              [](void* /*user_data*/, const rkui_call* call) {
                  call->result->type = RKUI_VALUE_STRING;
                  call->result->string = call->arguments[0].number == 1 ? bad.data() : "ok";
                  call->result->string_length = call->arguments[0].number == 1 ? bad.size() : 2;
              },
              nullptr) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update() && screen.update() && screen.update());
    CHECK(same(messages(host), "warning :0:0 the text result of the function 'label' is not "
                               "valid UTF-8: each bad byte shows as U+FFFD\n"));
}

namespace {

// A host function that reads whether the element "last" of a document has
// a box.
struct LayoutProbe {
    rkui_context* context = nullptr;
    rkui_document list = 0;
    std::uint32_t has_box = 9;
    static void probe(void* user_data, const rkui_call* /*call*/) {
        auto* self = static_cast<LayoutProbe*>(user_data);
        rkui_element last = 0;
        if (rkui_document_find_element_by_id(self->context, self->list, "last", 4, &last) !=
                RKUI_OK ||
            last == 0) {
            return;
        }
        rkui_element_layout layout{};
        layout.struct_size = sizeof(layout);
        (void)rkui_element_get_layout(self->context, last, &layout);
        self->has_box = layout.has_box;
    }
};
} // namespace

TEST_CASE("a layout read from a binding of another document sees the last box") {
    TestHost host;
    host.files.add("list.html", R"(<div data-model="m"><p data-for="slot in slots">{{slot.name}}</p>
<p id="last">end</p></div>)");
    host.files.add("probe.html", R"(<p data-model="m">{{probe()}}</p>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model menu = 0;
    REQUIRE(rkui_model_create(context.get(), "m", 1, &menu) == RKUI_OK);
    SlotList slots{.names = {"Ana"}, .levels = {}};
    bind_list(context.get(), menu, "slots", slots.binding());
    LayoutProbe probe{.context = context.get()};
    CHECK(rkui_register_function(context.get(), "probe", 5, &LayoutProbe::probe, &probe) ==
          RKUI_OK);
    REQUIRE(rkui_document_load(context.get(), "list.html", 9, &probe.list) == RKUI_OK);
    rkui_document probing = 0;
    REQUIRE(rkui_document_load(context.get(), "probe.html", 10, &probing) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(probe.has_box == 1);
    slots.names.assign(3, "Bo");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(probe.has_box == 1);
}

TEST_CASE("an unknown model under an element that data-if removes gives one error") {
    TestHost host;
    BindingFixture screen(
        host,
        R"(<div data-model="m"><div data-if="no"><p data-model="typo">{{x}}</p></div></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    const bool shown = false;
    bind(screen.get(), menu, "no", RKUI_BINDING_BOOLEAN, &shown);
    REQUIRE(screen.load());
    REQUIRE(screen.update() && screen.update());
    CHECK(same(messages(host), "error screen.html:1:95 the model 'typo' is not registered\n"));
}

TEST_CASE("a host function in a click argument cannot change the context") {
    TestHost host;
    BindingFixture screen(host, R"html(<div id="go" data-model="m"
data-on-click="go(meddle())"></div>)html",
                          "body { margin: 0 } #go { height: 20px }", Show::boxes);
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Meddle {
        rkui_context* context = nullptr;
        rkui_result result = RKUI_OK;
        static void meddle(void* user_data, const rkui_call* /*call*/) {
            auto* self = static_cast<Meddle*>(user_data);
            self->result = rkui_update(self->context, 0.0F);
        }
    };
    Meddle meddle{.context = screen.get()};
    CHECK(rkui_register_function(screen.get(), "meddle", 6, &Meddle::meddle, &meddle) == RKUI_OK);
    CHECK(rkui_register_function(
              screen.get(), "go", 2, [](void* /*user_data*/, const rkui_call* /*call*/) {},
              nullptr) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(rkui_pointer_move(screen.get(), 10.0F, 5.0F, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 1, nullptr) == RKUI_OK);
    CHECK(rkui_pointer_button(screen.get(), RKUI_POINTER_BUTTON_PRIMARY, 0, nullptr) == RKUI_OK);
    CHECK(meddle.result == RKUI_ERROR_BUSY);
}

TEST_CASE("disabled with one {{ }} expression has the rule of data-if for true and false") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><button id="number" disabled="{{count}}">
</button><button id="text" disabled=" {{ name }} "></button><button id="not" disabled="{{!count}}">
</button><button id="compare" disabled="{{count == 0}}"></button><input id="input"
disabled="{{count}}"></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    double count = 0.0;
    std::array<char, 8> name{};
    bind(screen.get(), menu, "count", RKUI_BINDING_DOUBLE, &count);
    bind_text(screen.get(), menu, "name", name.data());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("number", "disabled"), "(none)"));
    CHECK(same(screen.attribute("text", "disabled"), "(none)"));
    CHECK(same(screen.attribute("not", "disabled"), "true"));
    CHECK(same(screen.attribute("compare", "disabled"), "true"));
    CHECK(same(screen.attribute("input", "disabled"), "(none)"));
    count = 2.0;
    name = {"no"};
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("number", "disabled"), "2"));
    CHECK(same(screen.attribute("text", "disabled"), "no"));
    CHECK(same(screen.attribute("not", "disabled"), "(none)"));
    CHECK(same(screen.attribute("compare", "disabled"), "(none)"));
    CHECK(same(screen.attribute("input", "disabled"), "2"));
    CHECK(same(messages(host), ""));
}

TEST_CASE("disabled with other text than one expression always disables, as in HTML") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><button id="plain" disabled></button>
<button id="false" disabled="false"></button><button id="mixed" disabled="is-{{off}}"></button>
<button id="two" disabled="{{off}}{{off}}"></button><p id="title" title="{{off}}"></p></div>)");
    REQUIRE(screen.ok());
    const bool off = false;
    bind(screen.get(), screen.model("m"), "off", RKUI_BINDING_BOOLEAN, &off);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("plain", "disabled"), ""));
    CHECK(same(screen.attribute("false", "disabled"), "false"));
    CHECK(same(screen.attribute("mixed", "disabled"), "is-false"));
    CHECK(same(screen.attribute("two", "disabled"), "falsefalse"));
    CHECK(same(screen.attribute("title", "title"), "false"));
}

TEST_CASE("disabled follows the item of a list, and code can replace its binding") {
    TestHost host;
    BindingFixture screen(host, R"(<div data-model="m"><button data-for="slot in slots"
id="slot-{{slot.name}}" disabled="{{slot.level < 3}}"></button><button id="go" disabled="{{off}}">
</button></div>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {3, 1}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    const bool off = false;
    bind(screen.get(), menu, "off", RKUI_BINDING_BOOLEAN, &off);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("slot-Ana", "disabled"), "(none)"));
    CHECK(same(screen.attribute("slot-Bo", "disabled"), "true"));
    CHECK(same(screen.attribute("go", "disabled"), "(none)"));

    CHECK(rkui_element_set_attribute(screen.get(), screen.element("go"), "disabled", 8, "", 0) ==
          RKUI_OK);
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("go", "disabled"), ""));
}

TEST_CASE("disabled with a name that is not bound reports the name and does not disable") {
    TestHost host;
    BindingFixture screen(
        host, R"(<div data-model="m"><button id="a" disabled="{{gone}}"></button></div>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.attribute("a", "disabled"), "(none)"));
    CHECK(same(messages(host), "error screen.html:1:89 the value 'gone' is not bound in the model "
                               "'m'\n"));
}

TEST_CASE("a data-on- attribute of an event that does not exist gives one warning") {
    TestHost host;
    BindingFixture screen(host, R"html(<div data-model="m"><p data-for="slot in slots"
data-on-hover="f()"></p><p data-on-Focus></p><p data-on-click="f()" data-on-back="f()"
data-on-input="f()" data-on-change="f()" data-once="f()"></p></div>)html");
    REQUIRE(screen.ok());
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {}};
    bind_list(screen.get(), screen.model("m"), "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(messages(host),
               "warning screen.html:2:16 data-on-hover has no effect: the events are "
               "data-on-click, data-on-press, data-on-release, data-on-back, data-on-input, "
               "data-on-change and data-on-animationend\n"
               "warning screen.html:2:41 data-on-focus has no effect: the events are "
               "data-on-click, data-on-press, data-on-release, data-on-back, data-on-input, "
               "data-on-change and data-on-animationend\n"));
}
