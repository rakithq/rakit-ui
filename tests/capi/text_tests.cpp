// Tests of text through the C API: fonts, inline layout and glyphs.
#include "browser_boxes.hpp"
#include "draw_list_image.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

rkui_result load(rkui_context* context, std::string_view path, rkui_document* out_document) {
    return rkui_document_load(context, path.data(), path.size(), out_document);
}

// Adds the Noto Sans fonts of the browser fixtures to the files of a host.
void add_fonts(TestHost& host) {
    for (const char* name : {
             "NotoSans-Regular.ttf",
             "NotoSans-Bold.ttf",
             "NotoSans-Italic.ttf",
             "Letters-Italic.ttf",
         }) {
        host.files.add(std::string("fonts/") + name,
                       read_browser_file(std::string("fonts/") + name));
    }
}

constexpr std::string_view noto_face =
    "@font-face { font-family: Noto Sans; src: url(fonts/NotoSans-Regular.ttf) }\n";

} // namespace

TEST_CASE("a document loads the font of each @font-face rule through the file interface") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font-family: Noto Sans }");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 0;

        CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
        CHECK(host.diagnostics.text().empty());
        CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 1);
        CHECK(host.files.live_files() == 0);
        const std::size_t with_font = host.allocator.live_allocations(RKUI_MEMORY_TAG_TEXT);
        CHECK(with_font > 0);

        CHECK(rkui_document_unload(context.get(), document) == RKUI_OK);
        // The last document that uses a font releases it. The text engine
        // stays with the context.
        CHECK(host.allocator.live_allocations(RKUI_MEMORY_TAG_TEXT) < with_font);
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(host.files.errors() == 0);
}

TEST_CASE("two documents with the same font file share one copy of it") {
    TestHost host;
    add_fonts(host);
    host.files.add("a.html", R"(<link rel="stylesheet" href="ui/a.css">)");
    host.files.add("b.html", R"(<link rel="stylesheet" href="b.css">)");
    // The url is relative to the CSS file.
    host.files.add("ui/a.css",
                   "@font-face { font-family: A; src: url(../fonts/NotoSans-Regular.ttf) }");
    host.files.add("b.css", "@font-face { font-family: B; src: url(fonts/NotoSans-Regular.ttf) }");
    host.files.add("ui/../fonts/NotoSans-Regular.ttf",
                   read_browser_file("fonts/NotoSans-Regular.ttf"));
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document first = 0;
    rkui_document second = 0;
    rkui_document third = 0;

    CHECK(load(context.get(), "b.html", &first) == RKUI_OK);
    CHECK(load(context.get(), "b.html", &second) == RKUI_OK);
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 1);
    CHECK(rkui_document_unload(context.get(), first) == RKUI_OK);
    CHECK(rkui_document_unload(context.get(), second) == RKUI_OK);
    // With no user, the font goes, so a new load reads the file again.
    CHECK(load(context.get(), "b.html", &third) == RKUI_OK);
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 2);
    rkui_document other = 0;
    CHECK(load(context.get(), "a.html", &other) == RKUI_OK);
    CHECK(host.files.loads("ui/../fonts/NotoSans-Regular.ttf") == 1);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("a face uses its first source that loads, with a warning for each source before it") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css",
                   "@font-face { font-family: A;\n"
                   "  src: url(a.woff2) format('woff2'), url(missing.ttf), url(menu.html),\n"
                   "       url(/fonts/a.ttf), url(fonts/NotoSans-Bold.ttf) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:2:38 the file interface could not give the font 'missing.ttf'\n"
          "warning menu.css:2:56 the file is not a TTF or OTF font that the library can use: "
          "'menu.html'\n"
          "warning menu.css:3:8 the font '/fonts/a.ttf' is not loaded: use a path relative to "
          "the CSS file\n");
    CHECK(host.files.live_files() == 0);
}

TEST_CASE("a face with no source that loads stops the document load with an error") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css", "@font-face { font-family: A; src: url(missing.ttf) }\n"
                               "@font-face { font-family: B; src: url(b.woff2) format(woff2) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_FILE_READ);
    CHECK(document == 0);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1:35 the file interface could not give the font 'missing.ttf'\n"
          "error menu.css:1:1 no source of the @font-face rule loads\n"
          "error menu.css:2:1 the @font-face rule has no source that the library can use: give "
          "a TTF or OTF file with url()\n");
    CHECK(host.files.live_files() == 0);
}

TEST_CASE("a document uses its first 1024 @font-face rules, with a warning") {
    TestHost host;
    add_fonts(host);
    std::string css;
    for (int rule = 0; rule < 1026; ++rule) {
        css += "@font-face { font-family: F" + std::to_string(rule) +
               "; src: url(fonts/NotoSans-Regular.ttf) }\n";
    }
    css += "p { font-family: F1025 }";
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
    host.files.add("menu.css", css);
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1025:1 the document has more than 1024 @font-face rules: the library "
          "uses only the first ones\n"
          "warning menu.html:1:43 no @font-face rule matches the font-family 'F1025': the text "
          "uses the font of the first @font-face rule\n");
    CHECK(host.files.loads("fonts/NotoSans-Regular.ttf") == 1);
}

TEST_CASE("a face whose only source is not a font gives a parse error") {
    TestHost host;
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css">)");
    host.files.add("menu.css", "@font-face { font-family: A; src: url(menu.css) }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 7;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_ERROR_PARSE);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:1:35 the file is not a TTF or OTF font that the library can use: "
          "'menu.css'\n"
          "error menu.css:1:1 no source of the @font-face rule loads\n");
}

TEST_CASE("a document with fonts reports out of memory, and keeps no memory, at each allocation") {
    bool loaded = false;
    for (std::size_t allowed = 0; !loaded && allowed < 2000; ++allowed) {
        TestHost host;
        add_fonts(host);
        host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
        host.files.add("menu.css", std::string(noto_face));
        {
            const TestContext context(host);
            REQUIRE(context.ok());
            host.allocator.fail_after(allowed);
            rkui_document document = 0;
            const rkui_result result = load(context.get(), "menu.html", &document);
            loaded = result == RKUI_OK;
            CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
            host.allocator.fail_after(SIZE_MAX);
        }
        CHECK(host.allocator.live_allocations() == 0);
        CHECK(host.allocator.errors() == 0);
        CHECK(host.files.live_files() == 0);
    }
    CHECK(loaded);
}

TEST_CASE("text with no font gives one warning and has no size") {
    TestHost host;
    host.files.add("menu.html", R"(<div id="a">Play</div><div id="b">Quit</div>)");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:13 the text has no font: add an @font-face rule for its "
          "font-family; the text is not drawn\n");
    CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
    for (const char* name : {"a", "b"}) {
        rkui_element element = 0;
        REQUIRE(rkui_document_find_element_by_id(context.get(), document, name, 1, &element) ==
                RKUI_OK);
        rkui_element_layout layout{};
        layout.struct_size = sizeof(layout);
        REQUIRE(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
        CHECK(layout.has_box == 1);
        CHECK(layout.border_box.height == 0.0F);
    }
}

TEST_CASE("text with a family that has no face uses the first face, with one warning") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p><p>Quit</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font-family: Missing, serif }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.html:1:43 no @font-face rule matches the font-family 'Missing, serif': "
          "the text uses the font of the first @font-face rule\n");
}

TEST_CASE("a generic family matches no face, also a face with the same name in quotes") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
    host.files.add("menu.css",
                   std::string(noto_face) +
                       "@font-face { font-family: 'serif'; src: url(fonts/NotoSans-Bold.ttf) }\n"
                       "@font-face { font-family: monospace; src: url(fonts/NotoSans-Bold.ttf) }\n"
                       "p { font-family: serif }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;

    CHECK(load(context.get(), "menu.html", &document) == RKUI_OK);
    CHECK(host.diagnostics.text() ==
          "warning menu.css:3:27 the value 'monospace' of the @font-face descriptor "
          "'font-family' is not valid\n"
          "warning menu.css:3:1 the @font-face rule has no font-family: it has no effect\n"
          "warning menu.html:1:43 no @font-face rule matches the font-family 'serif': the text "
          "uses the font of the first @font-face rule\n");
}

TEST_CASE("white space between blocks makes no line and no height") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html",
                   "<link rel=\"stylesheet\" href=\"menu.css\">"
                   "<div id=\"a\">\n  <div id=\"b\"></div>\n  <div id=\"c\"></div>\n</div>");
    host.files.add("menu.css", std::string(noto_face) + "div { font-family: Noto Sans }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    REQUIRE(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    rkui_element element = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "a", 1, &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    REQUIRE(rkui_element_get_layout(context.get(), element, &layout) == RKUI_OK);
    CHECK(layout.border_box.height == 0.0F);
}

namespace {

// A host and a context with the Noto Sans fonts, a viewport of 400 x 300
// px and one loaded document of `html` with the style sheet `css`.
struct TextScreen {
    TextScreen(std::string_view html, std::string_view css) : context(prepare(host, html, css)) {
        REQUIRE(context.ok());
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        viewport.width = 400.0F;
        viewport.height = 300.0F;
        REQUIRE(rkui_set_viewport(context.get(), &viewport) == RKUI_OK);
        loaded = load(context.get(), "menu.html", &document);
    }

    static TestHost& prepare(TestHost& host, std::string_view html, std::string_view css) {
        add_fonts(host);
        host.files.add("menu.html", std::string(R"(<link rel="stylesheet" href="menu.css">)") +
                                        std::string(html));
        host.files.add("menu.css", std::string(noto_face) +
                                       "body { margin: 0; font: 16px Noto Sans }\n" +
                                       std::string(css));
        return host;
    }

    // Runs an update and gives the draw list.
    [[nodiscard]] rkui_draw_list draw() const {
        CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
        rkui_draw_list list{};
        list.struct_size = sizeof(list);
        CHECK(rkui_render(context.get(), &list) == RKUI_OK);
        return list;
    }

    TestHost host;
    TestContext context;
    rkui_document document = 0;
    rkui_result loaded = RKUI_ERROR_INVALID_ARGUMENT;
};

// The quads of the commands with `material`.
std::size_t quads_of(const rkui_draw_list& list, rkui_material material) {
    std::size_t count = 0;
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        if (list.commands[index].material == material) {
            count += list.commands[index].index_count / 6;
        }
    }
    return count;
}

// The first vertex of quad `quad` of the commands with `material`.
const rkui_vertex* quad_vertex(const rkui_draw_list& list, rkui_material material,
                               std::size_t quad) {
    for (std::uint32_t index = 0; index < list.command_count; ++index) {
        const rkui_draw_command& command = list.commands[index];
        if (command.material != material) {
            continue;
        }
        const std::size_t count = command.index_count / 6;
        if (quad < count) {
            const auto* indices = static_cast<const std::uint16_t*>(list.indices);
            return &list.vertices[command.vertex_offset +
                                  indices[command.index_offset + (quad * 6)]];
        }
        quad -= count;
    }
    return nullptr;
}

// The texture coordinates of the first vertex of each glyph quad: they
// name the glyph images that the draw list shows.
std::vector<float> glyph_places(rkui_context* context) {
    rkui_draw_list list{};
    list.struct_size = sizeof(rkui_draw_list);
    std::vector<float> places;
    if (rkui_update(context, 0.0F) != RKUI_OK || rkui_render(context, &list) != RKUI_OK) {
        return places;
    }
    for (std::size_t quad = 0; quad < quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE); ++quad) {
        const rkui_vertex* vertex = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, quad);
        places.push_back(vertex->u);
        places.push_back(vertex->v);
    }
    return places;
}

} // namespace

TEST_CASE("text gives glyph commands with the atlas texture of the texture interface") {
    const TextScreen screen("<p style=\"color: #ff8000\">Play</p>", "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    // One quad for each of the 4 glyphs, in one command.
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 4);
    REQUIRE(list.command_count == 1);
    const rkui_draw_command& command = list.commands[0];
    CHECK(command.material == RKUI_MATERIAL_GLYPH_COVERAGE);
    CHECK(screen.host.textures.textures().size() == 1);
    CHECK(screen.host.textures.textures().count(command.texture) == 1);
    CHECK(screen.host.textures.created() == 1);
    // One upload for each glyph image.
    CHECK(screen.host.textures.updates() == 4);
    CHECK(screen.host.textures.errors() == 0);
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    REQUIRE(first != nullptr);
    CHECK(first->color[0] == 255);
    CHECK(first->color[1] == 128);
    CHECK(first->color[2] == 0);
    CHECK(first->color[3] == 255);
    // The texture coordinates point into the page.
    CHECK(first->u >= 0.0F);
    CHECK(first->u <= 1.0F);
    // The quad of 'P' is on the first line: its top is above the baseline
    // at 17 px.
    CHECK(first->y < 17.0F);
    CHECK(first->y > 0.0F);
}

TEST_CASE("the same glyph again uses its place in the atlas") {
    const TextScreen screen("<p>aaaa</p><p>a</p>", "");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 5);
    CHECK(screen.host.textures.updates() == 1);
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    const rkui_vertex* fifth = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 4);
    REQUIRE(first != nullptr);
    REQUIRE(fifth != nullptr);
    CHECK(first->u == fifth->u);
    CHECK(first->v == fifth->v);
}

TEST_CASE("spaces give no glyph quads, and the background comes before the text") {
    const TextScreen screen("<div style=\"background-color: navy\">A b</div>", "");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    REQUIRE(list.command_count == 2);
    CHECK(list.commands[0].material == RKUI_MATERIAL_SOLID);
    CHECK(list.commands[1].material == RKUI_MATERIAL_GLYPH_COVERAGE);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 2);
}

TEST_CASE("a text shadow draws the glyphs again under the text, with its offset and color") {
    const TextScreen screen("<p style=\"text-shadow: 2px 3px red, 1px 1px blue\">A</p>",
                            "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    REQUIRE(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 3);
    const rkui_vertex* blue = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    const rkui_vertex* red = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 1);
    const rkui_vertex* text = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 2);
    REQUIRE(text != nullptr);
    // The last shadow is drawn first.
    CHECK(blue->color[2] == 255);
    CHECK(red->color[0] == 255);
    CHECK(text->color[0] == 0);
    CHECK(red->x - text->x == 2.0F);
    CHECK(red->y - text->y == 3.0F);
}

namespace {

// True when the first `count` glyph quads start left of `limit`.
bool quads_start_before(const rkui_draw_list& list, std::size_t count, float limit) {
    for (std::size_t quad = 0; quad < count; ++quad) {
        const rkui_vertex* vertex = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, quad);
        if (vertex == nullptr || vertex->x >= limit) {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("text-overflow ellipsis cuts a line that overflows and draws an ellipsis") {
    // The second div holds only an ellipsis character, to compare its quad.
    const TextScreen screen("<div class=\"cut\">Settings and options</div>"
                            "<div>\xE2\x80\xA6</div>",
                            ".cut { width: 60px; white-space: nowrap; overflow: hidden; "
                            "text-overflow: ellipsis }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    const std::size_t quads = quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE);
    // Fewer glyphs than the 18 letters, then the ellipsis of the cut line,
    // then the ellipsis of the second div.
    REQUIRE(quads > 2);
    CHECK(quads < 18 + 1);
    CHECK(quads_start_before(list, quads - 1, 60.0F));
    const rkui_vertex* last_letter = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, quads - 3);
    const rkui_vertex* ellipsis = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, quads - 2);
    const rkui_vertex* alone = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, quads - 1);
    REQUIRE((last_letter != nullptr && ellipsis != nullptr && alone != nullptr));
    CHECK(ellipsis->x > last_letter->x);
    CHECK(ellipsis->y == alone->y - 22.0F);
}

namespace {

// The rectangle of quad `quad` of the commands with `material`: the corner
// with the smallest x and y, and the opposite corner.
struct QuadBox {
    float left;
    float top;
    float right;
    float bottom;
    float u0;
    float u1;
};

QuadBox quad_box(const rkui_draw_list& list, rkui_material material, std::size_t quad) {
    const rkui_vertex* first = quad_vertex(list, material, quad);
    CHECK(first != nullptr);
    if (first == nullptr) {
        return {};
    }
    QuadBox box{
        .left = first->x,
        .top = first->y,
        .right = first->x,
        .bottom = first->y,
        .u0 = first->u,
        .u1 = first->u,
    };
    for (std::size_t corner = 1; corner < 4; ++corner) {
        const rkui_vertex& vertex = first[corner];
        if (vertex.x < box.left) {
            box.left = vertex.x;
            box.u0 = vertex.u;
        }
        if (vertex.x > box.right) {
            box.right = vertex.x;
            box.u1 = vertex.u;
        }
        box.top = std::min(box.top, vertex.y);
        box.bottom = std::max(box.bottom, vertex.y);
    }
    return box;
}

bool whole(float value) {
    return value == std::floor(value);
}

// Sets the viewport of a screen with a pixel ratio and a bitmap text limit.
rkui_result set_glyph_viewport(const TextScreen& screen, float pixel_ratio, float limit) {
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    viewport.pixel_ratio = pixel_ratio;
    viewport.bitmap_text_limit = limit;
    return rkui_set_viewport(screen.context.get(), &viewport);
}

} // namespace

TEST_CASE("small text gives coverage glyphs on whole px, at the size of the font") {
    const TextScreen screen("<p>Play</p>", "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 0);
    REQUIRE(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 4);
    REQUIRE(list.command_count == 1);
    CHECK(list.commands[0].texture != 0);
    for (std::size_t quad = 0; quad < 4; ++quad) {
        const QuadBox box = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, quad);
        CHECK(whole(box.left));
        CHECK(whole(box.top));
        CHECK(whole(box.right));
        CHECK(whole(box.bottom));
        // One px of the image for each px of the screen.
        const float page = 1024.0F;
        CHECK(std::fabs(((box.u1 - box.u0) * page) - (box.right - box.left)) < 0.01F);
    }
    // "P" is about 0.71 em high: 11 or 12 px at 16 px.
    const QuadBox letter = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    CHECK(letter.bottom - letter.top >= 11.0F);
    CHECK(letter.bottom - letter.top <= 13.0F);
}

TEST_CASE("text up to 32 px gives coverage glyphs, and larger text gives SDF glyphs") {
    const TextScreen screen(
        R"(<p class="limit">A</p><p class="large">A</p>)",
        "p { margin: 0 } .limit { font-size: 32px } .large { font-size: 33px }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 1);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 1);
}

TEST_CASE("the bitmap text limit of the viewport sets which text gets coverage glyphs") {
    const TextScreen screen(
        R"(<p class="small">A</p><p class="medium">A</p>)",
        "p { margin: 0 } .small { font-size: 16px } .medium { font-size: 24px }");
    REQUIRE(screen.loaded == RKUI_OK);
    CHECK(quads_of(screen.draw(), RKUI_MATERIAL_GLYPH_COVERAGE) == 2);

    REQUIRE(set_glyph_viewport(screen, 1.0F, 20.0F) == RKUI_OK);
    rkui_draw_list list = screen.draw();
    // A change of the limit alone makes a new draw list.
    CHECK(list.changed == 1);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 1);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 1);

    // Below 0: no coverage glyphs, for a host that scales the draw list.
    REQUIRE(set_glyph_viewport(screen, 1.0F, -1.0F) == RKUI_OK);
    list = screen.draw();
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 0);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 2);

    // 0 is the default limit of 32 px.
    REQUIRE(set_glyph_viewport(screen, 1.0F, 0.0F) == RKUI_OK);
    CHECK(quads_of(screen.draw(), RKUI_MATERIAL_GLYPH_COVERAGE) == 2);
}

TEST_CASE("a host with the first rkui_viewport gets the default bitmap text limit") {
    const TextScreen screen(
        R"(<p class="small">A</p><p class="large">A</p>)",
        "p { margin: 0 } .small { font-size: 32px } .large { font-size: 33px }");
    REQUIRE(screen.loaded == RKUI_OK);
    REQUIRE(set_glyph_viewport(screen, 1.0F, 1.0F) == RKUI_OK);
    CHECK(quads_of(screen.draw(), RKUI_MATERIAL_GLYPH) == 2);
    // The struct of an old header ends before bitmap_text_limit, so the
    // library does not read the field: here it has a value that it must
    // not use.
    rkui_viewport viewport{};
    viewport.struct_size = offsetof(rkui_viewport, bitmap_text_limit);
    viewport.width = 400.0F;
    viewport.height = 300.0F;
    viewport.bitmap_text_limit = -1.0F;
    REQUIRE(rkui_set_viewport(screen.context.get(), &viewport) == RKUI_OK);
    const rkui_draw_list list = screen.draw();
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 1);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 1);
}

TEST_CASE("a bitmap text limit above 256 acts as 256") {
    const TextScreen screen(
        R"(<p class="small">A</p><p class="large">A</p>)",
        "p { margin: 0 } .small { font-size: 256px } .large { font-size: 257px }");
    REQUIRE(screen.loaded == RKUI_OK);
    REQUIRE(set_glyph_viewport(screen, 1.0F, 1000.0F) == RKUI_OK);
    const rkui_draw_list list = screen.draw();
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 1);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 1);
}

TEST_CASE("a bitmap text limit that is not finite is an invalid argument") {
    const TextScreen screen("<p>A</p>", "");
    REQUIRE(screen.loaded == RKUI_OK);
    CHECK(set_glyph_viewport(screen, 1.0F, std::numeric_limits<float>::quiet_NaN()) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(set_glyph_viewport(screen, 1.0F, std::numeric_limits<float>::infinity()) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("the pixel ratio gives coverage glyphs at the size of device px") {
    const TextScreen screen("<p>A</p>", "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const QuadBox normal = quad_box(screen.draw(), RKUI_MATERIAL_GLYPH_COVERAGE, 0);

    // 16 px text at 2 device px for each CSS px is 32 device px: still
    // under the limit, with twice the px in the image.
    REQUIRE(set_glyph_viewport(screen, 2.0F, 0.0F) == RKUI_OK);
    const rkui_draw_list list = screen.draw();
    REQUIRE(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 1);
    const QuadBox sharp = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    const float page = 1024.0F;
    const float image_width = (sharp.u1 - sharp.u0) * page;
    CHECK(std::fabs(image_width - (2.0F * (sharp.right - sharp.left))) < 0.01F);
    CHECK(image_width > (normal.u1 - normal.u0) * page * 1.5F);
    // The corners are on whole device px: halves of CSS px.
    CHECK(whole(sharp.left * 2.0F));
    CHECK(whole(sharp.top * 2.0F));

    // At 3 device px for each CSS px, the 48 device px text gets SDF glyphs.
    REQUIRE(set_glyph_viewport(screen, 3.0F, 0.0F) == RKUI_OK);
    CHECK(quads_of(screen.draw(), RKUI_MATERIAL_GLYPH) == 1);
}

TEST_CASE("glyphs stay at their line with a very large or very small pixel ratio") {
    const TextScreen screen("<p>Ab</p><p class=\"large\">Ab</p>",
                            "p { margin: 0 } .large { font-size: 48px }");
    REQUIRE(screen.loaded == RKUI_OK);
    for (const float ratio : {3.0e38F, 1.0e-30F}) {
        REQUIRE(set_glyph_viewport(screen, ratio, 0.0F) == RKUI_OK);
        const rkui_draw_list list = screen.draw();
        REQUIRE(list.vertex_count > 0);
        // The first line is from y = 0 to 22 and the second from 22 to 87.
        for (std::uint32_t index = 0; index < list.vertex_count; ++index) {
            const rkui_vertex& vertex = list.vertices[index];
            CHECK(std::isfinite(vertex.x));
            CHECK(vertex.y >= -10.0F);
            CHECK(vertex.y <= 100.0F);
        }
    }
}

TEST_CASE("a line a part of a px lower draws its glyphs at the same whole px") {
    const TextScreen screen("<p>A</p><p class=\"low\">A</p><p class=\"large\">A</p>"
                            "<p class=\"large low\">A</p>",
                            "p { margin: 0; height: 60px; box-sizing: border-box }"
                            " .low { padding-top: 0.3px }"
                            " .large { font-size: 48px }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    const QuadBox small = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    const QuadBox small_low = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 1);
    CHECK(small_low.top - small.top == 60.0F);
    const QuadBox large = quad_box(list, RKUI_MATERIAL_GLYPH, 0);
    const QuadBox large_low = quad_box(list, RKUI_MATERIAL_GLYPH, 1);
    // The SDF quad has a top that is not whole: allow for float rounding.
    CHECK(std::fabs(large_low.top - large.top - 60.0F) < 0.001F);
}

TEST_CASE("a coverage glyph a quarter px right uses another image at the same whole px") {
    const TextScreen screen("<p>A</p><p class=\"right\">A</p>",
                            "p { margin: 0 } .right { padding-left: 0.25px }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    const QuadBox plain = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    const QuadBox moved = quad_box(list, RKUI_MATERIAL_GLYPH_COVERAGE, 1);
    CHECK(moved.u0 != plain.u0);
    CHECK(moved.left - plain.left <= 1.0F);
    CHECK(screen.host.textures.updates() == 2);
}

TEST_CASE("text sized in vw keeps the atlas in its budget while the viewport changes") {
    const TextScreen screen("<p>ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz</p>",
                            "p { margin: 0; font-size: 3vw; white-space: nowrap }");
    REQUIRE(screen.loaded == RKUI_OK);
    // 3vw is from 18 to 32 px: each width gives a new size of coverage
    // glyphs.
    std::size_t quads = 0;
    constexpr int widths = 1864;
    for (int step = 0; step <= widths; ++step) {
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(viewport);
        viewport.width = 600.0F + (static_cast<float>(step) * 0.25F);
        viewport.height = 300.0F;
        REQUIRE(rkui_set_viewport(screen.context.get(), &viewport) == RKUI_OK);
        const rkui_draw_list list = screen.draw();
        CHECK(screen.host.textures.textures().size() <= 8);
        quads = quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE);
    }
    // The atlas started again when it was full, but the next update draws
    // all glyphs again.
    CHECK(quads_of(screen.draw(), RKUI_MATERIAL_GLYPH_COVERAGE) == 52);
    CHECK(quads <= 52);
    CHECK(screen.host.textures.errors() == 0);
}

namespace {

// The large letters of the neighbor tests, and the size of the cell of each.
constexpr std::string_view large_letters = "Setings12350";
constexpr std::uint32_t cell_width = 60;
constexpr std::uint32_t cell_height = 80;

// The large letters in their cells. With `small_text`, each one has small
// letters before and after it, and more small text follows. An atlas that puts
// the images in this order has small letters around each large one.
std::string letters_html(bool small_text) {
    const auto small = [](int quarters, std::string_view text) {
        return R"(<p class="small" style="font-size: )" + std::to_string(quarters * 0.25) +
               "px\">" + std::string(text) + "</p>";
    };
    std::string html;
    int quarters = 80;
    for (std::size_t index = 0; index < large_letters.size(); ++index) {
        html += small_text ? small(quarters++, "HE") : "";
        html += R"(<p class="large" style="left: )" + std::to_string(index * cell_width) + "px\">" +
                std::string(large_letters.substr(index, 1)) + "</p>";
    }
    for (int line = 0; small_text && line < 20; ++line) {
        html += small(quarters++, "HMNEFBDILTU");
    }
    return html;
}

// Draws `html` with the style `large` for the large letters.
rakit::test::GrayImage draw_letters(const std::string& html, const std::string& large,
                                    float bitmap_text_limit) {
    const TextScreen screen(html, "@font-face { font-family: Noto Bold;"
                                  " src: url(fonts/NotoSans-Bold.ttf) }"
                                  " p { margin: 0; position: absolute; white-space: nowrap;"
                                  " font-family: Noto Bold }"
                                  " .small { top: 80px; left: 0 }"
                                  " .large { top: 10px; padding-left: 10px; " +
                                      large + " }");
    CHECK(screen.loaded == RKUI_OK);
    constexpr auto columns = static_cast<std::uint32_t>(large_letters.size());
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(viewport);
    viewport.width = static_cast<float>(cell_width * columns);
    viewport.height = static_cast<float>(cell_height);
    viewport.bitmap_text_limit = bitmap_text_limit;
    CHECK(rkui_set_viewport(screen.context.get(), &viewport) == RKUI_OK);
    const rkui_draw_list list = screen.draw();
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) > 0);
    CHECK(screen.host.textures.errors() == 0);
    return rakit::test::draw_image(list, screen.host.textures, cell_width * columns, cell_height);
}

// Draws the large letters with small text on the page, and again without it.
// Gives true when the large letters have the same pixels.
bool small_text_changes_nothing(const std::string& large, float bitmap_text_limit = 0.0F) {
    const rakit::test::GrayImage mixed = draw_letters(letters_html(true), large, bitmap_text_limit);
    const rakit::test::GrayImage plain =
        draw_letters(letters_html(false), large, bitmap_text_limit);
    // The texture coordinates have other values, so the last bit of a pixel
    // can change.
    return rakit::test::largest_difference(mixed, plain, 0, 0, mixed.width, mixed.height) <= 1;
}

// Tries small_text_changes_nothing() at four places in a px, because a dot
// shows only where the center of a pixel is near the edge of an image.
bool small_text_changes_nothing_at_each_place(const std::string& large,
                                              float bitmap_text_limit = 0.0F) {
    bool same = true;
    for (const char* place : {"10px", "10.25px", "10.5px", "10.75px"}) {
        same = small_text_changes_nothing(large + "; padding-left: " + place, bitmap_text_limit) &&
               same;
    }
    return same;
}

} // namespace

TEST_CASE("large text shows no pixels of small text that is next to it in the atlas") {
    // From just above the limit of coverage glyphs.
    CHECK(small_text_changes_nothing_at_each_place("font-size: 33px"));
    CHECK(small_text_changes_nothing_at_each_place("font-size: 36px"));
    CHECK(small_text_changes_nothing_at_each_place("font-size: 39px"));
}

TEST_CASE("text under a scale shows no pixels of small text that is next to it in the atlas") {
    CHECK(small_text_changes_nothing_at_each_place("font-size: 20px; transform: scale(0.8)"));
    // 8 px on the screen.
    CHECK(small_text_changes_nothing_at_each_place("font-size: 16px; transform: scale(0.5)"));
}

TEST_CASE("text with no coverage glyphs shows no pixels of the letters next to it in the atlas") {
    CHECK(small_text_changes_nothing_at_each_place("font-size: 16px", -1.0F));
    CHECK(small_text_changes_nothing_at_each_place("font-size: 8px", -1.0F));
    CHECK(small_text_changes_nothing_at_each_place("font-size: 4px", -1.0F));
    CHECK(
        small_text_changes_nothing_at_each_place("font-size: 16px; transform: scale(0.25)", -1.0F));
}

TEST_CASE("text with no texture interface gets its place but no glyph commands") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p id="p">Play</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font: 16px Noto Sans }");
    rkui_context_desc desc = host.context_desc();
    desc.textures = rkui_texture_interface{};
    rkui_context* context = nullptr;
    REQUIRE(rkui_context_create(&desc, &context) == RKUI_OK);
    rkui_document document = 0;
    CHECK(load(context, "menu.html", &document) == RKUI_OK);
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list list{};
    list.struct_size = sizeof(list);
    CHECK(rkui_render(context, &list) == RKUI_OK);
    CHECK(list.command_count == 0);
    rkui_element element = 0;
    CHECK(rkui_document_find_element_by_id(context, document, "p", 1, &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    CHECK(rkui_element_get_layout(context, element, &layout) == RKUI_OK);
    CHECK(layout.border_box.height == 22.0F);
    CHECK(rkui_context_destroy(context) == RKUI_OK);
    CHECK(host.allocator.live_allocations() == 0);
}

TEST_CASE("a texture that the host cannot make gives no glyph commands and no error") {
    TextScreen screen("<p>Play</p>", "");
    REQUIRE(screen.loaded == RKUI_OK);
    screen.host.textures.fail_create(true);
    const rkui_draw_list list = screen.draw();

    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 0);
    CHECK(screen.host.textures.textures().empty());
}

TEST_CASE("the context destroys the atlas textures with it") {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font: 16px Noto Sans }");
    {
        const TestContext context(host);
        REQUIRE(context.ok());
        rkui_document document = 0;
        REQUIRE(load(context.get(), "menu.html", &document) == RKUI_OK);
        REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
        // The atlas keeps its pages when the last document goes.
        REQUIRE(rkui_document_unload(context.get(), document) == RKUI_OK);
        CHECK(host.textures.textures().size() == 1);
    }
    CHECK(host.textures.textures().empty());
    CHECK(host.textures.destroyed() == host.textures.created());
    CHECK(host.textures.errors() == 0);
}

namespace {

// Runs the first update of a document with text with an allocator that fails
// after `allowed` allocations. Gives true when the update drew all glyphs.
bool update_with_failures(std::size_t allowed) {
    TestHost host;
    add_fonts(host);
    host.files.add("menu.html", R"(<link rel="stylesheet" href="menu.css"><p>Play game</p>)");
    host.files.add("menu.css", std::string(noto_face) + "p { font: 16px Noto Sans }");
    bool drawn = false;
    {
        const TestContext context(host);
        rkui_document document = 0;
        if (!context.ok() || load(context.get(), "menu.html", &document) != RKUI_OK) {
            CHECK(false);
            return true;
        }
        host.allocator.fail_after(allowed);
        const rkui_result result = rkui_update(context.get(), 0.0F);
        CHECK((result == RKUI_OK || result == RKUI_ERROR_OUT_OF_MEMORY));
        host.allocator.fail_after(SIZE_MAX);
        // After a failure, the next update tries again and works.
        if (result != RKUI_OK) {
            CHECK(rkui_update(context.get(), 0.0F) == RKUI_OK);
        }
        rkui_draw_list list{};
        list.struct_size = sizeof(list);
        CHECK(rkui_render(context.get(), &list) == RKUI_OK);
        CHECK(quads_of(list, RKUI_MATERIAL_GLYPH_COVERAGE) == 8);
        drawn = result == RKUI_OK;
    }
    CHECK(host.allocator.live_allocations() == 0);
    CHECK(host.allocator.errors() == 0);
    CHECK(host.textures.textures().empty());
    return drawn;
}

} // namespace

TEST_CASE("an update with text reports out of memory, and keeps no memory, at each allocation") {
    bool drawn = false;
    for (std::size_t allowed = 0; !drawn && allowed < 2000; ++allowed) {
        drawn = update_with_failures(allowed);
    }
    CHECK(drawn);
}

TEST_CASE("text in a flex row is drawn in its anonymous flex item") {
    const TextScreen screen(R"(<body><div class="row">Loose <span>span</span> more</div></body>)",
                            "body { margin: 8px } .row { display: flex }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    // "Loose" starts at the left edge of the row, on its first line. The
    // quad of a glyph can start a little to the left of its origin.
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 0);
    REQUIRE(first != nullptr);
    CHECK(first->x >= 6.0F);
    CHECK(first->x < 12.0F);
    CHECK(first->y > 8.0F);
    CHECK(first->y < 30.0F);
    // "more" comes after "span", on the same line.
    const rkui_vertex* span_start = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 5);
    const rkui_vertex* more = quad_vertex(list, RKUI_MATERIAL_GLYPH_COVERAGE, 9);
    REQUIRE(more != nullptr);
    CHECK(more->x > span_start->x);
    CHECK(more->y > 8.0F);
    CHECK(more->y < 30.0F);
}

namespace {

// The border box of the element with the id `name`.
rkui_rect box_of(const TextScreen& screen, std::string_view name) {
    rkui_element element = 0;
    CHECK(rkui_document_find_element_by_id(screen.context.get(), screen.document, name.data(),
                                           name.size(), &element) == RKUI_OK);
    rkui_element_layout layout{};
    layout.struct_size = sizeof(layout);
    CHECK(rkui_element_get_layout(screen.context.get(), element, &layout) == RKUI_OK);
    return layout.border_box;
}

} // namespace

TEST_CASE("pre-wrap keeps the spaces at the start of a line") {
    const TextScreen screen(R"(<div><div id="wrap" class="ib">  lead</div></div>)"
                            R"(<div><div id="pre" class="ib pre">  lead</div></div>)",
                            ".ib { display: inline-block; white-space: pre-wrap } "
                            ".pre { white-space: pre }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    CHECK(box_of(screen, "wrap").width > 35.0F);
    CHECK(box_of(screen, "wrap").width == box_of(screen, "pre").width);
}

TEST_CASE("an inline box gets no part on a line where it has nothing") {
    const TextScreen screen("<pre><span id=\"newline\">x\n</span></pre>"
                            "<div><span id=\"br\">x<br></span></div>"
                            "<div><span id=\"only-br\"><br></span></div>"
                            "<div><span id=\"br-first\"><br>x</span></div>"
                            "<div><span id=\"empty\"></span></div>"
                            "<div>x <span id=\"trail\">ab </span></div>"
                            "<div>x <span id=\"no-space\">ab</span></div>",
                            "pre { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    // The line after the last break has no text, so the box stays on its
    // first line, as in Chrome.
    CHECK(box_of(screen, "newline").height == 22.0F);
    CHECK(box_of(screen, "br").height == 22.0F);
    CHECK(box_of(screen, "only-br").height == 22.0F);
    // A box with text after a first line with only a break is on the line
    // of the text only, as in Chrome.
    CHECK(box_of(screen, "br-first").height == 22.0F);
    CHECK(box_of(screen, "br-first").y == box_of(screen, "only-br").y + 44.0F);
    CHECK(box_of(screen, "empty").height == 0.0F);
    // The empty block has no height, so the next block starts at the same y.
    CHECK(box_of(screen, "empty").y == box_of(screen, "trail").y);
    // The space at the end of the line hangs out of the box.
    CHECK(box_of(screen, "trail").width == box_of(screen, "no-space").width);
}

TEST_CASE("a flex container in a flex row aligns on the baseline of its first item") {
    const TextScreen screen(R"(<div class="row"><div id="column" class="column"><div>A</div>)"
                            R"(<div>B</div></div><div id="x" class="big">x</div></div>)",
                            ".row { display: flex; align-items: baseline } "
                            ".column { display: flex; flex-direction: column } "
                            ".big { font-size: 32px }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    // The baseline of "A" is 17 px below the top of the column, and the
    // baseline of the big "x" is 34 px below its top.
    CHECK(box_of(screen, "column").y - box_of(screen, "x").y == 34.0F - 17.0F);
}

TEST_CASE("a column-reverse flex container aligns on the baseline of its top item") {
    const TextScreen screen(R"(<div class="row"><div id="column" class="column"><div>A</div>)"
                            R"(<div class="big">B</div></div><div id="x">x</div></div>)",
                            ".row { display: flex; align-items: baseline } "
                            ".column { display: flex; flex-direction: column-reverse } "
                            ".big { font-size: 32px }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    // The big "B" is at the top: its baseline is 34 px below the top of the
    // column, and the baseline of "x" is 17 px below its top.
    CHECK(box_of(screen, "x").y - box_of(screen, "column").y == 34.0F - 17.0F);
}

TEST_CASE("a tab in pre text goes to the next tab stop") {
    const TextScreen screen("<div><pre id=\"one\" class=\"ib\">a\tb</pre></div>"
                            "<div><pre id=\"three\" class=\"ib\">abc\tb</pre></div>",
                            ".ib { display: inline-block; margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    // A tab stop is 8 spaces of 4.16 px, so "b" starts at 33.28 px after
    // "a" and after "abc", as in Chrome (43.13 px).
    CHECK(box_of(screen, "one").width == box_of(screen, "three").width);
    CHECK(box_of(screen, "one").width > 42.9F);
    CHECK(box_of(screen, "one").width < 43.4F);
}

TEST_CASE("the end of a box after a space at the end of a line stays on that line") {
    const TextScreen screen(
        R"(<div class="w80">xx <span id="pad" class="pad">yyyy </span><span id="next">zzzz</span></div>)"
        R"(<div class="w60"><span id="word">aaaa</span> <span id="empty" class="left"></span>)"
        R"(<span id="after">b</span>)"
        "bbbbb</div>",
        ".w80 { width: 80px } .w60 { width: 60px } .pad { padding-right: 10px } "
        ".left { padding-left: 8px }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    // As in Chrome, the padding stays on the first line, and the next line
    // starts with the text.
    CHECK(box_of(screen, "pad").height == 22.0F);
    CHECK(box_of(screen, "next").x == 0.0F);
    CHECK(box_of(screen, "next").y == 22.0F);
    // An empty box with padding after the space stays on the first line,
    // after the last text.
    const rkui_rect word = box_of(screen, "word");
    CHECK(box_of(screen, "empty").x == word.x + word.width);
    CHECK(box_of(screen, "empty").y == 44.0F);
    CHECK(box_of(screen, "after").x == 0.0F);
    CHECK(box_of(screen, "after").y == 66.0F);
}

TEST_CASE("a space at the end of a box at the end of a line has no part in text-align") {
    const TextScreen screen(R"(<div class="right"><span id="span">right </span></div>)"
                            R"(<div class="right"><span id="pad" class="pad">pad </span></div>)"
                            R"(<div class="center"><span id="mid">mid </span></div>)"
                            R"(<div class="center"><span id="no-space">mid</span></div>)",
                            ".right { text-align: right; width: 100px } "
                            ".center { text-align: center; width: 100px } "
                            ".pad { padding-right: 5px }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    const rkui_rect span = box_of(screen, "span");
    CHECK(span.x + span.width == 100.0F);
    const rkui_rect pad = box_of(screen, "pad");
    CHECK(pad.x + pad.width == 100.0F);
    CHECK(box_of(screen, "mid").x == box_of(screen, "no-space").x);
}

TEST_CASE("the tab stops of a line come from the font of its block") {
    const TextScreen screen("<pre>x<span id=\"big\" class=\"big\">\t</span></pre>"
                            "<pre>x<span id=\"small\">\t</span></pre>",
                            "pre { margin: 0 } .big { font-size: 32px }");
    REQUIRE(screen.loaded == RKUI_OK);
    (void)screen.draw();

    const rkui_rect big = box_of(screen, "big");
    const rkui_rect small = box_of(screen, "small");
    CHECK(big.x + big.width == small.x + small.width);
}

TEST_CASE("a bound text that changes to other letters of the same length draws the new glyphs") {
    // The shapes of unchanged text are kept between updates: a text of the
    // same length and place must still get its own glyphs.
    TestHost host;
    add_fonts(host);
    host.files.add("hud.html", R"(<link rel="stylesheet" href="hud.css">)"
                               R"(<p data-model="hud">{{name}}</p><p>Score</p>)");
    host.files.add("hud.css", std::string(noto_face) + "p { font-family: Noto Sans }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model hud = 0;
    REQUIRE(rkui_model_create(context.get(), "hud", 3, &hud) == RKUI_OK);
    std::array<char, 8> name{"Bo"};
    rkui_binding binding{};
    binding.struct_size = sizeof(rkui_binding);
    binding.type = RKUI_BINDING_STRING;
    binding.data = name.data();
    REQUIRE(rkui_model_bind(context.get(), hud, "name", 4, &binding) == RKUI_OK);
    rkui_document document = 0;
    REQUIRE(load(context.get(), "hud.html", &document) == RKUI_OK);
    const std::vector<float> first = glyph_places(context.get());
    // Two texture coordinates for each of the 7 letters.
    REQUIRE(first.size() == std::size_t{14});

    std::snprintf(name.data(), name.size(), "Cy");
    const std::vector<float> second = glyph_places(context.get());
    REQUIRE(second.size() == first.size());
    // "Bo" changed to "Cy"; "Score" stays.
    CHECK(!std::equal(first.begin(), first.begin() + 4, second.begin()));
    CHECK(std::equal(first.begin() + 4, first.end(), second.begin() + 4));

    std::snprintf(name.data(), name.size(), "Bo");
    CHECK(glyph_places(context.get()) == first);
}

TEST_CASE("bound text in an inline element and in a flex item draws its new glyphs, and the other "
          "text stays") {
    // An update copies the lines of the containers with no changed text, and
    // makes the lines of the others again.
    TestHost host;
    add_fonts(host);
    host.files.add(
        "hud.html",
        R"(<link rel="stylesheet" href="hud.css"><div data-model="hud">)"
        R"(<p>Lv <span>{{level}}</span></p><div class="row">{{gold}}</div><p>Z</p></div>)");
    host.files.add("hud.css", std::string(noto_face) +
                                  "p, div { font-family: Noto Sans } .row { display: flex }");
    const TestContext context(host);
    REQUIRE(context.ok());
    rkui_model hud = 0;
    REQUIRE(rkui_model_create(context.get(), "hud", 3, &hud) == RKUI_OK);
    std::array<char, 8> level{"1"};
    std::array<char, 8> gold{"x"};
    for (const auto& [name, text] :
         {std::pair{"level", level.data()}, std::pair{"gold", gold.data()}}) {
        rkui_binding binding{};
        binding.struct_size = sizeof(rkui_binding);
        binding.type = RKUI_BINDING_STRING;
        binding.data = text;
        REQUIRE(rkui_model_bind(context.get(), hud, name, std::strlen(name), &binding) == RKUI_OK);
    }
    rkui_document document = 0;
    REQUIRE(load(context.get(), "hud.html", &document) == RKUI_OK);
    // "Lv", "1", "x" and "Z": the space has no glyph quad.
    const std::vector<float> first = glyph_places(context.get());
    REQUIRE(first.size() == std::size_t{10});

    std::snprintf(level.data(), level.size(), "22");
    const std::vector<float> second = glyph_places(context.get());
    CHECK(second.size() == std::size_t{12});
    // "Lv" stays, and so do "x" and "Z" after the new digit.
    CHECK(std::equal(first.begin(), first.begin() + 4, second.begin()));
    CHECK(std::equal(first.begin() + 6, first.end(), second.begin() + 8));

    std::snprintf(gold.data(), gold.size(), "yy");
    CHECK(glyph_places(context.get()).size() == std::size_t{14});

    std::snprintf(level.data(), level.size(), "1");
    std::snprintf(gold.data(), gold.size(), "x");
    CHECK(glyph_places(context.get()) == first);
}

namespace {

// A document with one bound text "{{label}}" in `html`, its draw list as
// text after an update that changes the text from `before` to `after`, and
// the draw list of the same document loaded with `after`.
struct TextChange {
    std::string updated;
    std::string loaded;
};

TextChange change_text(std::string_view html, std::string_view css, const char* before,
                       const char* after) {
    const auto draw = [&](const char* first, const char* second) {
        TestHost host;
        add_fonts(host);
        host.files.add("hud.html", std::string(R"(<link rel="stylesheet" href="hud.css">)") +
                                       R"(<div data-model="hud">)" + std::string(html) + "</div>");
        host.files.add("hud.css", std::string(noto_face) +
                                      "div, p, span { font-family: Noto Sans; margin: 0 }\n" +
                                      std::string(css));
        const TestContext context(host);
        rkui_model hud = 0;
        std::array<char, 128> label{};
        std::snprintf(label.data(), label.size(), "%s", first);
        rkui_binding binding{};
        binding.struct_size = sizeof(rkui_binding);
        binding.type = RKUI_BINDING_STRING;
        binding.data = label.data();
        rkui_document document = 0;
        rkui_draw_list list{};
        list.struct_size = sizeof(rkui_draw_list);
        rkui_viewport viewport{};
        viewport.struct_size = sizeof(rkui_viewport);
        viewport.width = 400.0F;
        viewport.height = 300.0F;
        if (!context.ok() || rkui_set_viewport(context.get(), &viewport) != RKUI_OK ||
            rkui_model_create(context.get(), "hud", 3, &hud) != RKUI_OK ||
            rkui_model_bind(context.get(), hud, "label", 5, &binding) != RKUI_OK ||
            load(context.get(), "hud.html", &document) != RKUI_OK ||
            rkui_update(context.get(), 0.0F) != RKUI_OK) {
            return std::string("(failed)");
        }
        if (second != nullptr) {
            std::snprintf(label.data(), label.size(), "%s", second);
            if (rkui_update(context.get(), 0.0F) != RKUI_OK) {
                return std::string("(failed)");
            }
        }
        if (rkui_render(context.get(), &list) != RKUI_OK) {
            return std::string("(failed)");
        }
        // Without the first line ("changed 0" or "changed 1"), and without
        // the texture coordinates: the atlas puts glyphs in the order that
        // they first show.
        const std::string text = rakit::test::draw_list_text(list);
        std::string kept;
        std::size_t start = text.find('\n') + 1;
        while (start < text.size()) {
            const std::size_t end = std::min(text.find('\n', start), text.size());
            std::string line = text.substr(start, end - start);
            if (const std::size_t texture = line.find(" uv "); texture != std::string::npos) {
                line.erase(texture, line.find(" rgba") - texture);
            }
            kept += line + "\n";
            start = end + 1;
        }
        return kept;
    };
    return TextChange{.updated = draw(before, after), .loaded = draw(after, nullptr)};
}

} // namespace

TEST_CASE("a text change gives the draw list of a document loaded with the new text") {
    // The lines of a block in block flow are laid out again on their own
    // when the block keeps its size; other changes lay out all boxes.
    const std::array<const char*, 4> layouts = {
        R"(<p id="label">{{label}}</p><p>After</p>)",
        R"(<p class="lead">Gold: <span class="value">{{label}}</span></p><p>After</p>)",
        R"(<div class="row"><p>{{label}}</p><p>After</p></div>)",
        R"(<div class="panel"><p>{{label}}</p></div><p>After</p>)",
    };
    const char* css = ".row { display: flex } .panel { width: 60px } .lead { margin: 10px 20px }"
                      " .value { background-color: #f80 }";
    for (const char* layout : layouts) {
        for (const auto& [before, after] : {
                 std::pair{"100", "250"},
                 std::pair{"1", "a much longer text that wraps"},
                 std::pair{"a much longer text that wraps", "1"},
                 std::pair{"Iron", ""},
             }) {
            const TextChange result = change_text(layout, css, before, after);
            CHECK(result.updated != "(failed)");
            if (result.updated != result.loaded) {
                std::printf("  layout %s: %s -> %s\n", layout, before, after);
            }
            CHECK(result.updated == result.loaded);
        }
    }
}
