// Tests of templates and custom tags through the C API: the expanded elements
// take part in the cascade, the bindings and the find functions.
#include "binding_fixture.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstdint>
#include <string>

using rakit::test::bind;
using rakit::test::bind_list;
using rakit::test::BindingFixture;
using rakit::test::messages;
using rakit::test::same;
using rakit::test::Show;
using rakit::test::SlotList;
using rakit::test::TestHost;

TEST_CASE("template expansion gives elements that the cascade styles, also across the tag") {
    TestHost host;
    BindingFixture screen(host,
                          R"(<template id="menu-item"><span id="label" class="label"><slot></slot>
</span></template><div class="menu"><menu-item id="play" class="wide">Play</menu-item></div>)",
                          "menu-item { display: block; height: 20px }\n"
                          ".wide { width: 200px }\n"
                          "menu-item.wide > .label { color: #ff0000 }\n"
                          ".menu span { background-color: #00ff00 }",
                          Show::boxes);
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.style("play", "width"), "200px"));
    CHECK(same(screen.style("play", "display"), "block"));
    CHECK(same(screen.style("label", "color"), "rgb(255, 0, 0)"));
    CHECK(same(screen.style("label", "background-color"), "rgb(0, 255, 0)"));
    CHECK(same(screen.text("label"), "Play\n"));
    CHECK(messages(host).empty());
}

TEST_CASE("template expansion: bindings in a template use the model around each use") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="score-line"><b class="line">{{score}}</b>
</template><div data-model="red"><score-line id="a"></score-line></div>
<div data-model="blue"><score-line id="b"></score-line></div>)");
    REQUIRE(screen.ok());
    const std::int32_t red_score = 3;
    const std::int32_t blue_score = 7;
    bind(screen.get(), screen.model("red"), "score", RKUI_BINDING_INT32, &red_score);
    bind(screen.get(), screen.model("blue"), "score", RKUI_BINDING_INT32, &blue_score);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("a"), "3\n"));
    CHECK(same(screen.text("b"), "7\n"));
    CHECK(messages(host).empty());
}

TEST_CASE("template expansion: a binding error in a template comes once, not once for each use") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="score-line"><b>{{score}} {{1 +}}</b></template>
<div data-model="hud"><score-line></score-line><score-line></score-line></div>)");
    REQUIRE(screen.ok());
    CHECK(screen.model("hud") != 0);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    REQUIRE(screen.update());
    CHECK(same(messages(host), "warning screen.html:1:85 the {{ }} expression is not valid: "
                               "expected an operator or the end\n"
                               "error screen.html:1:73 the value 'score' is not bound in the "
                               "model 'hud'\n"));
}

TEST_CASE("template expansion: each binding error in a template comes once, also with many errors "
          "and the same message at two places") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="hud-line"><b>{{a}}</b><b>{{a}}</b><b>{{b}}</b>
<b>{{c}}</b><b>{{d}}</b><b>{{e}}</b></template>
<div data-model="hud"><hud-line></hud-line><hud-line></hud-line><hud-line></hud-line></div>)");
    REQUIRE(screen.ok());
    CHECK(screen.model("hud") != 0);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const auto error = [](const char* place, const char* name) {
        return std::string("error screen.html:") + place + " the value '" + name +
               "' is not bound in the model 'hud'\n";
    };
    CHECK(same(messages(host), error("1:71", "a") + error("1:83", "a") + error("1:95", "b") +
                                   error("2:6", "c") + error("2:18", "d") + error("2:30", "e")));
}

TEST_CASE("template expansion: the same binding error on two lines of a template comes for each "
          "line") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="two-lines">
<b>{{a}} {{1 +}}</b>
<b>{{a}} {{1 +}}</b></template>
<div data-model="hud"><two-lines></two-lines><two-lines></two-lines></div>)");
    REQUIRE(screen.ok());
    CHECK(screen.model("hud") != 0);
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    const std::string warning = " the {{ }} expression is not valid: expected an operator or the "
                                "end\n";
    const std::string error = " the value 'a' is not bound in the model 'hud'\n";
    CHECK(same(messages(host), "warning screen.html:2:14" + warning + "warning screen.html:3:14" +
                                   warning + "error screen.html:2:6" + error +
                                   "error screen.html:3:6" + error));
}

TEST_CASE("template expansion: a style attribute warning in a template comes once") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="style-line"><b style="colr: red"></b></template>
<style-line></style-line><style-line></style-line><style-line></style-line>)");
    REQUIRE(screen.ok());
    REQUIRE(screen.load());
    CHECK(same(messages(host), "warning screen.html:1:78 the property 'colr' is not supported\n"));
}

TEST_CASE("template expansion: a use in a data-for gets the item in its content and its template") {
    TestHost host;
    BindingFixture screen(host, R"(<template id="slot-line"><b>{{slot.level}}</b>:<slot></slot>;
</template><p id="list" data-model="m"><slot-line data-for="slot in slots">{{slot.name}}</slot-line></p>)");
    REQUIRE(screen.ok());
    const rkui_model menu = screen.model("m");
    SlotList slots{.names = {"Ana", "Bo"}, .levels = {3, 7}};
    bind_list(screen.get(), menu, "slots", slots.binding());
    REQUIRE(screen.load());
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "3:Ana;\n7:Bo;\n"));
    slots.names.emplace_back("Cy");
    slots.levels.push_back(1);
    REQUIRE(screen.update());
    CHECK(same(screen.text("list"), "3:Ana;\n7:Bo;\n1:Cy;\n"));
    CHECK(same(messages(host), ""));
}
