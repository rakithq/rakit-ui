#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::draw_list_text;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

rkui_result set_viewport(rkui_context* context, float width, float height,
                         float pixel_ratio = 0.0F) {
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(rkui_viewport);
    viewport.width = width;
    viewport.height = height;
    viewport.pixel_ratio = pixel_ratio;
    return rkui_set_viewport(context, &viewport);
}

// A context with an 800 x 600 viewport and one document "screen.html".
class Screen {
  public:
    explicit Screen(std::string html) : context_(host_) {
        REQUIRE(context_.ok());
        CHECK(set_viewport(context_.get(), 800.0F, 600.0F) == RKUI_OK);
        host_.files.add("screen.html", std::move(html));
        CHECK(rkui_document_load(context_.get(), "screen.html", 11, &document_) == RKUI_OK);
        CHECK(rkui_update(context_.get(), 0.0F) == RKUI_OK);
    }

    [[nodiscard]] rkui_context* context() const noexcept { return context_.get(); }
    [[nodiscard]] TestHost& host() noexcept { return host_; }

    [[nodiscard]] rkui_element element(std::string_view element_id) const {
        rkui_element element = 0;
        CHECK(rkui_document_find_element_by_id(context_.get(), document_, element_id.data(),
                                               element_id.size(), &element) == RKUI_OK);
        CHECK(element != 0);
        return element;
    }

    [[nodiscard]] rkui_element_layout layout(std::string_view element_id) const {
        rkui_element_layout layout{};
        layout.struct_size = sizeof(rkui_element_layout);
        CHECK(rkui_element_get_layout(context_.get(), element(element_id), &layout) == RKUI_OK);
        return layout;
    }

    // The border box of an element as "x y width height", or "no box".
    [[nodiscard]] std::string box(std::string_view element_id) const {
        const rkui_element_layout found = layout(element_id);
        if (found.has_box == 0) {
            return "no box";
        }
        std::array<char, 128> text{};
        std::snprintf(
            text.data(), text.size(), "%g %g %g %g", static_cast<double>(found.border_box.x),
            static_cast<double>(found.border_box.y), static_cast<double>(found.border_box.width),
            static_cast<double>(found.border_box.height));
        return text.data();
    }

    [[nodiscard]] std::string computed(std::string_view element_id,
                                       std::string_view property) const {
        std::array<char, 64> buffer{};
        std::size_t length = 0;
        CHECK(rkui_element_get_computed_style(context_.get(), element(element_id), property.data(),
                                              property.size(), buffer.data(), buffer.size(),
                                              &length) == RKUI_OK);
        return {buffer.data(), length <= buffer.size() ? length : 0};
    }

  private:
    TestHost host_;
    TestContext context_;
    rkui_document document_ = 0;
};

// Runs an update and gives the size of the border box of an element as
// "widthxheight".
std::string size_after_update(rkui_context* context, rkui_element element) {
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    CHECK(rkui_element_get_layout(context, element, &layout) == RKUI_OK);
    return std::to_string(static_cast<int>(layout.border_box.width)) + "x" +
           std::to_string(static_cast<int>(layout.border_box.height));
}

std::string edges_text(const rkui_edges& edges) {
    std::array<char, 128> text{};
    std::snprintf(text.data(), text.size(), "%g %g %g %g", static_cast<double>(edges.top),
                  static_cast<double>(edges.right), static_cast<double>(edges.bottom),
                  static_cast<double>(edges.left));
    return text.data();
}

} // namespace

TEST_CASE("set viewport rejects a null context or viewport, a bad size and bad numbers") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(rkui_viewport);
    viewport.width = 10.0F;
    viewport.height = 10.0F;

    CHECK(rkui_set_viewport(nullptr, &viewport) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_viewport(context.get(), nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    viewport.struct_size = 4;
    CHECK(rkui_set_viewport(context.get(), &viewport) == RKUI_ERROR_INVALID_STRUCT_SIZE);
    viewport.struct_size = sizeof(rkui_viewport) + 1;
    CHECK(rkui_set_viewport(context.get(), &viewport) == RKUI_ERROR_INVALID_STRUCT_SIZE);
    constexpr float infinity = std::numeric_limits<float>::infinity();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(set_viewport(context.get(), -1.0F, 10.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), 10.0F, nan) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), infinity, 10.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), 10.0F, 10.0F, -1.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), 10.0F, 10.0F, nan) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), 1e30F, 10.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_viewport(context.get(), 0.0F, 0.0F, 2.0F) == RKUI_OK);
}

TEST_CASE("get layout gives the border box and the edges of an element after an update") {
    const Screen screen("<div id=\"a\" style=\"margin: 1px 2px 3px 4px; border: 5px solid; "
                        "padding: 6px 7px 8px 9px; height: 20px\"></div>");

    const rkui_element_layout layout = screen.layout("a");
    CHECK(layout.has_box == 1);
    CHECK(screen.box("a") == "4 1 794 44");
    CHECK(edges_text(layout.margin) == "1 2 3 4");
    CHECK(edges_text(layout.border) == "5 5 5 5");
    CHECK(edges_text(layout.padding) == "6 7 8 9");
}

TEST_CASE("get layout gives no box before the first update") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    REQUIRE(set_viewport(context.get(), 800.0F, 600.0F) == RKUI_OK);
    host.files.add("screen.html", R"(<div id="a"></div>)");
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "screen.html", 11, &document) == RKUI_OK);
    rkui_element element = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "a", 1, &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);
    layout.has_box = 7;

    CHECK(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
    CHECK(layout.has_box == 0);
    CHECK(layout.border_box.width == 0.0F);
    CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
    CHECK(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
    CHECK(layout.has_box == 1);
}

TEST_CASE("get layout gives no box and zero values for the head and for display none") {
    const Screen screen(
        "<head id=\"h\"></head><div id=\"a\"></div>"
        "<div id=\"n\" style=\"display: none; margin: 5px\"><p id=\"c\"></p></div>");

    for (const std::string_view element_id : {"h", "n", "c"}) {
        const rkui_element_layout layout = screen.layout(element_id);
        CHECK(layout.has_box == 0);
        CHECK(layout.border_box.x == 0.0F);
        CHECK(layout.margin.top == 0.0F);
    }
}

TEST_CASE("get layout rejects bad arguments and gives zero values on failure") {
    const Screen screen(R"(<div id="a"></div>)");
    rkui_element_layout layout{};
    layout.struct_size = sizeof(rkui_element_layout);

    CHECK(rkui_element_get_layout(nullptr, screen.element("a"), &layout) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_element_get_layout(screen.context(), screen.element("a"), nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    layout.has_box = 1;
    layout.border_box.width = 5.0F;
    CHECK(rkui_element_get_layout(screen.context(), screen.element("a") + 1000, &layout) ==
          RKUI_ERROR_INVALID_HANDLE);
    CHECK(layout.has_box == 0);
    CHECK(layout.border_box.width == 0.0F);
    CHECK(layout.struct_size == sizeof(rkui_element_layout));
    layout.struct_size = 4;
    CHECK(rkui_element_get_layout(screen.context(), screen.element("a"), &layout) ==
          RKUI_ERROR_INVALID_STRUCT_SIZE);
}

TEST_CASE("the user agent style sheet gives the body a margin and hides the head") {
    const Screen screen("<html><head id=\"h\"><title>t</title></head>"
                        "<body id=\"b\"><div id=\"a\" style=\"height: 10px\"></div></body></html>");

    CHECK(screen.box("h") == "no box");
    CHECK(screen.box("b") == "8 8 784 10");
    CHECK(screen.box("a") == "8 8 784 10");
    CHECK(screen.computed("b", "margin-top") == "8px");
    CHECK(screen.computed("h", "display") == "none");
}

TEST_CASE("the user agent style sheet gives headings, paragraphs and lists their sizes and "
          "margins") {
    const Screen screen("<body style=\"margin: 0\"><h1 id=\"h1\"></h1><h2 id=\"h2\"></h2>"
                        "<h3 id=\"h3\"></h3><h4 id=\"h4\"></h4><h5 id=\"h5\"></h5>"
                        "<h6 id=\"h6\"></h6><p id=\"p\"></p><ul id=\"ul\"><li id=\"li\"></li>"
                        "<ol id=\"ol\"></ol></ul></body>");

    CHECK(screen.computed("h1", "font-size") == "32px");
    CHECK(screen.computed("h1", "margin-top") == "21.44px");
    CHECK(screen.computed("h2", "font-size") == "24px");
    CHECK(screen.computed("h2", "margin-bottom") == "19.92px");
    CHECK(screen.computed("h3", "font-size") == "18.72px");
    CHECK(screen.computed("h3", "margin-top") == "18.72px");
    CHECK(screen.computed("h4", "font-size") == "16px");
    CHECK(screen.computed("h4", "margin-top") == "21.28px");
    CHECK(screen.computed("h5", "font-size") == "13.28px");
    CHECK(screen.computed("h5", "margin-top") == "22.1776px");
    CHECK(screen.computed("h6", "font-size") == "10.72px");
    CHECK(screen.computed("h6", "margin-top") == "24.9776px");
    CHECK(screen.computed("p", "margin-top") == "16px");
    CHECK(screen.computed("p", "margin-left") == "0px");
    CHECK(screen.computed("ul", "margin-top") == "16px");
    CHECK(screen.computed("ul", "padding-left") == "40px");
    CHECK(screen.computed("ol", "margin-top") == "0px");
    CHECK(screen.computed("ol", "padding-left") == "40px");
    CHECK(screen.box("li").starts_with("40 "));
    CHECK(screen.box("li").ends_with(" 760 0"));
}

TEST_CASE("a block with auto width fills its parent, inside the margins, borders and paddings") {
    const Screen screen(
        "<div id=\"a\" style=\"width: 300px; padding: 10px; border: 2px solid\">"
        "<div id=\"b\" style=\"margin: 0 5px; padding-left: 3px; height: 4px\"></div>"
        "<div id=\"c\" style=\"margin-left: -10px; height: 1px\"></div></div>");

    CHECK(screen.box("a") == "0 0 324 29");
    CHECK(screen.box("b") == "17 12 290 4");
    CHECK(screen.box("c") == "2 16 310 1");
}

TEST_CASE("a block size can be a percentage, and border-box sizes include border and padding") {
    const Screen screen(
        "<div id=\"a\" style=\"width: 50%; height: 25%\"><div id=\"b\" style=\"width: 10%; "
        "height: 50%; padding: 5%; box-sizing: border-box; border: 1px solid\"></div>"
        "<div id=\"c\" style=\"width: 100px; height: 10px; padding: 5px; border: 1px solid\">"
        "<div id=\"d\" style=\"height: 50%\"></div></div></div>");

    CHECK(screen.box("a") == "0 0 400 150");
    // A border box is never smaller than its borders and paddings.
    CHECK(screen.box("b") == "0 0 42 75");
    CHECK(screen.box("c") == "0 75 112 22");
    // The parent has a height, so a percentage height has a size.
    CHECK(screen.box("d") == "6 81 100 5");
}

TEST_CASE("a percentage height is auto when the parent height depends on its content") {
    const Screen screen("<div><div id=\"a\" style=\"height: 50%\">"
                        "<div style=\"height: 7px\"></div></div></div>");

    CHECK(screen.box("a") == "0 0 800 7");
}

TEST_CASE("min and max sizes limit the width and the height, and min wins over max") {
    const Screen screen(
        "<div id=\"a\" style=\"max-width: 100px; min-height: 20px; max-height: 5px\"></div>"
        "<div id=\"b\" style=\"width: 10px; min-width: 50%; height: 50px; max-height: 30px\"></div>"
        "<div id=\"c\" style=\"width: 10px; max-width: 5px; min-width: 7px; height: 1px; "
        "box-sizing: border-box; padding: 2px\"></div>");

    CHECK(screen.box("a") == "0 0 100 20");
    CHECK(screen.box("b") == "0 20 400 30");
    CHECK(screen.box("c") == "0 50 7 4");
}

TEST_CASE("auto margins center a block with a width, or push it to one side") {
    const Screen screen(
        "<div id=\"a\" style=\"width: 200px; margin: 0 auto; height: 1px\"></div>"
        "<div id=\"b\" style=\"width: 200px; margin-left: auto; height: 1px\"></div>"
        "<div id=\"c\" style=\"max-width: 100px; margin: 0 auto; height: 1px\"></div>"
        "<div id=\"d\" style=\"width: 900px; margin: 0 auto; height: 1px\"></div>");

    CHECK(screen.box("a") == "300 0 200 1");
    CHECK(screen.box("b") == "600 1 200 1");
    CHECK(screen.box("c") == "350 2 100 1");
    CHECK(screen.box("d") == "0 3 900 1");
    CHECK(edges_text(screen.layout("a").margin) == "0 300 0 300");
}

TEST_CASE("the margins of block siblings collapse to the largest one") {
    const Screen screen(
        "<div id=\"a\" style=\"height: 10px; margin-bottom: 20px\"></div>"
        "<div id=\"b\" style=\"height: 10px; margin-top: 30px; margin-bottom: -5px\"></div>"
        "<div id=\"c\" style=\"height: 10px; margin-top: 15px\"></div>"
        "<div id=\"d\" style=\"height: 10px; margin-top: -8px\"></div>");

    CHECK(screen.box("a") == "0 0 800 10");
    CHECK(screen.box("b") == "0 40 800 10");
    CHECK(screen.box("c") == "0 60 800 10");
    // A negative margin moves the box up.
    CHECK(screen.box("d") == "0 62 800 10");
}

TEST_CASE("the margins of a parent and its first and last child collapse") {
    const Screen screen(
        "<html><body style=\"margin: 0\">"
        "<div id=\"p\" style=\"margin-top: 10px; margin-bottom: 4px\">"
        "<div id=\"a\" style=\"height: 10px; margin-top: 25px\"></div>"
        "<div id=\"b\" style=\"height: 10px; margin-bottom: 12px\"></div></div>"
        "<div id=\"n\" style=\"height: 1px\"></div>"
        "<div id=\"q\" style=\"padding-top: 1px; margin-top: 10px\">"
        "<div id=\"c\" style=\"height: 10px; margin-top: 25px\"></div></div></body></html>");

    CHECK(screen.box("p") == "0 25 800 20");
    CHECK(screen.box("a") == "0 25 800 10");
    CHECK(screen.box("b") == "0 35 800 10");
    CHECK(screen.box("n") == "0 57 800 1");
    // A padding separates the margins of the parent and the child.
    CHECK(screen.box("q") == "0 68 800 36");
    CHECK(screen.box("c") == "0 94 800 10");
}

TEST_CASE("the margins of an empty block collapse through it") {
    const Screen screen(
        "<html><body style=\"margin: 0\">"
        "<div id=\"a\" style=\"height: 10px; margin-bottom: 5px\"></div>"
        "<div id=\"e\" style=\"margin-top: 20px; margin-bottom: 8px\"></div>"
        "<div id=\"b\" style=\"height: 10px; margin-top: 12px\"></div></body></html>");

    CHECK(screen.box("e") == "0 30 800 0");
    CHECK(screen.box("b") == "0 30 800 10");
}

TEST_CASE("computed width, height, margins and paddings give the used px after an update") {
    const Screen screen(
        "<div id=\"a\" style=\"width: 50%; padding: 10%; margin: auto 5%\"></div>"
        "<div id=\"b\" style=\"width: 50%; box-sizing: border-box; padding: 10px\"></div>"
        "<div id=\"n\" style=\"display: none; width: 50%; margin-top: 10%\"></div>");

    CHECK(screen.computed("a", "width") == "400px");
    CHECK(screen.computed("a", "height") == "0px");
    CHECK(screen.computed("a", "padding-top") == "80px");
    CHECK(screen.computed("a", "margin-left") == "40px");
    CHECK(screen.computed("a", "margin-top") == "0px");
    CHECK(screen.computed("b", "width") == "400px");
    CHECK(screen.computed("n", "width") == "50%");
    CHECK(screen.computed("n", "height") == "auto");
    CHECK(screen.computed("n", "margin-top") == "10%");
}

TEST_CASE("a new viewport size changes vw and percentages at the next update") {
    Screen screen("<div id=\"a\" style=\"width: 50vw; height: 10vh; "
                  "background-color: #f00\"></div><div id=\"b\" style=\"width: 50%\"></div>");
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(screen.context(), &draw_list) == RKUI_OK);

    REQUIRE(set_viewport(screen.context(), 400.0F, 200.0F) == RKUI_OK);
    // The layout changes only at the next update.
    CHECK(screen.box("a") == "0 0 400 60");
    REQUIRE(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    REQUIRE(rkui_render(screen.context(), &draw_list) == RKUI_OK);

    CHECK(screen.box("a") == "0 0 200 20");
    CHECK(screen.box("b") == "0 20 200 0");
    CHECK(screen.computed("a", "width") == "200px");
    CHECK(draw_list.changed == 1);
    CHECK(draw_list_text(draw_list).contains("xy 200 20"));
    CHECK(screen.host().diagnostics.text().empty());
}

TEST_CASE("the same viewport size again does no work at the next update") {
    Screen screen(R"(<div style="width: 50vw; height: 1px; background-color: #f00"></div>)");
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(screen.context(), &draw_list) == RKUI_OK);
    const std::size_t allocations = screen.host().allocator.total_allocations();

    REQUIRE(set_viewport(screen.context(), 800.0F, 600.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    REQUIRE(rkui_render(screen.context(), &draw_list) == RKUI_OK);

    CHECK(draw_list.changed == 0);
    CHECK(screen.host().allocator.total_allocations() == allocations);
}

TEST_CASE("a viewport change gives warnings of the style sheets only once, at the load") {
    Screen screen(R"html(<div id="a" style="width: 10vw; height: var(--missing)"></div>)html");
    const std::string diagnostics = screen.host().diagnostics.text();
    CHECK(diagnostics ==
          "warning screen.html:1:41 the variable '--missing' in the value of 'height' has no "
          "value\n");

    REQUIRE(set_viewport(screen.context(), 400.0F, 200.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.context(), 0.0F) == RKUI_OK);

    CHECK(screen.host().diagnostics.text() == diagnostics);
    CHECK(screen.box("a") == "0 0 40 0");
}

TEST_CASE("a viewport change that runs out of memory fails the update, and the next update "
          "tries again") {
    Screen screen(R"(<div id="a" style="width: 10vw; height: 1px"></div>)");
    REQUIRE(set_viewport(screen.context(), 400.0F, 200.0F) == RKUI_OK);
    screen.host().allocator.fail_after(0);

    CHECK(rkui_update(screen.context(), 0.0F) == RKUI_ERROR_OUT_OF_MEMORY);
    screen.host().allocator.fail_after(std::numeric_limits<std::size_t>::max());
    CHECK(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    CHECK(screen.box("a") == "0 0 40 1");
}

TEST_CASE("a new viewport size applies the @media rules that match it") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    host.files.add("menu.html", "<link rel=\"stylesheet\" href=\"menu.css\">"
                                "<link rel=\"stylesheet\" href=\"wide.css\" "
                                "media=\"(min-width: 1000px)\">"
                                "<div id=\"a\"></div>");
    host.files.add("menu.css",
                   "div { height: 10px } @media (max-width: 500px) { div { width: 50px } }");
    host.files.add("wide.css", "div { height: 99px }");
    REQUIRE(set_viewport(context.get(), 800.0F, 600.0F) == RKUI_OK);
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "menu.html", 9, &document) == RKUI_OK);
    rkui_element element = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "a", 1, &element) == RKUI_OK);

    CHECK(size_after_update(context.get(), element) == "800x10");
    REQUIRE(set_viewport(context.get(), 400.0F, 600.0F) == RKUI_OK);
    CHECK(size_after_update(context.get(), element) == "50x10");
    REQUIRE(set_viewport(context.get(), 1200.0F, 600.0F) == RKUI_OK);
    CHECK(size_after_update(context.get(), element) == "1200x99");
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("computed min-width and min-height give auto only for a flex item, as in a browser") {
    const Screen screen("<div id=\"a\"></div><div id=\"n\" style=\"display: none\"></div>"
                        "<div style=\"display: flex\"><div id=\"item\"></div></div>"
                        "<div id=\"set\" style=\"min-width: 5px\"></div>");

    CHECK(screen.computed("a", "min-width") == "0px");
    CHECK(screen.computed("a", "min-height") == "0px");
    CHECK(screen.computed("n", "min-width") == "0px");
    CHECK(screen.computed("item", "min-width") == "auto");
    CHECK(screen.computed("item", "min-height") == "auto");
    CHECK(screen.computed("set", "min-width") == "5px");
}

TEST_CASE("the margins of an empty first child and of an empty child after content collapse "
          "through them") {
    const Screen screen("<html><body style=\"margin: 0\">"
                        "<div id=\"p\"><div style=\"margin-bottom: 30px\"></div>"
                        "<div id=\"a\" style=\"height: 10px\"></div>"
                        "<div style=\"margin-bottom: 40px\"></div>"
                        "<div id=\"b\" style=\"height: 10px; margin-top: 5px\"></div></div>"
                        "</body></html>");

    CHECK(screen.box("p") == "0 30 800 60");
    CHECK(screen.box("a") == "0 30 800 10");
    CHECK(screen.box("b") == "0 80 800 10");
}

TEST_CASE("a new viewport height alone changes vh at the next update") {
    const Screen screen(R"(<div id="a" style="height: 10vh"></div>)");
    REQUIRE(set_viewport(screen.context(), 800.0F, 300.0F) == RKUI_OK);
    REQUIRE(rkui_update(screen.context(), 0.0F) == RKUI_OK);

    CHECK(screen.box("a") == "0 0 800 30");
}

TEST_CASE("a hidden child of a flex container gives 0px for a min size of auto") {
    const Screen screen("<div style=\"display: flex\">"
                        "<div id=\"hidden\" style=\"display: none\"></div></div>");

    CHECK(screen.computed("hidden", "min-width") == "0px");
}

TEST_CASE("an element nested deeper than the layout allows gives one warning and no box") {
    std::string html;
    for (int level = 0; level < 260; ++level) {
        html += "<div id=\"d" + std::to_string(level) + "\">";
    }
    for (int level = 0; level < 260; ++level) {
        html += "</div>";
    }
    Screen screen(html);

    CHECK(screen.layout("d255").has_box == 1);
    CHECK(screen.layout("d256").has_box == 0);
    CHECK(screen.layout("d259").has_box == 0);
    CHECK(screen.host().diagnostics.text() ==
          "warning screen.html:1:3731 the element is nested more than 256 levels deep: it and "
          "its children have no box\n");
}

TEST_CASE("an update after a change in a grid moves its items") {
    const Screen screen(R"(<body style="margin: 0"><div id="grid" style="display: grid; width: 90px;
grid-template-columns: repeat(3, 1fr); grid-auto-rows: 10px"><i id="a"></i><i id="b"></i></div></body>)");
    CHECK(screen.box("b") == "30 0 30 10");
    const std::string_view columns = "display: grid; width: 90px; grid-template-columns: 20px 1fr";
    CHECK(rkui_element_set_attribute(screen.context(), screen.element("grid"), "style", 5,
                                     columns.data(), columns.size()) == RKUI_OK);
    const std::string_view place = "grid-column: 1 / -1; height: 5px";
    CHECK(rkui_element_set_attribute(screen.context(), screen.element("a"), "style", 5,
                                     place.data(), place.size()) == RKUI_OK);
    CHECK(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    CHECK(screen.box("a") == "0 0 90 5");
    CHECK(screen.box("b") == "0 5 20 0");
    CHECK(screen.box("grid") == "0 0 90 5");
    CHECK(screen.computed("grid", "grid-template-columns") == "20px 1fr");
}

TEST_CASE("the width of a grid changes the number of its auto-fill columns") {
    const Screen screen(R"(<body style="margin: 0"><div id="grid" style="display: grid;
grid-template-columns: repeat(auto-fill, 30px); grid-auto-rows: 10px"><i id="a"></i><i id="b"></i>
<i id="c"></i></div></body>)");
    CHECK(screen.box("c") == "60 0 30 10");
    const std::string_view narrow = "display: grid; width: 80px; grid-auto-rows: 10px;"
                                    " grid-template-columns: repeat(auto-fill, 30px)";
    CHECK(rkui_element_set_attribute(screen.context(), screen.element("grid"), "style", 5,
                                     narrow.data(), narrow.size()) == RKUI_OK);
    CHECK(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    CHECK(screen.box("b") == "30 0 30 10");
    CHECK(screen.box("c") == "0 10 30 10");
    CHECK(screen.computed("grid", "grid-template-columns") == "repeat(auto-fill, 30px)");
}

TEST_CASE("a change of the content of a grid item changes the size of its column") {
    const Screen screen(R"(<body style="margin: 0"><div style="display: grid; width: 90px;
grid-template-columns: auto 1fr"><i id="a"><b id="c" style="display: block; width: 10px"></b></i>
<i id="b"></i></div></body>)");
    CHECK(screen.box("b") == "10 0 80 0");
    const std::string_view wide = "display: block; width: 25px";
    CHECK(rkui_element_set_attribute(screen.context(), screen.element("c"), "style", 5, wide.data(),
                                     wide.size()) == RKUI_OK);
    CHECK(rkui_update(screen.context(), 0.0F) == RKUI_OK);
    CHECK(screen.box("b") == "25 0 65 0");
}
