// Tests of text through the C API: fonts, inline layout and glyphs.
#include "browser_boxes.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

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

} // namespace

TEST_CASE("text gives glyph commands with the atlas texture of the texture interface") {
    const TextScreen screen("<p style=\"color: #ff8000\">Play</p>", "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    // One quad for each of the 4 glyphs, in one command.
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 4);
    REQUIRE(list.command_count == 1);
    const rkui_draw_command& command = list.commands[0];
    CHECK(command.material == RKUI_MATERIAL_GLYPH);
    CHECK(screen.host.textures.textures().size() == 1);
    CHECK(screen.host.textures.textures().count(command.texture) == 1);
    CHECK(screen.host.textures.created() == 1);
    // One upload for each glyph image.
    CHECK(screen.host.textures.updates() == 4);
    CHECK(screen.host.textures.errors() == 0);
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH, 0);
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

    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 5);
    CHECK(screen.host.textures.updates() == 1);
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH, 0);
    const rkui_vertex* fifth = quad_vertex(list, RKUI_MATERIAL_GLYPH, 4);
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
    CHECK(list.commands[1].material == RKUI_MATERIAL_GLYPH);
    CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 2);
}

TEST_CASE("a text shadow draws the glyphs again under the text, with its offset and color") {
    const TextScreen screen("<p style=\"text-shadow: 2px 3px red, 1px 1px blue\">A</p>",
                            "p { margin: 0 }");
    REQUIRE(screen.loaded == RKUI_OK);
    const rkui_draw_list list = screen.draw();

    REQUIRE(quads_of(list, RKUI_MATERIAL_GLYPH) == 3);
    const rkui_vertex* blue = quad_vertex(list, RKUI_MATERIAL_GLYPH, 0);
    const rkui_vertex* red = quad_vertex(list, RKUI_MATERIAL_GLYPH, 1);
    const rkui_vertex* text = quad_vertex(list, RKUI_MATERIAL_GLYPH, 2);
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
        const rkui_vertex* vertex = quad_vertex(list, RKUI_MATERIAL_GLYPH, quad);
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

    const std::size_t quads = quads_of(list, RKUI_MATERIAL_GLYPH);
    // Fewer glyphs than the 18 letters, then the ellipsis of the cut line,
    // then the ellipsis of the second div.
    REQUIRE(quads > 2);
    CHECK(quads < 18 + 1);
    CHECK(quads_start_before(list, quads - 1, 60.0F));
    const rkui_vertex* last_letter = quad_vertex(list, RKUI_MATERIAL_GLYPH, quads - 3);
    const rkui_vertex* ellipsis = quad_vertex(list, RKUI_MATERIAL_GLYPH, quads - 2);
    const rkui_vertex* alone = quad_vertex(list, RKUI_MATERIAL_GLYPH, quads - 1);
    REQUIRE((last_letter != nullptr && ellipsis != nullptr && alone != nullptr));
    // The same glyph has the same place in the atlas.
    CHECK(ellipsis->u == alone->u);
    CHECK(ellipsis->v == alone->v);
    CHECK(ellipsis->x > last_letter->x);
    CHECK(ellipsis->y == alone->y - 22.0F);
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
        CHECK(quads_of(list, RKUI_MATERIAL_GLYPH) == 8);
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
    // quad of a glyph starts a little to the left of its origin: the SDF
    // image has a border.
    const rkui_vertex* first = quad_vertex(list, RKUI_MATERIAL_GLYPH, 0);
    REQUIRE(first != nullptr);
    CHECK(first->x >= 6.0F);
    CHECK(first->x < 12.0F);
    CHECK(first->y > 8.0F);
    CHECK(first->y < 30.0F);
    // "more" comes after "span", on the same line.
    const rkui_vertex* span_start = quad_vertex(list, RKUI_MATERIAL_GLYPH, 5);
    const rkui_vertex* more = quad_vertex(list, RKUI_MATERIAL_GLYPH, 9);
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
