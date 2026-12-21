#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

using rakit::test::draw_list_text;
using rakit::test::matches_golden;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

// Loads `html` as "screen.html" and gives the document.
rkui_document load_html(TestHost& host, rkui_context* context, std::string html) {
    host.files.add("screen.html", std::move(html));
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "screen.html", 11, &document) == RKUI_OK);
    return document;
}

// Runs one frame and gives its draw list as text.
std::string frame_text(rkui_context* context) {
    CHECK(rkui_update(context, 1.0F / 60.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    return draw_list_text(draw_list);
}

} // namespace

TEST_CASE("a div with a size and a background color gives one solid rectangle") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");

    CHECK(matches_golden("one_box", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("block boxes stack from top to bottom, and children start at their parent") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 200px; height: 30px; background-color: #ff0000\">\n"
              "  <div style=\"width: 50px; height: 10px; background-color: #00ff00\"></div>\n"
              "  <div style=\"width: 60px; height: 12px; background-color: #0000ff\"></div>\n"
              "</div>\n"
              "<div style=\"width: 20px; height: 20px; background-color: #ffffff\"></div>");

    CHECK(matches_golden("stacked_boxes", frame_text(context.get())));
}

TEST_CASE("the head and its elements, a template and text give no boxes") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<!DOCTYPE html>\n"
              "<html><head><title style=\"width: 9px; height: 9px; background-color: #123\">"
              "Menu</title></head>\n"
              "<body style=\"margin: 0\">Text<template><div style=\"width: 5px; height: 5px; "
              "background-color: "
              "#fff\"></div></template>"
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>"
              "</body></html>");

    CHECK(matches_golden("one_box", frame_text(context.get())));
}

TEST_CASE("a style reads decimal lengths, zero with no unit, auto and short hex colors") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const rkui_document document =
        load_html(host, context.get(),
                  "<div style=\"WIDTH: 10.5px; height:4px;background-color:#F80C;\"></div>"
                  "<div style=\"width: 0; height: 2px; background-color: #fff\"></div>"
                  "<div style=\"width: 3px; height: auto; background-color: #fff\"></div>"
                  "<div style=\" width : 6px ; ; height : 2.25px ; background-color : #01020380 \">"
                  "</div>"
                  "<div style=\"width: 6px; height: 1px; background-color: transparent\"></div>");

    // The draw list has the edges of the boxes on whole pixels, so the
    // layout shows the decimal lengths.
    CHECK(matches_golden("style_values", frame_text(context.get())));
    std::array<rkui_element, 5> elements{};
    std::size_t count = 0;
    REQUIRE(rkui_document_query_selector_all(context.get(), document, "div", 3, elements.data(),
                                             elements.size(), &count) == RKUI_OK);
    REQUIRE(count == elements.size());
    rkui_element_layout first{};
    first.struct_size = sizeof(first);
    rkui_element_layout fourth{};
    fourth.struct_size = sizeof(fourth);
    REQUIRE(rkui_element_get_layout(context.get(), elements[0], &first) == RKUI_OK);
    REQUIRE(rkui_element_get_layout(context.get(), elements[3], &fourth) == RKUI_OK);
    CHECK(first.border_box.width == 10.5F);
    CHECK(fourth.border_box.height == 2.25F);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a style gives a warning for each property and value that is not supported") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 10deg; float: top; height: -4px;\n"
              "  background-color: purpleish; margin\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:20 the value '10deg' of 'width' is not supported: use auto, or a "
          "length or percentage of 0 or more\n"
          "warning screen.html:1:27 the property 'float' is not supported\n"
          "warning screen.html:1:47 the value '-4px' of 'height' is not supported: use auto, or a "
          "length or percentage of 0 or more\n"
          "warning screen.html:2:21 the value 'purpleish' of 'background-color' is not "
          "supported: use a color name, #rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), hsl(), "
          "hsla(), hwb(), lab(), lch(), oklab(), oklch(), color(), color-mix(), transparent or "
          "currentcolor\n"
          "warning screen.html:2:32 expected ':' after 'margin'\n");
}

TEST_CASE("a frame with no change gives changed 0, the same draw list and no allocation") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");
    const std::string first = frame_text(context.get());
    const std::size_t allocations = host.allocator.total_allocations();

    const std::string second = frame_text(context.get());

    CHECK(host.allocator.total_allocations() == allocations);
    CHECK(second.starts_with("changed 0\n"));
    CHECK(second.substr(second.find('\n')) == first.substr(first.find('\n')));
}

TEST_CASE("unloading a document gives a changed, empty draw list") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    const rkui_document document =
        load_html(host, context.get(),
                  "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");
    frame_text(context.get());

    REQUIRE(rkui_document_unload(context.get(), document) == RKUI_OK);

    CHECK(frame_text(context.get()) == "changed 1\n"
                                       "vertices 0\n"
                                       "indices 0 (16-bit)\n"
                                       "commands 0\n");
}

TEST_CASE("a document loaded later draws over the documents before it") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    host.files.add("back.html", "<div style=\"width: 8px; height: 8px; background-color: #f00\">"
                                "</div>");
    host.files.add("front.html", "<div style=\"width: 4px; height: 4px; background-color: #00f\">"
                                 "</div>");
    host.files.add("spare.html", "<div></div>");
    rkui_document spare = 0;
    rkui_document back = 0;
    rkui_document front = 0;
    // The front document takes the place of the spare one, which comes
    // first, so the draw order must come from the load order.
    REQUIRE(rkui_document_load(context.get(), "spare.html", 10, &spare) == RKUI_OK);
    REQUIRE(rkui_document_load(context.get(), "back.html", 9, &back) == RKUI_OK);
    REQUIRE(rkui_document_unload(context.get(), spare) == RKUI_OK);
    REQUIRE(rkui_document_load(context.get(), "front.html", 10, &front) == RKUI_OK);

    CHECK(matches_golden("load_order", frame_text(context.get())));
}

TEST_CASE("a context with 4-byte indices gives 32-bit indices") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.index_size = 4;
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    load_html(host, context,
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");

    CHECK(matches_golden("one_box_32_bit", frame_text(context)));
    CHECK(rkui_context_destroy(context) == RKUI_OK);
}

TEST_CASE("context create rejects an index size other than 0, 2 and 4") {
    TestHost host;
    rkui_context_desc desc = host.context_desc();
    desc.index_size = 1;
    rkui_context* context = nullptr;
    CHECK(rkui_context_create(&desc, &context) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(context == nullptr);
    desc.index_size = 3;
    CHECK(rkui_context_create(&desc, &context) == RKUI_ERROR_INVALID_ARGUMENT);
    desc.index_size = 8;
    CHECK(rkui_context_create(&desc, &context) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("with 16-bit indices, a new command starts when a command has 65536 vertices") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // 16385 rectangles need 65540 vertices: one more rectangle than a
    // command with 16-bit indices can hold.
    std::string html;
    for (int i = 0; i < 16385; ++i) {
        html += "<div style=\"width: 1px; height: 1px; background-color: #fff\"></div>";
    }
    load_html(host, context.get(), html);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(context.get(), &draw_list) == RKUI_OK);

    REQUIRE(draw_list.command_count == 2);
    CHECK(draw_list.commands[0].vertex_offset == 0);
    CHECK(draw_list.commands[0].index_offset == 0);
    CHECK(draw_list.commands[0].index_count == 16384 * 6);
    CHECK(draw_list.commands[1].vertex_offset == 65536);
    CHECK(draw_list.commands[1].index_offset == 16384 * 6);
    CHECK(draw_list.commands[1].index_count == 6);
    const auto* indices = static_cast<const std::uint16_t*>(draw_list.indices);
    constexpr std::size_t first_command_indices = std::size_t{16384} * 6;
    CHECK(indices[first_command_indices - 1] == 65535);
    CHECK(indices[first_command_indices] == 0);
    CHECK(draw_list.vertices[65536].y == 16384.0F);
}

TEST_CASE("update rejects a null context and a negative or not finite frame time") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    CHECK(rkui_update(nullptr, 0.0F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_update(context.get(), -0.001F) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_update(context.get(), std::numeric_limits<float>::quiet_NaN()) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_update(context.get(), std::numeric_limits<float>::infinity()) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
}

TEST_CASE("render rejects a null context or output and a wrong struct_size") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(nullptr, &draw_list) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_render(context.get(), nullptr) == RKUI_ERROR_INVALID_ARGUMENT);
    draw_list.struct_size = offsetof(rkui_draw_list, material_data) - 1;
    CHECK(rkui_render(context.get(), &draw_list) == RKUI_ERROR_INVALID_STRUCT_SIZE);
    draw_list.struct_size = sizeof(rkui_draw_list) + 8;
    CHECK(rkui_render(context.get(), &draw_list) == RKUI_ERROR_INVALID_STRUCT_SIZE);
}

TEST_CASE("render with the struct_size of the first version writes no material data") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    // A host of the first version has no place for the material data, so
    // the bytes after its struct must stay as they are.
    rkui_draw_list draw_list{};
    std::memset(&draw_list, 0xEE, sizeof(draw_list));
    draw_list.struct_size = offsetof(rkui_draw_list, material_data);
    REQUIRE(rkui_render(context.get(), &draw_list) == RKUI_OK);
    CHECK(draw_list.command_count == 1);
    const auto* bytes = reinterpret_cast<const unsigned char*>(&draw_list);
    for (std::size_t offset = offsetof(rkui_draw_list, material_data);
         offset < sizeof(rkui_draw_list); ++offset) {
        CHECK(bytes[offset] == 0xEE);
    }
}

TEST_CASE("update reports out of memory, keeps no partial frame, and the next update works") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");
    host.allocator.fail_after(0);

    CHECK(rkui_update(context.get(), 0.0F) == RKUI_ERROR_OUT_OF_MEMORY);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(context.get(), &draw_list) == RKUI_OK);
    CHECK(draw_list.changed == 0);
    CHECK(draw_list.vertex_count == 0);

    host.allocator.fail_after(SIZE_MAX);
    CHECK(matches_golden("one_box", frame_text(context.get())));
}

TEST_CASE("the children of a box start at the top of that box") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 10px; height: 30px\"></div>"
              "<div style=\"width: 10px; height: 20px\">"
              "<div style=\"width: 5px; height: 4px; background-color: #0f0\"></div></div>");

    CHECK(matches_golden("child_of_second_box", frame_text(context.get())));
}

TEST_CASE("a style gives a warning for a length with no digits and a color with no hex digit") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: px; height: .px; background-color: #12g\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:20 the value 'px' of 'width' is not supported: use auto, or a "
          "length or percentage of 0 or more\n"
          "warning screen.html:1:32 the value '.px' of 'height' is not supported: use auto, or a "
          "length or percentage of 0 or more\n"
          "warning screen.html:1:55 the value '#12g' of 'background-color' is not supported: use "
          "a color name, #rgb, #rgba, #rrggbb, #rrggbbaa, rgb(), rgba(), hsl(), hsla(), hwb(), "
          "lab(), lch(), oklab(), oklch(), color(), color-mix(), transparent or currentcolor\n");
}

TEST_CASE("a style with a character reference reports its warnings at the start of the value") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // The columns of the decoded value are not the columns of the file, so
    // the start of the value is the most exact place that is right.
    load_html(host, context.get(), "<div style=\"&#119;idth: 1px; colour: red\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:13 the property 'colour' is not supported\n");
}

TEST_CASE("a style gives a warning for a length too large for the layout") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(
        host, context.get(),
        "<div style=\"width: 99999999999999999999999999999999999999999999px; height: 16777216px;"
        " background-color: #fff\"></div>"
        "<div style=\"width: 16777217px; height: 1px; background-color: #fff\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:20 the value '99999999999999999999999999999999999999999999px' of "
          "'width' is too large: the largest length is 16777216px\n"
          "warning screen.html:1:137 the value '16777217px' of 'width' is too large: the largest "
          "length is 16777216px\n");
}

TEST_CASE("a style reads the unit px in any case") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100PX; height: 50Px; background-color: #ff8000\"></div>");

    CHECK(matches_golden("one_box", frame_text(context.get())));
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a style gives a warning for a declaration with no property name") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(), "<div style=\"width: 1px; : red\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:25 expected a property name before ':'\n");
}

TEST_CASE("a long diagnostic is cut before a character, so it stays UTF-8") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    std::string value;
    for (int i = 0; i < 200; ++i) {
        value += "\xC3\xA9"; // U+00E9, 2 bytes
    }
    load_html(host, context.get(), "<div style=\"background-color: " + value + "\"></div>");

    const std::string text = host.diagnostics.text();
    REQUIRE(text.starts_with("warning screen.html:1:31 the value '\xC3\xA9"));
    // The message is cut. Each lead byte 0xC3 must have its second byte.
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (static_cast<unsigned char>(text[i]) == 0xC3) {
            CHECK(i + 1 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0xA9);
        }
    }
}

TEST_CASE("a diagnostic shows each control character of the source as its code point") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              std::string("<div style=\"co\x01lour: red; \x1B[31mred\"></div>"));

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:13 the property 'coU+0001lour' is not supported\n"
          "warning screen.html:1:27 expected ':' after 'U+001B[31mred'\n");
}

TEST_CASE("a diagnostic shows DEL as its code point and keeps a no-break space") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(), "<div style=\"a\x7F\xC2\xA0: red\"></div>");

    CHECK(host.diagnostics.text() ==
          "warning screen.html:1:13 the property 'aU+007F\xC2\xA0' is not supported\n");
}

TEST_CASE("a diagnostic that is full stops at the first part that does not fit") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    // "the property '" is 14 bytes, so after 240 letters 2 bytes are left:
    // U+0001 needs 6, so the message must stop there and not take the "b"
    // after it.
    load_html(host, context.get(),
              "<div style=\"" + std::string(240, 'a') + "\x01" + "b: red\"></div>");

    const std::string text = host.diagnostics.text();
    CHECK(text.ends_with(std::string(240, 'a') + "' \n"));
    CHECK(!text.contains('b'));
}

TEST_CASE(
    "update out of memory after a frame gives a changed, empty draw list, not a partial one") {
    TestHost host;
    const TestContext context(host);
    REQUIRE(context.ok());
    load_html(host, context.get(),
              "<div style=\"width: 100px; height: 50px; background-color: #ff8000\"></div>");
    frame_text(context.get());
    host.files.add("second.html", "<div style=\"width: 4px; height: 4px; background-color: #fff\">"
                                  "</div><div style=\"width: 4px; height: 4px; background-color: "
                                  "#fff\"></div>");
    rkui_document second = 0;
    REQUIRE(rkui_document_load(context.get(), "second.html", 11, &second) == RKUI_OK);
    host.allocator.fail_after(0);

    CHECK(rkui_update(context.get(), 0.0F) == RKUI_ERROR_OUT_OF_MEMORY);

    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    REQUIRE(rkui_render(context.get(), &draw_list) == RKUI_OK);
    CHECK(draw_list_text(draw_list) == "changed 1\n"
                                       "vertices 0\n"
                                       "indices 0 (16-bit)\n"
                                       "commands 0\n");
    host.allocator.fail_after(SIZE_MAX);
    CHECK(frame_text(context.get()).starts_with("changed 1\nvertices 12\n"));
}

TEST_CASE("render with a null context writes a zero draw list") {
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    draw_list.changed = 1;
    draw_list.vertex_count = 9;
    draw_list.index_size = 2;

    CHECK(rkui_render(nullptr, &draw_list) == RKUI_ERROR_INVALID_ARGUMENT);

    CHECK(draw_list.struct_size == sizeof(rkui_draw_list));
    CHECK(draw_list.changed == 0);
    CHECK(draw_list.vertex_count == 0);
    CHECK(draw_list.index_size == 0);
}
