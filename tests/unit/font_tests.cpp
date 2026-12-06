#include "browser_boxes.hpp"
#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"
#include "text/font.hpp"
#include "text/glyph_atlas.hpp"
#include "text/memory.hpp"
#include "text/sdf.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

using rakit::test::CountingAllocator;
using rakit::test::FakeTextures;
using rakit::test::read_browser_file;
using rakit::ui::Array;
using rakit::ui::AtlasGlyph;
using rakit::ui::EdgeCrossing;
using rakit::ui::Error;
using rakit::ui::Font;
using rakit::ui::GlyphAtlas;
using rakit::ui::GlyphImage;
using rakit::ui::HostAllocator;
using rakit::ui::OutlineEdge;
using rakit::ui::OutlineSink;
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

TEST_CASE("an SDF of a square is 255 deep inside, 0 far outside and 128 at its edge") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<OutlineEdge> edges(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<EdgeCrossing> crossings(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<float> distances(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    OutlineSink sink(edges);
    REQUIRE((sink.move_to(0.0F, 0.0F) && sink.line_to(20.0F, 0.0F) && sink.line_to(20.0F, 20.0F) &&
             sink.line_to(0.0F, 20.0F) && sink.close()));
    const std::expected<GlyphImage, Error> image =
        rakit::ui::make_sdf(edges.span(), crossings, distances, pixels);
    REQUIRE(image.has_value());
    // The image has the spread around the square.
    CHECK(image->width == 20U + (2U * rakit::ui::sdf_spread));
    CHECK(image->left == -rakit::ui::sdf_spread);
    CHECK(image->top == 20 + rakit::ui::sdf_spread);
    const std::size_t width = image->width;
    CHECK(pixels[(width * (width / 2)) + (width / 2)] == 255);
    CHECK(pixels[0] == 0);
    // The pixel just inside the left edge: 0.5 px from it.
    const std::size_t row = width / 2;
    const std::size_t inside = (row * width) + rakit::ui::sdf_spread;
    CHECK(pixels[inside] > 128);
    CHECK(pixels[inside] < 150);
    CHECK(pixels[inside - 1] < 128);
}

TEST_CASE("curves of an outline become short edges") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<OutlineEdge> edges(allocator, RKUI_MEMORY_TAG_TEXT);
    OutlineSink sink(edges);
    REQUIRE(sink.move_to(0.0F, 0.0F).has_value());
    REQUIRE(sink.quad_to(10.0F, 20.0F, 20.0F, 0.0F).has_value());
    REQUIRE(sink.cubic_to(20.0F, -20.0F, 0.0F, -20.0F, 0.0F, 0.0F).has_value());
    REQUIRE(sink.close().has_value());
    CHECK(edges.size() > 4);
    // The quadratic curve reaches its top at y = 10.
    float top = 0.0F;
    for (const OutlineEdge& edge : edges.span()) {
        top = std::max({top, edge.y0, edge.y1});
    }
    CHECK(top > 9.9F);
    CHECK(top <= 10.0F);
}

TEST_CASE("the atlas sends each glyph once and makes a new page when one is full") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        constexpr std::uint32_t small_page = 128;
        GlyphAtlas atlas(fixture.allocator, textures.interface(), small_page);
        const std::expected<AtlasGlyph, Error> first = atlas.find(*fixture.font, 36);
        const std::expected<AtlasGlyph, Error> again = atlas.find(*fixture.font, 36);
        CHECK((first && again && first->texture != 0 && first->x == again->x));
        CHECK(textures.updates() == 1);
        // The glyphs of the font fill more than one small page.
        for (std::uint32_t glyph = 1; atlas.page_count() < 2 && glyph < 200; ++glyph) {
            CHECK(atlas.find(*fixture.font, glyph).has_value());
        }
        CHECK(atlas.page_count() == 2);
        CHECK(textures.textures().size() == 2);
        CHECK(textures.errors() == 0);
        atlas.forget(*fixture.font);
        CHECK(atlas.find(*fixture.font, 36).has_value());
    }
    // The atlas destroys its pages with it.
    CHECK(textures.textures().empty());
    CHECK(counting.live_allocations() == 0);
}

namespace {

// Finds the glyphs 1 to count - 1 of a font in an atlas.
bool find_glyphs(GlyphAtlas& atlas, const rakit::ui::Font& font, std::uint32_t count) {
    for (std::uint32_t glyph = 1; glyph < count; ++glyph) {
        if (!atlas.find(font, glyph)) {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("the atlas uses its pages again when no glyph is left") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        constexpr std::uint32_t small_page = 128;
        GlyphAtlas atlas(fixture.allocator, textures.interface(), small_page);
        // A document that loads again forgets its fonts and finds the same
        // glyphs again: the atlas must not grow each time.
        std::size_t pages = 0;
        for (int load = 0; load < 3; ++load) {
            const std::expected<AtlasGlyph, Error> first = atlas.find(*fixture.font, 36);
            REQUIRE(first.has_value());
            CHECK(first->x == 0);
            CHECK(first->y == 0);
            CHECK(find_glyphs(atlas, *fixture.font, 120));
            pages = load == 0 ? atlas.page_count() : pages;
            CHECK(pages > 1);
            CHECK(atlas.page_count() == pages);
            atlas.forget(*fixture.font);
        }
        CHECK(textures.textures().size() == pages);
        CHECK(textures.errors() == 0);
    }
    CHECK(counting.live_allocations() == 0);
}

TEST_CASE("an outline larger than an atlas page gives an empty SDF image at once") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<OutlineEdge> edges(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<EdgeCrossing> crossings(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<float> distances(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    OutlineSink sink(edges);
    // A broken font can give a glyph of millions of px.
    REQUIRE((sink.move_to(0.0F, 0.0F) && sink.line_to(3.0e6F, 0.0F) &&
             sink.line_to(3.0e6F, 3.0e6F) && sink.close()));
    const std::expected<GlyphImage, Error> image =
        rakit::ui::make_sdf(edges.span(), crossings, distances, pixels);
    REQUIRE(image.has_value());
    CHECK(image->width == 0);
    CHECK(pixels.empty());
}
