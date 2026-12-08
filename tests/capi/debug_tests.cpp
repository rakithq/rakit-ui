#include "binding_fixture.hpp"
#include "browser_boxes.hpp"
#include "draw_list_text.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "rakit_ui_debug.h"
#include "test_host.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

using rakit::test::BindingFixture;
using rakit::test::draw_list_text;
using rakit::test::matches_golden;
using rakit::test::read_browser_file;
using rakit::test::TestContext;
using rakit::test::TestHost;

namespace {

constexpr std::array<rkui_memory_tag, 6> all_tags = {
    RKUI_MEMORY_TAG_CONTEXT, RKUI_MEMORY_TAG_DOCUMENT, RKUI_MEMORY_TAG_DRAW_LIST,
    RKUI_MEMORY_TAG_TEXT,    RKUI_MEMORY_TAG_BINDING,  RKUI_MEMORY_TAG_IMAGE,
};

rkui_memory_stats memory_stats(const rkui_context* context, rkui_memory_tag tag) {
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    CHECK(rkui_get_memory_stats(context, tag, &stats) == RKUI_OK);
    return stats;
}

} // namespace

TEST_CASE("memory stats give the current bytes of each tag that the host allocator counts") {
    TestHost host;
    host.files.add("menu.html", "<div class=\"panel\">Play</div>");
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "menu.html", 9, &document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    for (const rkui_memory_tag tag : all_tags) {
        CHECK(memory_stats(context.get(), tag).current_bytes == host.allocator.live_bytes(tag));
    }
    CHECK(memory_stats(context.get(), RKUI_MEMORY_TAG_DOCUMENT).current_bytes > 0);
}

TEST_CASE("memory stats keep the peak bytes of each tag after the memory goes back") {
    TestHost host;
    host.files.add("menu.html", "<div class=\"panel\">Play</div>");
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "menu.html", 9, &document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);
    REQUIRE(rkui_document_unload(context.get(), document) == RKUI_OK);
    REQUIRE(rkui_update(context.get(), 0.0F) == RKUI_OK);

    for (const rkui_memory_tag tag : all_tags) {
        CHECK(memory_stats(context.get(), tag).peak_bytes == host.allocator.peak_bytes(tag));
    }
    const rkui_memory_stats document_stats = memory_stats(context.get(), RKUI_MEMORY_TAG_DOCUMENT);
    CHECK(document_stats.peak_bytes > document_stats.current_bytes);
}

TEST_CASE("memory stats reject a tag that is not a memory tag and write zero values") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    stats.current_bytes = 1;
    stats.peak_bytes = 1;

    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_IMAGE + 1, &stats) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(stats.current_bytes == 0);
    CHECK(stats.peak_bytes == 0);
}

TEST_CASE("memory stats reject a null context or a null output") {
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    stats.current_bytes = 1;

    CHECK(rkui_get_memory_stats(nullptr, RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(stats.current_bytes == 0);

    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, nullptr) ==
          RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("memory stats reject a struct_size outside the known range") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    rkui_memory_stats stats{};

    stats.struct_size = sizeof(rkui_memory_stats) - 1;
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_STRUCT_SIZE);
    stats.struct_size = sizeof(rkui_memory_stats) + 1;
    CHECK(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_CONTEXT, &stats) ==
          RKUI_ERROR_INVALID_STRUCT_SIZE);
}

namespace {

// A div with a margin, a border and a padding in the top left corner of a
// viewport of 200 x 100 px.
constexpr const char* box_html =
    "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; margin: 10px; "
    "padding: 5px; border: 2px solid #000; background-color: #ff8000\"></div></body>";

// Loads `html` as "screen.html" in a viewport of 200 x 100 px, and gives the
// document.
rkui_document load_screen(TestHost& host, rkui_context* context, const char* html) {
    host.files.add("screen.html", html);
    rkui_document document = 0;
    CHECK(rkui_document_load(context, "screen.html", 11, &document) == RKUI_OK);
    rkui_viewport viewport{};
    viewport.struct_size = sizeof(rkui_viewport);
    viewport.width = 200.0F;
    viewport.height = 100.0F;
    CHECK(rkui_set_viewport(context, &viewport) == RKUI_OK);
    return document;
}

// Runs one frame and gives its draw list.
rkui_draw_list frame(rkui_context* context) {
    CHECK(rkui_update(context, 0.0F) == RKUI_OK);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context, &draw_list) == RKUI_OK);
    return draw_list;
}

} // namespace

TEST_CASE("the debug overlay outlines go after the commands of the document, and off removes "
          "them") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(), box_html);
    const std::string plain = draw_list_text(frame(context.get()));

    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);
    const std::string outlined = draw_list_text(frame(context.get()));
    CHECK(matches_golden("debug_overlay_outlines", outlined));

    REQUIRE(rkui_set_debug_overlay(context.get(), 0) == RKUI_OK);
    CHECK(draw_list_text(frame(context.get())) == plain);
}

TEST_CASE("the debug overlay rejects a bit that is not a part, and a null context") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());

    CHECK(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL + 1) ==
          RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_debug_overlay(context.get(), 0x80000000U) == RKUI_ERROR_INVALID_ARGUMENT);
    CHECK(rkui_set_debug_overlay(nullptr, RKUI_DEBUG_OVERLAY_ALL) == RKUI_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("the same debug overlay parts again make no new draw list") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(), box_html);
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    CHECK(frame(context.get()).changed == 1);

    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    CHECK(frame(context.get()).changed == 0);
}

TEST_CASE("a frame with no changes makes no allocations with the debug overlay on") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(), box_html);
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    (void)frame(context.get());
    const std::size_t allocations = host.allocator.total_allocations();

    const rkui_draw_list draw_list = frame(context.get());
    CHECK(draw_list.changed == 0);
    CHECK(host.allocator.total_allocations() == allocations);
}

TEST_CASE("the debug overlay outline of an element follows its CSS transform") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; "
                "transform: translate(20px, 5px); background-color: #ff8000\"></div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_transform", draw_list_text(frame(context.get()))));
}

TEST_CASE("the debug overlay target shows the margin, border, padding and content of the "
          "element under the pointer") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(), box_html);
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_TARGET) == RKUI_OK);
    (void)frame(context.get());
    CHECK(rkui_pointer_move(context.get(), 30.0F, 25.0F, nullptr) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_target", draw_list_text(frame(context.get()))));
}

namespace {

// A button with a margin and a padding, and a div.
constexpr const char* button_html =
    "<body style=\"margin: 0\"><button id=\"play\" style=\"width: 60px; height: 20px; "
    "margin: 4px; padding: 3px; border: 1px solid #000\">Play</button>"
    "<div style=\"width: 30px; height: 10px\"></div></body>";

// Loads button_html, runs one frame and gives the focus to the button.
void focus_button(TestHost& host, rkui_context* context) {
    const rkui_document document = load_screen(host, context, button_html);
    (void)frame(context);
    rkui_element button = 0;
    REQUIRE(rkui_document_find_element_by_id(context, document, "play", 4, &button) == RKUI_OK);
    REQUIRE(rkui_set_focus(context, button) == RKUI_OK);
}

} // namespace

TEST_CASE("the debug overlay target is the focused element when the pointer is not over the "
          "screen") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    focus_button(host, context.get());
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_TARGET) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_focus_target", draw_list_text(frame(context.get()))));
}

TEST_CASE("the debug overlay focus part draws an outline around the focused element") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    focus_button(host, context.get());
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_FOCUS) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_focus", draw_list_text(frame(context.get()))));
}

TEST_CASE("all debug overlay parts draw in order: outlines, then the target, then the focus") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    focus_button(host, context.get());
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    // The pointer is over the div, so the div is the target, not the button.
    CHECK(rkui_pointer_move(context.get(), 10.0F, 33.0F, nullptr) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_all", draw_list_text(frame(context.get()))));
}

TEST_CASE("the debug overlay has no clip, also for the elements in an overflow hidden box") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; overflow: "
                "hidden; border-radius: 6px\"><div style=\"width: 80px; height: 10px\"></div>"
                "</div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);

    const rkui_draw_list draw_list = frame(context.get());
    REQUIRE(draw_list.command_count > 0);
    for (std::uint32_t index = 0; index < draw_list.command_count; ++index) {
        CHECK(draw_list.commands[index].use_scissor == 0);
        CHECK(draw_list.clips[index].kind == RKUI_CLIP_NONE);
    }
}

TEST_CASE("the debug overlay outlines only the elements that have a box") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    host.files.add("screen.html", "<body style=\"margin: 0\"><div id=\"panel\" style=\"width: "
                                  "40px; height: 20px\"></div></body>");
    rkui_document document = 0;
    REQUIRE(rkui_document_load(context.get(), "screen.html", 11, &document) == RKUI_OK);
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);
    // In a viewport of 0 x 0 px, only the panel has an area: 4 quads.
    CHECK(frame(context.get()).vertex_count == 4 * 4);
    rkui_element panel = 0;
    REQUIRE(rkui_document_find_element_by_id(context.get(), document, "panel", 5, &panel) ==
            RKUI_OK);

    REQUIRE(rkui_element_set_attribute(context.get(), panel, "style", 5, "display: none", 13) ==
            RKUI_OK);
    // The body has no size in a viewport of 0 x 0 px when the panel has no
    // box, so no outline is left.
    CHECK(frame(context.get()).vertex_count == 0);
}

TEST_CASE("the debug overlay target shows no margin on a side with a negative margin") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; margin: 10px "
                "10px 10px -5px\"></div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_TARGET) == RKUI_OK);
    (void)frame(context.get());
    CHECK(rkui_pointer_move(context.get(), 10.0F, 20.0F, nullptr) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_negative_margin", draw_list_text(frame(context.get()))));
}

TEST_CASE("the debug overlay outlines the elements of each loaded document") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    host.files.add("a.html", "<div style=\"width: 40px; height: 20px\"></div>");
    host.files.add("b.html", "<div style=\"width: 30px; height: 10px\"></div>");
    rkui_document first = 0;
    rkui_document second = 0;
    REQUIRE(rkui_document_load(context.get(), "a.html", 6, &first) == RKUI_OK);
    REQUIRE(rkui_document_load(context.get(), "b.html", 6, &second) == RKUI_OK);
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);

    // Each div has an outline of 4 quads. The html and body of a viewport of
    // 0 x 0 px have no width, so they add none.
    CHECK(frame(context.get()).vertex_count == 2 * 4 * 4);
}

TEST_CASE("the debug overlay target follows the CSS transform of the element") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; padding: "
                "2px; transform: translate(20px, 5px)\"></div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_TARGET) == RKUI_OK);
    (void)frame(context.get());
    CHECK(rkui_pointer_move(context.get(), 40.0F, 15.0F, nullptr) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_target_transform", draw_list_text(frame(context.get()))));
}

TEST_CASE("the debug overlay leaves no transform for the canvas of the next draw list") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<html style=\"background-color: #102030\"><body style=\"margin: 0\"><div "
                "style=\"width: 40px; height: 20px; transform: rotate(10deg)\"></div></body>"
                "</html>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_TARGET) == RKUI_OK);
    (void)frame(context.get());
    CHECK(rkui_pointer_move(context.get(), 20.0F, 10.0F, nullptr) == RKUI_OK);
    (void)frame(context.get());

    // A new draw list: the canvas color fills the viewport, with no turn.
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);
    const rkui_draw_list draw_list = frame(context.get());
    REQUIRE(draw_list.vertex_count >= 4);
    CHECK(draw_list.vertices[0].x == 0.0F);
    CHECK(draw_list.vertices[0].y == 0.0F);
    CHECK(draw_list.vertices[1].x == 200.0F);
    CHECK(draw_list.vertices[1].y == 0.0F);
    CHECK(draw_list.vertices[2].x == 200.0F);
    CHECK(draw_list.vertices[2].y == 100.0F);
    CHECK(draw_list.vertices[3].x == 0.0F);
    CHECK(draw_list.vertices[3].y == 100.0F);
}

TEST_CASE("the debug overlay draws solid quads also for a turned element") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 20px; margin: "
                "20px; transform: rotate(30deg)\"></div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    (void)frame(context.get());
    CHECK(rkui_pointer_move(context.get(), 40.0F, 30.0F, nullptr) == RKUI_OK);

    // The page draws nothing, so all commands are the overlay.
    const rkui_draw_list draw_list = frame(context.get());
    REQUIRE(draw_list.command_count > 0);
    for (std::uint32_t index = 0; index < draw_list.command_count; ++index) {
        CHECK(draw_list.commands[index].material == RKUI_MATERIAL_SOLID);
    }
}

TEST_CASE("a host function that the library calls cannot change the debug overlay") {
    TestHost host;
    BindingFixture screen(host, R"(<p data-model="m">{{meddle()}}</p>)");
    REQUIRE(screen.ok());
    (void)screen.model("m");
    struct Meddle {
        rkui_context* context = nullptr;
        rkui_result result = RKUI_OK;
        static void meddle(void* user_data, const rkui_call* /*call*/) {
            auto* self = static_cast<Meddle*>(user_data);
            self->result = rkui_set_debug_overlay(self->context, RKUI_DEBUG_OVERLAY_ALL);
        }
    };
    Meddle meddle{.context = screen.get()};
    REQUIRE(rkui_register_function(screen.get(), "meddle", 6, &Meddle::meddle, &meddle) == RKUI_OK);
    REQUIRE(screen.load());
    REQUIRE(screen.update());

    CHECK(meddle.result == RKUI_ERROR_BUSY);
}

TEST_CASE("the debug overlay outlines a flex row of text once, not its text") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    // With a font, the text of the row is a flex item with a size.
    host.files.add("fonts/NotoSans-Regular.ttf", read_browser_file("fonts/NotoSans-Regular.ttf"));
    host.files.add("screen.css", "@font-face { font-family: Noto Sans; src: "
                                 "url(fonts/NotoSans-Regular.ttf) }\n"
                                 "body { margin: 0 } div { font-family: Noto Sans }");
    load_screen(host, context.get(),
                "<link rel=\"stylesheet\" href=\"screen.css\"><div style=\"display: flex; "
                "width: 60px; height: 20px\">Play</div>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);

    // The body and the row each have an outline of 4 quads. The glyphs of the
    // text add one more command, but no outline.
    const rkui_draw_list draw_list = frame(context.get());
    std::uint32_t solid_indices = 0;
    for (std::uint32_t index = 0; index < draw_list.command_count; ++index) {
        if (draw_list.commands[index].material == RKUI_MATERIAL_SOLID) {
            solid_indices += draw_list.commands[index].index_count;
        }
    }
    CHECK(solid_indices == 2 * 4 * 6);
    CHECK(host.diagnostics.text().empty());
}

TEST_CASE("the debug overlay outline of a thin box stays inside the box") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    load_screen(host, context.get(),
                "<body style=\"margin: 0\"><div style=\"width: 40px; height: 0\"></div>"
                "<div style=\"width: 1px; height: 10px\"></div></body>");
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_OUTLINES) == RKUI_OK);

    CHECK(matches_golden("debug_overlay_thin", draw_list_text(frame(context.get()))));
}

namespace {

// Runs an update with the overlay part `part` on, the pointer over the button
// and the focus on it. With `fail`, each allocation fails after `limit`
// allocations. Gives the result and the draw list as text.
std::pair<rkui_result, std::string> overlay_update(TestHost& host, rkui_debug_overlay_flags part,
                                                   std::size_t limit, bool fail) {
    TestContext context(host);
    CHECK(context.ok());
    focus_button(host, context.get());
    CHECK(rkui_pointer_move(context.get(), 30.0F, 15.0F, nullptr) == RKUI_OK);
    CHECK(rkui_set_debug_overlay(context.get(), part) == RKUI_OK);
    if (fail) {
        host.allocator.fail_after(limit);
    }
    const rkui_result result = rkui_update(context.get(), 0.0F);
    rkui_draw_list draw_list{};
    draw_list.struct_size = sizeof(rkui_draw_list);
    CHECK(rkui_render(context.get(), &draw_list) == RKUI_OK);
    return {result, draw_list_text(draw_list)};
}

// Fails each allocation of the update of `part` in its turn, until the
// update has enough memory.
void check_out_of_memory(rkui_debug_overlay_flags part) {
    TestHost reference_host;
    const std::string reference = overlay_update(reference_host, part, 0, false).second;
    for (std::size_t limit = 0;; ++limit) {
        TestHost host;
        const auto [result, text] = overlay_update(host, part, limit, true);
        CHECK(host.allocator.live_allocations() == 0);
        CHECK(host.allocator.errors() == 0);
        if (result == RKUI_OK) {
            // The first update with enough memory gives the full draw list,
            // and each failure before it gave an error, not a part of it.
            CHECK(text == reference);
            return;
        }
        CHECK(result == RKUI_ERROR_OUT_OF_MEMORY);
    }
}

} // namespace

TEST_CASE("an update with each debug overlay part fails cleanly when the host has no memory") {
    check_out_of_memory(RKUI_DEBUG_OVERLAY_OUTLINES);
    check_out_of_memory(RKUI_DEBUG_OVERLAY_TARGET);
    check_out_of_memory(RKUI_DEBUG_OVERLAY_FOCUS);
}

TEST_CASE("the debug overlay follows a hot reload of the document") {
    TestHost host;
    TestContext context(host);
    REQUIRE(context.ok());
    focus_button(host, context.get());
    REQUIRE(rkui_set_debug_overlay(context.get(), RKUI_DEBUG_OVERLAY_ALL) == RKUI_OK);
    CHECK(rkui_pointer_move(context.get(), 10.0F, 33.0F, nullptr) == RKUI_OK);
    (void)frame(context.get());

    // The new file has the button and the div in the other order: the
    // targets of the overlay must come from the new tree.
    host.files.add("screen.html",
                   "<body style=\"margin: 0\"><div style=\"width: 30px; height: 10px\"></div>"
                   "<button id=\"play\" style=\"width: 60px; height: 20px; margin: 4px; padding: "
                   "3px; border: 1px solid #000\">Play</button></body>");
    REQUIRE(rkui_file_changed(context.get(), "screen.html", 11) == RKUI_OK);
    CHECK(matches_golden("debug_overlay_reload", draw_list_text(frame(context.get()))));

    // The memory report counts the new document.
    rkui_memory_stats stats{};
    stats.struct_size = sizeof(rkui_memory_stats);
    REQUIRE(rkui_get_memory_stats(context.get(), RKUI_MEMORY_TAG_DOCUMENT, &stats) == RKUI_OK);
    CHECK(stats.current_bytes == host.allocator.live_bytes(RKUI_MEMORY_TAG_DOCUMENT));
}
