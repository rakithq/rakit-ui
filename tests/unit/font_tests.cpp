#include "browser_boxes.hpp"
#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"
#include "text/font.hpp"
#include "text/memory.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

using rakit::test::CountingAllocator;
using rakit::test::read_browser_file;
using rakit::ui::Array;
using rakit::ui::Error;
using rakit::ui::Font;
using rakit::ui::GlyphImage;
using rakit::ui::HostAllocator;
using rakit::ui::ShapedGlyph;
using rakit::ui::TextEngine;

namespace {

std::span<const unsigned char> bytes_of(const std::string& text) {
    return {reinterpret_cast<const unsigned char*>(text.data()), text.size()};
}

bool near(float actual, float expected) {
    return std::fabs(actual - expected) < 0.0005F;
}

// A text engine and one font from tests/browser/fonts, destroyed at the end
// of the test.
struct FontFixture {
    explicit FontFixture(CountingAllocator& counting, std::string_view file)
        : allocator(counting.interface()), bytes(read_browser_file(file)) {
        const std::expected<TextEngine*, Error> created = TextEngine::create(allocator);
        if (created) {
            engine = *created;
            const std::expected<Font*, Error> opened = Font::create(*engine, bytes_of(bytes));
            font = opened ? *opened : nullptr;
        }
    }
    ~FontFixture() {
        if (font != nullptr) {
            Font::destroy(font);
        }
        if (engine != nullptr) {
            TextEngine::destroy(engine);
        }
    }
    FontFixture(const FontFixture&) = delete;
    FontFixture& operator=(const FontFixture&) = delete;
    FontFixture(FontFixture&&) = delete;
    FontFixture& operator=(FontFixture&&) = delete;

    // The sum of the advances of the shaped text, in em.
    [[nodiscard]] float advance_of(std::string_view text, bool ligatures = true) const {
        Array<ShapedGlyph> glyphs(allocator, RKUI_MEMORY_TAG_TEXT);
        if (!font->shape(text, 0, text.size(), ligatures, glyphs)) {
            return -1.0F;
        }
        float sum = 0.0F;
        for (const ShapedGlyph& glyph : glyphs.span()) {
            sum += glyph.advance;
        }
        return sum;
    }

    [[nodiscard]] std::size_t glyph_count(std::string_view text, bool ligatures) const {
        Array<ShapedGlyph> glyphs(allocator, RKUI_MEMORY_TAG_TEXT);
        return font->shape(text, 0, text.size(), ligatures, glyphs) ? glyphs.size() : 0;
    }

    HostAllocator allocator;
    std::string bytes;
    TextEngine* engine = nullptr;
    Font* font = nullptr;
};

} // namespace

TEST_CASE("a font gives the vertical metrics of its file in em") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    CHECK(near(fixture.font->metrics().ascent, 1.069F));
    CHECK(near(fixture.font->metrics().descent, 0.293F));
    CHECK(near(fixture.font->metrics().line_gap, 0.0F));
}

TEST_CASE("shaping applies the kerning of the font") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    const float pair = fixture.advance_of("AV");
    const float apart = fixture.advance_of("A") + fixture.advance_of("V");
    CHECK(pair > 0.0F);
    CHECK(pair < apart);
}

TEST_CASE("shaping joins fi into a ligature only when ligatures are on") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    CHECK(fixture.glyph_count("fi", true) == 1);
    CHECK(fixture.glyph_count("fi", false) == 2);
}

TEST_CASE("shaping gives the byte offset of each cluster in the text") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    Array<ShapedGlyph> glyphs(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    // "é" has two bytes in UTF-8. The range starts after "x ".
    const std::string_view text = "x \xC3\xA9t";
    REQUIRE(fixture.font->shape(text, 2, 3, true, glyphs).has_value());
    REQUIRE(glyphs.size() == 2);
    CHECK(glyphs[0].cluster == 2);
    CHECK(glyphs[1].cluster == 4);
}

TEST_CASE("a font gives glyph 0 for a character that it does not have") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/Letters-Italic.ttf");
    REQUIRE(fixture.font != nullptr);
    CHECK(fixture.font->glyph_of(U'A') != 0);
    CHECK(fixture.font->glyph_of(U'1') == 0);
}

TEST_CASE("bytes that are not a font give a parse error") {
    CountingAllocator counting;
    {
        const HostAllocator allocator(counting.interface());
        const std::expected<TextEngine*, Error> engine = TextEngine::create(allocator);
        REQUIRE(engine.has_value());
        const std::string junk(256, 'x');
        const std::expected<Font*, Error> font = Font::create(**engine, bytes_of(junk));
        CHECK(!font.has_value());
        CHECK(!font && font.error() == Error::parse);
        TextEngine::destroy(*engine);
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(counting.errors() == 0);
}

TEST_CASE("an SDF glyph image has the edge at 128 and higher values inside") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    // "l" is one vertical stem.
    const std::expected<GlyphImage, Error> image =
        fixture.font->render_sdf(fixture.font->glyph_of(U'l'), pixels);
    REQUIRE(image.has_value());
    REQUIRE(image->width > 2U * rakit::ui::sdf_spread);
    REQUIRE(pixels.size() == std::size_t{image->width} * image->height);
    // The image has a border of the spread around the outline.
    CHECK(image->top > static_cast<std::int32_t>(rakit::ui::sdf_spread));
    const std::size_t middle_row = image->height / 2;
    const std::size_t center = (middle_row * image->width) + (image->width / 2);
    const std::size_t edge = middle_row * image->width;
    CHECK(pixels[center] > 128);
    CHECK(pixels[edge] < 128);
}

TEST_CASE("an SDF image of a space is empty") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> image =
        fixture.font->render_sdf(fixture.font->glyph_of(U' '), pixels);
    REQUIRE(image.has_value());
    CHECK(image->width == 0);
    CHECK(pixels.empty());
}

TEST_CASE("the text engine and its fonts release all memory with the text tag") {
    CountingAllocator counting;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        CHECK(fixture.advance_of("Settings") > 0.0F);
        Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
        CHECK(fixture.font->render_sdf(fixture.font->glyph_of(U'S'), pixels).has_value());
        CHECK(counting.live_allocations() == counting.live_allocations(RKUI_MEMORY_TAG_TEXT));
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(counting.errors() == 0);
}

TEST_CASE("HarfBuzz keeps its shared objects in the static block") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    CHECK(rakit::ui::harfbuzz_static_bytes() > 0);
    CHECK(rakit::ui::harfbuzz_static_bytes() < std::size_t{64} * 1024);
}

namespace {

// Makes an engine and a font, and shapes a word, with an allocator that fails
// after `allowed` allocations. Gives true when all steps worked.
bool load_and_shape(const std::string& bytes, std::size_t allowed) {
    CountingAllocator counting;
    counting.fail_after(allowed);
    const HostAllocator allocator(counting.interface());
    bool loaded = false;
    {
        const std::expected<TextEngine*, Error> engine = TextEngine::create(allocator);
        if (!engine) {
            CHECK(engine.error() == Error::out_of_memory);
            return false;
        }
        const std::expected<Font*, Error> font = Font::create(**engine, bytes_of(bytes));
        if (font) {
            Array<ShapedGlyph> glyphs(allocator, RKUI_MEMORY_TAG_TEXT);
            const std::expected<void, Error> shaped =
                (*font)->shape("Settings", 0, 8, true, glyphs);
            loaded = shaped.has_value();
            CHECK(shaped || shaped.error() == Error::out_of_memory);
            Font::destroy(*font);
        } else {
            CHECK(font.error() == Error::out_of_memory);
        }
        TextEngine::destroy(*engine);
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(counting.errors() == 0);
    return loaded;
}

} // namespace

TEST_CASE("a font that fails at each allocation gives out of memory and no leak") {
    const std::string bytes = read_browser_file("fonts/NotoSans-Regular.ttf");
    REQUIRE(!bytes.empty());
    bool loaded = false;
    for (std::size_t allowed = 0; !loaded && allowed < 1000; ++allowed) {
        loaded = load_and_shape(bytes, allowed);
    }
    CHECK(loaded);
}
