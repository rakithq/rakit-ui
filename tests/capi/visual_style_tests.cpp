#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::draw_list_text;
using rakit::test::matches_golden;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

// Loads `html` as "screen.html".
void load_html(TestHost& host, rkui_context* context, std::string html) {
    host.files.add("screen.html", std::move(html));
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "screen.html", 11, &document) == RKUI_OK);
}

// Runs one frame and gives its draw list as text.
std::string frame_text(rkui_context* context) {
    CHECK(rkui_update(context, 1.0F / 60.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    return draw_list_text(draw_list);
}

// Loads `html` and gives the computed value of `property` of the element
// with the id "box".
std::string computed(TestHost& host, rkui_context* context, std::string html,
                     std::string_view property) {
    host.files.add("style.html", std::move(html));
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "style.html", 10, &document) == RKUI_OK);
    rkui_element element = 0;
    CHECK(rkui_document_find_element_by_id(context, document, "box", 3, &element) == RKUI_OK);
    std::array<char, 512> buffer{};
    std::size_t length = 0;
    CHECK(rkui_element_get_computed_style(context, element, property.data(), property.size(),
                                          buffer.data(), buffer.size(), &length) == RKUI_OK);
    CHECK(rkui_document_unload(context, document) == RKUI_OK);
    return {buffer.data(), length <= buffer.size() ? length : 0};
}

} // namespace

TEST_CASE("a box with a solid border gives a rounded box with the border widths and colors") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; border: 4px "
              "solid #0000ff; border-left-color: #00ff00\"></div>");

    CHECK(matches_golden("rounded_box_border", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("border-radius sets the radii of the four corners, with vertical radii after a slash") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = "<div id=\"box\" style=\"border-radius: 10px 20% / 5px\"></div>";

    CHECK(computed(host, context.get(), html, "border-top-left-radius") == "10px 5px");
    CHECK(computed(host, context.get(), html, "border-top-right-radius") == "20% 5px");
    CHECK(computed(host, context.get(), html, "border-bottom-right-radius") == "10px 5px");
    CHECK(computed(host, context.get(), html, "border-bottom-left-radius") == "20% 5px");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a box with border-radius gives a rounded box with the radii in px") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border-radius: 10px 25% / 20%\"></div>");

    CHECK(matches_golden("rounded_box_radii", frame_text(context.get())));
}

TEST_CASE("radii that are too large for the box become smaller by the same factor") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The vertical radii need 160px of 50px, so all radii get 50 / 160.
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000; "
              "border-radius: 80px\"></div>");

    CHECK(matches_golden("rounded_box_large_radii", frame_text(context.get())));
}

TEST_CASE("the radii on the left side alone can make all radii smaller") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The left side needs 160px of 100px, so all radii get 100 / 160.
    load_html(host, context.get(),
              "<div style=\"width: 50px; height: 100px; background-color: #ff8000; "
              "border-radius: 10px / 80px 10px 10px 80px\"></div>");

    CHECK(matches_golden("rounded_box_left_radii", frame_text(context.get())));
}

TEST_CASE("a border on one side gives a rounded box with a border width on that side only") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; border-bottom: 1px solid #00ff00\"></div>");

    CHECK(matches_golden("rounded_box_one_side", frame_text(context.get())));
}

TEST_CASE("a corner radius with more than 2 values is not valid") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = "<div id=\"box\" style=\"border-top-left-radius: 1px 2px 3px\"></div>";

    CHECK(computed(host, context.get(), html, "border-top-left-radius") == "0px");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:46 the value '1px 2px 3px' of 'border-top-left-radius' is not "
          "supported: use 1 or 2 lengths or percentages of 0 or more\n");
}

TEST_CASE("a border style other than solid draws as solid, with a warning") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const std::string html = "<div id=\"box\" style=\"border: 2px dashed red\"></div>";

    // The computed value stays as the author gave it, as in a browser.
    CHECK(computed(host, context.get(), html, "border-top-style") == "dashed");
    CHECK(host.diagnostics.text() ==
          "warning style.html:1:30 the border style 'dashed' is not supported yet: the border is "
          "solid\n");
}
