// Tests of opacity groups (rkui_context_desc.group_memory_limit): an element
// with opacity below 1 fades as one picture. See
// docs/adr/0026-opacity-groups.md.
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <string_view>

using rakit::test::draw_list_text;
using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

constexpr float viewport_width = 400.0F;
constexpr float viewport_height = 300.0F;
constexpr std::size_t large_limit = std::size_t{64} * 1024 * 1024;

// A red panel at half opacity with a blue part and a green part on top.
constexpr std::string_view overlap_panel =
    R"html(<div style="opacity: 0.5; background-color: #ff0000">)html"
    R"html(<div style="background-color: #0000ff; width: 60px"></div>)html"
    R"html(<div style="background-color: #00ff00; width: 30px"></div></div>)html";

// A color with premultiplied alpha, from 0 to 1.
using Pixel = std::array<float, 4>;

std::uint32_t index_at(const rkui_draw_list& list, std::uint32_t position) {
    return list.index_size == 2 ? static_cast<const std::uint16_t*>(list.indices)[position]
                                : static_cast<const std::uint32_t*>(list.indices)[position];
}

// NOLINTBEGIN(misc-no-recursion): the groups of the tests are a few levels deep.
// Draws the color of the commands from `first` to `last` at one point, as a
// renderer does that follows the comment of rkui_draw_group. It knows only
// solid boxes, rounded boxes with no radius and groups.
Pixel draw_point(const rkui_draw_list& list, std::uint32_t first, std::uint32_t last, float left,
                 float top) {
    Pixel out{};
    const std::span<const rkui_vertex> vertices(list.vertices, list.vertex_count);
    for (std::uint32_t index = first; index < last; ++index) {
        const rkui_draw_command& command = list.commands[index];
        const bool is_group = command.material == RKUI_MATERIAL_GROUP;
        const rkui_rect& scissor = command.scissor;
        const bool visible =
            command.use_scissor == 0 || (left >= scissor.x && left < scissor.x + scissor.width &&
                                         top >= scissor.y && top < scissor.y + scissor.height);
        const std::uint32_t quads = command.index_count / 6;
        for (std::uint32_t quad = 0; visible && quad < quads; ++quad) {
            const std::uint32_t index_start = command.index_offset + (quad * 6);
            const rkui_vertex& start =
                vertices[command.vertex_offset + index_at(list, index_start)];
            const rkui_vertex& end =
                vertices[command.vertex_offset + index_at(list, index_start + 2)];
            if (left < start.x || left >= end.x || top < start.y || top >= end.y) {
                continue;
            }
            const float alpha = static_cast<float>(start.color[3]) / 255.0F;
            Pixel source = {
                static_cast<float>(start.color[0]) / 255.0F,
                static_cast<float>(start.color[1]) / 255.0F,
                static_cast<float>(start.color[2]) / 255.0F,
                1.0F,
            };
            if (is_group) {
                source = draw_point(list, index + 1,
                                    index + 1 + list.groups[command.texture - 1].command_count,
                                    left, top);
            }
            for (std::size_t channel = 0; channel < out.size(); ++channel) {
                out.at(channel) =
                    (source.at(channel) * alpha) + (out.at(channel) * (1.0F - (source[3] * alpha)));
            }
        }
        if (is_group) {
            index += list.groups[command.texture - 1].command_count;
        }
    }
    return out;
}
// NOLINTEND(misc-no-recursion)

// A screen with groups of at most `limit` bytes.
struct Screen {
    explicit Screen(std::string_view html, std::size_t limit = large_limit,
                    float pixel_ratio = 1.0F, bool update = true, std::uint32_t index_size = 0)
        : context(host_with(host, limit, index_size)) {
        host.files.add("fonts/NotoSans-Regular.ttf",
                       read_browser_file("fonts/NotoSans-Regular.ttf"));
        host.files.add("screen.css",
                       "@font-face { font-family: Noto Sans; src: "
                       "url(fonts/NotoSans-Regular.ttf) }\n"
                       "body { margin: 0; font: 16px Noto Sans } div { position: absolute; "
                       "left: 0; top: 0; width: 100px; height: 100px }\n"
                       "@keyframes fade { from { opacity: 0.2 } to { opacity: 0.8 } }");
        host.files.add("screen.html",
                       R"(<link rel="stylesheet" href="screen.css">)" + std::string(html));
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        viewport.width = viewport_width;
        viewport.height = viewport_height;
        viewport.pixel_ratio = pixel_ratio;
        ok = context.ok() && rkui_set_viewport(context.get(), &viewport) == RKUI_OK &&
             rkui_document_load(context.get(), "screen.html", 11, &document) == RKUI_OK &&
             (!update || rkui_update(context.get(), 0.0F) == RKUI_OK);
    }

    static TestHost& host_with(TestHost& host, std::size_t limit, std::uint32_t index_size) {
        host.index_size = index_size;
        host.group_memory_limit = limit;
        return host;
    }

    [[nodiscard]] rkui_draw_list list() const {
        rkui_draw_list out{};
        out.struct_size = sizeof(out);
        CHECK(rkui_render(context.get(), &out) == RKUI_OK);
        return out;
    }

    // The red, green and blue of a point over black, from 0 to 255.
    [[nodiscard]] std::array<int, 3> color(float left, float top) const {
        const rkui_draw_list drawn = list();
        const Pixel pixel = draw_point(drawn, 0, drawn.command_count, left, top);
        std::array<int, 3> out{};
        for (std::size_t channel = 0; channel < out.size(); ++channel) {
            out.at(channel) = static_cast<int>(std::lround(pixel.at(channel) * 255.0F));
        }
        return out;
    }

    TestHost host;
    TestContext context;
    rkui_document document = 0;
    bool ok = false;
};

// The text of a draw list without its first line, "changed 0" or "changed 1".
std::string all_but_changed(const rkui_draw_list& list) {
    const std::string text = draw_list_text(list);
    return text.substr(text.find('\n') + 1);
}

// True when each channel of the two colors differs by at most 1.
bool near(const std::array<int, 3>& first, const std::array<int, 3>& second) {
    return std::ranges::equal(first, second,
                              [](int left, int right) { return std::abs(left - right) <= 1; });
}

} // namespace

TEST_CASE("the parts of a faded panel do not show through each other") {
    const Screen screen(overlap_panel);
    REQUIRE(screen.ok);

    // At each point, half of the color on top, and nothing of the colors
    // below it.
    CHECK(near(screen.color(10.0F, 50.0F), {0, 128, 0}));
    CHECK(near(screen.color(45.0F, 50.0F), {0, 0, 128}));
    CHECK(near(screen.color(80.0F, 50.0F), {128, 0, 0}));
}

TEST_CASE("without a memory limit, a faded panel has no group") {
    const Screen screen(overlap_panel, 0);
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    CHECK(list.group_count == 0);
    // The red panel shows through its green part.
    CHECK(near(screen.color(10.0F, 50.0F), {32, 128, 64}));
}

TEST_CASE("a faded element with no parts over each other draws the same as without groups") {
    // Each of these is one draw list with and without the limit, also with
    // the boxes next to it, which share a draw command.
    for (
        const char* html : {
            R"html(<div style="opacity: 0.5; background-color: #ff0000"></div>)html",
            R"html(<div style="background-color: #00ff00"></div>)html"
            R"html(<div style="opacity: 0.5; background-color: #ff0000"></div>)html"
            R"html(<div style="background-color: #0000ff"></div>)html",
            R"html(<div style="opacity: 0.5"><div style="background-color: #ff0000"></div>)html"
            R"html(<div style="background-color: #0000ff; left: 100px"></div></div>)html",
            R"html(<div style="opacity: 0.5"><div style="opacity: 0.5; background-color: #ff0000">)html"
            R"html(</div></div>)html",
            // The second box starts where the first one ends.
            R"html(<div style="opacity: 0.5"><div style="background-color: #ff0000; left: 100px">)html"
            R"html(</div><div style="background-color: #0000ff"></div></div>)html",
            // Two boxes with a shape do not share a command.
            R"html(<div style="border-radius: 8px; background-color: #00ff00"></div>)html"
            R"html(<div style="opacity: 0.5; border-radius: 8px; background-color: #ff0000; )html"
            R"html(left: 200px"></div>)html",
            // A faded element that draws nothing, between two boxes.
            R"html(<div style="background-color: #00ff00"></div><div style="opacity: 0.5"></div>)html"
            R"html(<div style="background-color: #0000ff"></div>)html",
            R"html(<div style="opacity: 0.5; border-radius: 8px; border: 4px solid #ffffff"></div>)html",
            R"html(<div style="opacity: 0.5">AVAV</div>)html",
            R"html(<p>A <span style="opacity: 0.5">B</span> C</p>)html",
            R"html(<div style="opacity: 0"><div style="background-color: #ff0000"></div>)html"
            R"html(<div style="background-color: #00ff00"></div></div>)html",
            // Out of the viewport.
            R"html(<div style="opacity: 0.5; left: 1000px; background-color: #ff0000">)html"
            R"html(<div style="background-color: #0000ff"></div></div>)html",
        }) {
        const Screen with(html);
        const Screen without(html, 0);
        REQUIRE(with.ok);
        REQUIRE(without.ok);
        CHECK(with.list().group_count == 0);
        CHECK(all_but_changed(with.list()) == all_but_changed(without.list()));
    }
}

TEST_CASE("a group has the bounds of its content in whole device pixels, in the viewport") {
    const Screen screen(
        R"html(<div style="opacity: 0.5; left: 350.3px; top: 10.2px; width: 80px;)html"
        R"html( height: 20.2px; border-radius: 3px; background-color: #ff0000">)html"
        R"html(<div style="background-color: #0000ff; width: 10px; height: 10px">)html"
        R"html(</div></div>)html",
        large_limit, 2.0F);
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    REQUIRE(list.group_count == 1);
    const rkui_rect& bounds = list.groups[0].bounds;
    CHECK(bounds.x * 2.0F == static_cast<float>(static_cast<int>(bounds.x * 2.0F)));
    CHECK(bounds.y * 2.0F == static_cast<float>(static_cast<int>(bounds.y * 2.0F)));
    CHECK(bounds.x <= 350.5F);
    CHECK(bounds.x >= 348.5F);
    CHECK(bounds.y <= 10.2F);
    CHECK(bounds.y >= 8.5F);
    CHECK(bounds.x + bounds.width == viewport_width);
    CHECK(bounds.y + bounds.height >= 30.4F);
    CHECK(bounds.y + bounds.height <= 32.0F);
}

TEST_CASE("a group that a transform puts between two pixels has whole bounds") {
    const Screen moved(
        R"html(<div style="opacity: 0.5; transform: translate(20.4px, 10.4px); )html"
        R"html(background-color: #ff0000"><div style="background-color: #0000ff"></div></div>)html");
    REQUIRE(moved.ok);
    REQUIRE(moved.list().group_count == 1);
    const rkui_rect& whole = moved.list().groups[0].bounds;
    // The soft edge goes 1 px out of the box on each side.
    CHECK(whole.x == 19.0F);
    CHECK(whole.y == 9.0F);
    CHECK(whole.width == 103.0F);
    CHECK(whole.height == 103.0F);
}

TEST_CASE("a group has the bounds of all its parts") {
    // The second part goes out of the first one.
    const Screen wider(R"html(<div style="opacity: 0.5; background-color: #ff0000">)html"
                       R"html(<div style="background-color: #0000ff; left: 60px; top: 50px">)html"
                       R"html(</div></div>)html");
    REQUIRE(wider.ok);
    REQUIRE(wider.list().group_count == 1);
    CHECK(wider.list().groups[0].bounds.width == 160.0F);
    CHECK(wider.list().groups[0].bounds.height == 150.0F);
}

TEST_CASE("the command of a group has the rectangle and the opacity of its picture") {
    const Screen screen(overlap_panel);
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    REQUIRE(list.group_count == 1);
    const rkui_rect& bounds = list.groups[0].bounds;
    const rkui_draw_command& command = list.commands[list.groups[0].command];
    CHECK(command.material == RKUI_MATERIAL_GROUP);
    CHECK(command.texture == 1);
    CHECK(command.use_scissor == 0);
    CHECK(command.index_count == 6);
    const rkui_material_data& data = list.material_data[list.groups[0].command];
    CHECK(data.geometry[0] == bounds.x);
    CHECK(data.geometry[1] == bounds.y);
    CHECK(data.geometry[2] == bounds.width);
    CHECK(data.geometry[3] == bounds.height);
    const rkui_vertex& corner =
        list.vertices[command.vertex_offset + index_at(list, command.index_offset + 2)];
    CHECK(corner.x == bounds.x + bounds.width);
    CHECK(corner.y == bounds.y + bounds.height);
    CHECK(corner.color[0] == 255);
    CHECK(corner.color[3] == 128);
}

TEST_CASE("a clip makes the picture of a group smaller") {
    const Screen screen(R"html(<div style="overflow: hidden; width: 50px; height: 40px">)html" +
                        std::string(overlap_panel) + "</div>");
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    REQUIRE(list.group_count == 1);
    CHECK(list.groups[0].bounds.width == 50.0F);
    CHECK(list.groups[0].bounds.height == 40.0F);
    CHECK(near(screen.color(10.0F, 30.0F), {0, 128, 0}));
    CHECK(near(screen.color(10.0F, 50.0F), {0, 0, 0}));
}

TEST_CASE("a border over a background makes a group") {
    const Screen screen(R"html(<div style="opacity: 0.5; border: 4px solid #ffffff; )html"
                        R"html(border-radius: 8px; background-color: #ff0000"></div>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
}

TEST_CASE("a group in a group draws first and fades two times") {
    const Screen screen(
        R"html(<div style="opacity: 0.5; background-color: #ff0000">)html"
        R"html(<div style="opacity: 0.5; background-color: #0000ff; width: 60px">)html"
        R"html(<div style="background-color: #00ff00; width: 30px"></div></div></div>)html"
        R"html(<div style="background-color: #ffffff; left: 200px"></div>)html");
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    REQUIRE(list.group_count == 2);
    // The inner group is in the content of the outer one.
    const rkui_draw_group& inner = list.groups[0];
    const rkui_draw_group& outer = list.groups[1];
    CHECK(inner.command > outer.command);
    CHECK(inner.command + inner.command_count == outer.command + outer.command_count);
    CHECK(list.commands[inner.command].texture == 1);
    CHECK(list.commands[outer.command].texture == 2);
    // Half of (half green over red).
    CHECK(near(screen.color(10.0F, 50.0F), {64, 64, 0}));
    CHECK(near(screen.color(45.0F, 50.0F), {64, 0, 64}));
    CHECK(near(screen.color(80.0F, 50.0F), {128, 0, 0}));
    CHECK(near(screen.color(250.0F, 50.0F), {255, 255, 255}));
}

TEST_CASE("groups and joined commands draw the same with 4-byte indices") {
    // A faded box that joins the command before it, and a group in a group.
    const std::string html =
        R"html(<div style="background-color: #00ff00; left: 300px"></div>)html"
        R"html(<div style="opacity: 0.5; background-color: #ff0000; left: 200px"></div>)html"
        R"html(<div style="opacity: 0.5; background-color: #ff0000">)html" +
        std::string(overlap_panel) + "</div>";
    const Screen screen(html, large_limit, 1.0F, true, 4);
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    CHECK(list.index_size == 4);
    CHECK(list.group_count == 2);
    // The two boxes at the start share the first command.
    CHECK(list.commands[0].index_count == 12);
    CHECK(near(screen.color(350.0F, 50.0F), {0, 255, 0}));
    CHECK(near(screen.color(250.0F, 50.0F), {128, 0, 0}));
    CHECK(near(screen.color(10.0F, 50.0F), {64, 64, 0}));
    CHECK(near(screen.color(45.0F, 50.0F), {64, 0, 64}));
}

TEST_CASE("an element with only a group in it fades the picture of that group") {
    const Screen screen(
        R"html(<div style="opacity: 0.5">)html" + std::string(overlap_panel) +
        R"html(</div><div style="background-color: #00ff00; left: 200px"></div>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
    // The next box is not in the picture.
    CHECK(near(screen.color(250.0F, 50.0F), {0, 255, 0}));
    CHECK(near(screen.color(10.0F, 50.0F), {0, 64, 0}));
    CHECK(near(screen.color(80.0F, 50.0F), {64, 0, 0}));
}

TEST_CASE("a group that does not fit in the memory limit fades part by part, with one warning") {
    // A picture of 100 x 100 px counts as 128 x 128 px.
    constexpr std::size_t one_picture = std::size_t{128} * 128 * 4;
    const std::string two = std::string(overlap_panel) + R"html(<div style="left: 200px">)html" +
                            std::string(overlap_panel) + "</div>" +
                            R"html(<div style="top: 150px">)html" + std::string(overlap_panel) +
                            "</div>";
    const Screen screen(two, one_picture);
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
    CHECK(near(screen.color(10.0F, 50.0F), {0, 128, 0}));
    CHECK(near(screen.color(210.0F, 50.0F), {32, 128, 64}));
    CHECK(near(screen.color(10.0F, 200.0F), {32, 128, 64}));
    CHECK(screen.host.diagnostics.text() ==
          "warning :0:0 the opacity groups need more memory than group_memory_limit: some "
          "elements fade part by part\n");

    const Screen small(overlap_panel, one_picture - 1);
    REQUIRE(small.ok);
    CHECK(small.list().group_count == 0);
    // A size that is a multiple of 64 already is not rounded up.
    const Screen exact(R"html(<div style="opacity: 0.5; width: 128px; height: 64px; )html"
                       R"html(background-color: #ff0000">Text</div>)html",
                       std::size_t{128} * 64 * 4);
    REQUIRE(exact.ok);
    CHECK(exact.list().group_count == 1);
    const Screen all(two, one_picture * 3);
    REQUIRE(all.ok);
    CHECK(all.list().group_count == 3);
    CHECK(all.host.diagnostics.text().empty());
}

TEST_CASE("a group in an element that does not fit keeps its picture") {
    // The outer element needs 400 x 300 px, the inner one 100 x 100 px.
    const Screen screen(
        R"html(<div style="opacity: 0.5; width: 400px; height: 300px; background-color: #ffffff">)html" +
            std::string(overlap_panel) + "</div>",
        std::size_t{128} * 128 * 4);
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
    // The picture has a quarter of green, over the half white with the rest.
    CHECK(near(screen.color(10.0F, 50.0F), {96, 159, 96}));
    CHECK(near(screen.color(300.0F, 200.0F), {128, 128, 128}));
}

TEST_CASE("the parts of a faded inline element do not show through each other") {
    const Screen screen(R"html(<p style="margin: 0">A <span style="opacity: 0.5; )html"
                        R"html(background-color: #ff0000">Text</span> B</p>)html");
    REQUIRE(screen.ok);
    const rkui_draw_list list = screen.list();
    REQUIRE(list.group_count == 1);
    // The background and the glyphs, and then the text after the element.
    CHECK(list.groups[0].command_count == 2);
    CHECK(list.command_count == list.groups[0].command + 4);
    CHECK(list.commands[list.command_count - 1].material == list.commands[0].material);
}

TEST_CASE("a flex item with text over its background fades as one picture") {
    const Screen screen(R"html(<div style="display: flex"><span style="opacity: 0.5; )html"
                        R"html(background-color: #ff0000">Text</span></div>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
}

TEST_CASE("a text over a box after another text makes a group") {
    const Screen screen(
        R"html(<div style="opacity: 0.5">A<div style="background-color: #ff0000; left: 200px">)html"
        R"html(B</div></div>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
}

TEST_CASE("an element with many parts gets a group") {
    std::string html = R"html(<div style="opacity: 0.5">)html";
    for (int index = 0; index < 17; ++index) {
        html += R"html(<div style="background-color: #ff0000; width: 5px; left: )html" +
                std::to_string(index * 10) + R"html(px"></div>)html";
        if (index == 15) {
            const Screen screen(html + "</div>");
            REQUIRE(screen.ok);
            CHECK(screen.list().group_count == 0);
        }
    }
    const Screen screen(html + "</div>");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
}

TEST_CASE("groups make no allocations when the screen does not change, or when a fade runs") {
    const Screen screen(
        R"html(<div style="background-color: #ff0000; )html"
        R"html(animation: fade 1s linear infinite">Text)html"
        R"html(<div style="background-color: #0000ff; width: 60px"></div></div>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
    REQUIRE(rkui_update(screen.context.get(), 0.1F) == RKUI_OK);
    const std::size_t before = screen.host.allocator.total_allocations();
    for (int frame = 0; frame < 20; ++frame) {
        REQUIRE(rkui_update(screen.context.get(), 0.016F) == RKUI_OK);
        const rkui_draw_list list = screen.list();
        CHECK(list.changed == 1);
        CHECK(list.group_count == 1);
    }
    REQUIRE(rkui_update(screen.context.get(), 0.0F) == RKUI_OK);
    CHECK(screen.list().changed == 0);
    CHECK(screen.list().group_count == 1);
    CHECK(screen.host.allocator.total_allocations() == before);
}

TEST_CASE("each failed allocation of a frame with groups gives an error, and the next frame is "
          "complete") {
    const std::string html =
        std::string(overlap_panel) +
        R"html(<p>A <span style="opacity: 0.5; background-color: #ff0000">)html"
        "Text</span></p>";
    const Screen expected(html);
    REQUIRE(expected.ok);
    const std::string text = all_but_changed(expected.list());
    bool complete = false;
    for (std::size_t count = 0; !complete && count < 1000; ++count) {
        Screen screen(html, large_limit, 1.0F, false);
        REQUIRE(screen.ok);
        screen.host.allocator.fail_after(count);
        const rkui_result result = rkui_update(screen.context.get(), 0.0F);
        complete = result == RKUI_OK;
        CHECK((complete || result == RKUI_ERROR_OUT_OF_MEMORY));
        CHECK((complete || screen.list().group_count == 0));
        screen.host.allocator.fail_after(1000000);
        REQUIRE(rkui_update(screen.context.get(), 0.0F) == RKUI_OK);
        CHECK(all_but_changed(screen.list()) == text);
    }
    CHECK(complete);
}

TEST_CASE("an inline block in a faded inline element fades") {
    // With and without groups.
    for (const std::size_t limit : {std::size_t{0}, large_limit}) {
        const Screen screen(
            R"html(<p style="margin: 0"><span style="opacity: 0.5"><span style=")html"
            R"html(display: inline-block; width: 50px; height: 40px; )html"
            R"html(background-color: #ff0000"></span></span></p>)html",
            limit);
        REQUIRE(screen.ok);
        CHECK(near(screen.color(20.0F, 20.0F), {128, 0, 0}));
    }
}

TEST_CASE("an inline element in a faded inline element does not end its group") {
    const Screen screen(
        R"html(<p style="margin: 0; font-size: 40px"><span style="opacity: 0.5; )html"
        R"html(background-color: #ff0000">a<span>b</span><span style=")html"
        R"html(background-color: #0000ff">wwww</span></span></p>)html");
    REQUIRE(screen.ok);
    CHECK(screen.list().group_count == 1);
    CHECK(screen.list().groups[0].command_count + 1 == screen.list().command_count);
}

TEST_CASE("faded inline elements in each other, deeper than the layout goes, end their groups") {
    std::string html = "<p>";
    for (int depth = 0; depth < 300; ++depth) {
        html += R"html(<span style="opacity: 0.99; background-color: #ff0000">a )html";
    }
    for (int depth = 0; depth < 300; ++depth) {
        html += "</span>";
    }
    const Screen screen(html + "</p>" + R"html(<div style="background-color: #00ff00"></div>)html",
                        large_limit * 16);
    REQUIRE(screen.ok);
    // The box after the text is in no group.
    CHECK(near(screen.color(50.0F, 90.0F), {0, 255, 0}));
    // The elements that the layout keeps end their groups, too.
    CHECK(screen.list().group_count > 250);
    for (const rkui_draw_group& group :
         std::span(screen.list().groups, screen.list().group_count)) {
        CHECK(group.command + group.command_count < screen.list().command_count);
    }
}
