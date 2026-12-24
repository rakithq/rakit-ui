#include "browser_boxes.hpp"
#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_test.hpp"
#include "rakit_ui.h"
#include "test_host.hpp"
#include "text/coverage.hpp"
#include "text/font.hpp"
#include "text/glyph_atlas.hpp"
#include "text/memory.hpp"
#include "text/sdf.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using rakit::test::CountingAllocator;
using rakit::test::FakeTextures;
using rakit::test::read_browser_file;
using rakit::ui::Array;
using rakit::ui::AtlasGlyph;
using rakit::ui::EdgeCrossing;
using rakit::ui::Error;
using rakit::ui::Font;
using rakit::ui::GlyphAtlas;
using rakit::ui::GlyphForm;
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

TEST_CASE("a coverage glyph image has the size of the font in px") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    const std::uint32_t glyph = fixture.font->glyph_of(U'l');
    const std::expected<GlyphImage, Error> small =
        fixture.font->render_coverage(glyph, 14.0F, 0.0F, false, pixels);
    REQUIRE(small.has_value());
    // "l" is about 0.76 em high: about 11 px at 14 px per em.
    CHECK(small->height >= 10);
    CHECK(small->height <= 12);
    CHECK(small->top >= 10);
    CHECK(small->top <= 12);
    REQUIRE(pixels.size() == std::size_t{small->width} * small->height);
    const std::expected<GlyphImage, Error> large =
        fixture.font->render_coverage(glyph, 28.0F, 0.0F, false, pixels);
    REQUIRE(large.has_value());
    CHECK(large->height >= (2 * small->height) - 2);
    CHECK(large->height <= (2 * small->height) + 2);
    const std::expected<GlyphImage, Error> space =
        fixture.font->render_coverage(fixture.font->glyph_of(U' '), 14.0F, 0.0F, false, pixels);
    REQUIRE(space.has_value());
    CHECK(space->width == 0);
}

namespace {

// The largest value in row `row` of a coverage image.
unsigned char row_maximum(const Array<unsigned char>& pixels, const GlyphImage& image,
                          std::size_t row) {
    unsigned char maximum = 0;
    for (std::size_t column = 0; column < image.width; ++column) {
        maximum = std::max(maximum, pixels[(row * image.width) + column]);
    }
    return maximum;
}

} // namespace

TEST_CASE("light hinting puts the top and bottom bars of z on whole px, with FreeType only") {
    CountingAllocator counting;
    const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(fixture.font != nullptr);
    Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    const std::uint32_t glyph = fixture.font->glyph_of(U'z');
    // The x height of Noto Sans is 0.536 em: 7.5 px at 14 px per em, so with
    // no hinting the top bar covers only part of its top row.
    const std::expected<GlyphImage, Error> plain =
        fixture.font->render_coverage(glyph, 14.0F, 0.0F, false, pixels);
    REQUIRE((plain.has_value() && plain->height > 2));
    CHECK(row_maximum(pixels, *plain, 0) < 200);
    const std::expected<GlyphImage, Error> hinted =
        fixture.font->render_coverage(glyph, 14.0F, 0.0F, true, pixels);
    REQUIRE((hinted.has_value() && hinted->height > 2));
#ifdef RAKIT_UI_TEST_HINTING
    CHECK(row_maximum(pixels, *hinted, 0) >= 250);
    CHECK(row_maximum(pixels, *hinted, hinted->height - 1) >= 250);
    CHECK(hinted->top - static_cast<std::int32_t>(hinted->height) == 0);
#else
    // stb_truetype gives no hinting.
    CHECK(row_maximum(pixels, *hinted, 0) < 200);
#endif
    // Hinting does not change the width of the glyph much: only the
    // vertical places move.
    CHECK(hinted->width >= plain->width - 1);
    CHECK(hinted->width <= plain->width + 1);
}

namespace {

// Makes hinted coverage images of a letter, a digit, the .notdef glyph of a
// character that the font does not have, and one more letter, with an
// allocator that fails after `allowed` allocations. Gives true when all
// images were made.
bool render_hinted_with_failures(std::size_t allowed) {
    CountingAllocator counting;
    bool made = true;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        if (fixture.font == nullptr) {
            CHECK(false);
            return true;
        }
        Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
        counting.fail_after(allowed);
        for (const char32_t character : {U'a', U'1', U'\u0434', U'b'}) {
            const std::expected<GlyphImage, Error> image = fixture.font->render_coverage(
                fixture.font->glyph_of(character), 14.0F, 0.0F, true, pixels);
            CHECK((image || image.error() == Error::out_of_memory));
            made = made && image.has_value();
        }
        counting.fail_after(SIZE_MAX);
    }
    CHECK(counting.live_allocations() == 0);
    CHECK(counting.errors() == 0);
    return made;
}

} // namespace

TEST_CASE("hinted coverage images give out of memory and no leak at each allocation") {
    bool made = false;
    for (std::size_t allowed = 0; !made && allowed < 2000; ++allowed) {
        made = render_hinted_with_failures(allowed);
    }
    CHECK(made);
}

namespace {

// The hinted coverage image of "z" at 14 px.
std::expected<std::vector<unsigned char>, Error> hinted_z(const FontFixture& fixture) {
    Array<unsigned char> pixels(fixture.allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> image =
        fixture.font->render_coverage(fixture.font->glyph_of(U'z'), 14.0F, 0.0F, true, pixels);
    if (!image) {
        return std::unexpected(image.error());
    }
    return std::vector<unsigned char>(pixels.data(), pixels.data() + pixels.size());
}

} // namespace

TEST_CASE("a hinted image after out of memory is the same as with no failure") {
    CountingAllocator clean_counting;
    const FontFixture clean(clean_counting, "fonts/NotoSans-Regular.ttf");
    REQUIRE(clean.font != nullptr);
    const std::expected<std::vector<unsigned char>, Error> wanted = hinted_z(clean);
    REQUIRE(wanted.has_value());
    bool made = false;
    for (std::size_t allowed = 0; !made && allowed < 2000; ++allowed) {
        CountingAllocator counting;
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        counting.fail_after(allowed);
        made = hinted_z(fixture).has_value();
        counting.fail_after(SIZE_MAX);
        // The auto-hinter must not keep the data of a style that it made
        // only in part.
        const std::expected<std::vector<unsigned char>, Error> again = hinted_z(fixture);
        CHECK((again && *again == *wanted));
    }
    CHECK(made);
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
            // The first SDF image is at the bottom left of the page.
            CHECK(first->x == 0);
            CHECK(first->y + first->height == small_page);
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

TEST_CASE("the atlas keeps one coverage image for each size and subpixel step") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        GlyphAtlas atlas(fixture.allocator, textures.interface());
        const std::uint32_t glyph = fixture.font->glyph_of(U'o');
        constexpr std::uint32_t size_14 = 14 * 64;
        const GlyphForm first_form{.size = size_14, .step = 0};
        const std::expected<AtlasGlyph, Error> first = atlas.find(*fixture.font, glyph, first_form);
        const std::expected<AtlasGlyph, Error> again = atlas.find(*fixture.font, glyph, first_form);
        REQUIRE((first && again));
        CHECK((first->texture != 0 && first->x == again->x && first->y == again->y));
        CHECK(textures.updates() == 1);
        // "o" is about 0.55 em wide: 8 px at 14 px per em.
        CHECK(first->width >= 7);
        CHECK(first->width <= 10);
        const std::expected<AtlasGlyph, Error> moved =
            atlas.find(*fixture.font, glyph, GlyphForm{.size = size_14, .step = 2});
        const std::expected<AtlasGlyph, Error> larger =
            atlas.find(*fixture.font, glyph, GlyphForm{.size = 2 * size_14, .step = 0});
        const std::expected<AtlasGlyph, Error> sdf = atlas.find(*fixture.font, glyph);
        REQUIRE((moved && larger && sdf));
        CHECK(textures.updates() == 4);
        CHECK(moved->x != first->x);
        CHECK(larger->width > first->width);
        CHECK(sdf->width > larger->width);
        CHECK(textures.errors() == 0);
    }
    CHECK(counting.live_allocations() == 0);
}

namespace {

// Finds images of `glyph` at more and more sizes until the atlas is full,
// as for text sized in vw while a window changes its width. Gives the next
// size after the last one.
std::uint32_t fill_atlas(GlyphAtlas& atlas, const rakit::ui::Font& font, std::uint32_t glyph) {
    std::uint32_t size = 10 * 64;
    while (!atlas.full() && size < 32 * 64) {
        CHECK(atlas.find(font, glyph, GlyphForm{.size = size, .step = 0}).has_value());
        size += 8;
    }
    return size;
}

} // namespace

TEST_CASE("a full atlas makes no page past its budget, and starts again after clear") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        constexpr std::uint32_t small_page = 64;
        constexpr std::size_t budget = 2;
        GlyphAtlas atlas(fixture.allocator, textures.interface(), small_page, budget);
        const std::uint32_t glyph = fixture.font->glyph_of(U'o');
        const std::uint32_t size = fill_atlas(atlas, *fixture.font, glyph);
        REQUIRE(atlas.full());
        CHECK(atlas.page_count() == budget);
        // A glyph that did not fit has no image, and the atlas does not keep
        // that: after clear, it gets an image.
        const GlyphForm last{.size = size - 8, .step = 0};
        const std::expected<AtlasGlyph, Error> missing = atlas.find(*fixture.font, glyph, last);
        REQUIRE(missing.has_value());
        CHECK(missing->texture == 0);
        atlas.clear();
        CHECK(!atlas.full());
        const std::expected<AtlasGlyph, Error> again = atlas.find(*fixture.font, glyph, last);
        REQUIRE(again.has_value());
        CHECK(again->texture != 0);
        CHECK(again->x == 0);
        CHECK(again->y == 0);
        CHECK(atlas.page_count() == budget);
        CHECK(textures.errors() == 0);
    }
    CHECK(textures.textures().empty());
    CHECK(counting.live_allocations() == 0);
}

namespace {

// Finds the SDF image and a coverage image of `count` glyphs of `font` from
// glyph `first`, in turns. Gives their places.
std::vector<AtlasGlyph> fill_with_both_forms(GlyphAtlas& atlas, const rakit::ui::Font& font,
                                             std::uint32_t first, std::uint32_t count) {
    std::vector<AtlasGlyph> places;
    for (std::uint32_t glyph = first; glyph < first + count; ++glyph) {
        for (const GlyphForm form : {GlyphForm(), GlyphForm{.size = 20 * 64, .step = 0}}) {
            const std::expected<AtlasGlyph, Error> place = atlas.find(font, glyph, form);
            CHECK(place.has_value());
            if (place && place->texture != 0) {
                places.push_back(*place);
            }
        }
    }
    return places;
}

// The number of pixels that are not 0 and are in no image of `places`, in
// the textures with an image.
std::size_t pixels_outside(const FakeTextures& textures, const std::vector<AtlasGlyph>& places) {
    std::size_t count = 0;
    for (const auto& [handle, texture] : textures.textures()) {
        if (std::ranges::count(places, handle, &AtlasGlyph::texture) == 0) {
            continue;
        }
        std::vector<unsigned char> pixels = texture.pixels;
        for (const AtlasGlyph& place : places) {
            if (place.texture != handle) {
                continue;
            }
            for (std::size_t row = place.y; row < place.y + place.height; ++row) {
                const std::size_t start = (row * texture.width) + place.x;
                std::fill_n(pixels.begin() + static_cast<std::ptrdiff_t>(start), place.width,
                            static_cast<unsigned char>(0));
            }
        }
        count += pixels.size() - static_cast<std::size_t>(std::ranges::count(pixels, 0));
    }
    return count;
}

} // namespace

TEST_CASE("a page that the atlas uses again has no old pixels between its images") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        constexpr std::uint32_t small_page = 256;
        GlyphAtlas atlas(fixture.allocator, textures.interface(), small_page);
        const std::vector<AtlasGlyph> old = fill_with_both_forms(atlas, *fixture.font, 1, 120);
        CHECK(atlas.page_count() > 1);
        CHECK(pixels_outside(textures, old) == 0);

        // The other glyphs have other sizes, so their gaps have other places.
        atlas.clear();
        const std::vector<AtlasGlyph> after_clear =
            fill_with_both_forms(atlas, *fixture.font, 30, 120);
        CHECK(pixels_outside(textures, after_clear) == 0);

        atlas.forget(*fixture.font);
        const std::vector<AtlasGlyph> after_forget =
            fill_with_both_forms(atlas, *fixture.font, 60, 120);
        CHECK(pixels_outside(textures, after_forget) == 0);
        CHECK(textures.errors() == 0);
    }
    CHECK(counting.live_allocations() == 0);
}

namespace {

// The fewest empty rows between a coverage image and an SDF image below it on
// the same page. An SDF image that is not below gives 0.
std::uint32_t fewest_rows_between(const std::vector<AtlasGlyph>& coverage,
                                  const std::vector<AtlasGlyph>& sdf) {
    std::uint32_t fewest = std::numeric_limits<std::uint32_t>::max();
    for (const AtlasGlyph& large : sdf) {
        for (const AtlasGlyph& small : coverage) {
            if (large.texture != 0 && large.texture == small.texture) {
                const std::uint32_t end = small.y + small.height;
                fewest = std::min(fewest, large.y > end ? large.y - end : 0);
            }
        }
    }
    return fewest;
}

} // namespace

TEST_CASE("a full page keeps its SDF images away from its coverage images") {
    CountingAllocator counting;
    FakeTextures textures;
    {
        const FontFixture fixture(counting, "fonts/NotoSans-Regular.ttf");
        REQUIRE(fixture.font != nullptr);
        constexpr std::uint32_t small_page = 256;
        GlyphAtlas atlas(fixture.allocator, textures.interface(), small_page);
        std::vector<AtlasGlyph> coverage;
        std::vector<AtlasGlyph> sdf;
        for (std::uint32_t glyph = 1; glyph < 200; ++glyph) {
            const std::expected<AtlasGlyph, Error> large = atlas.find(*fixture.font, glyph);
            const std::expected<AtlasGlyph, Error> small =
                atlas.find(*fixture.font, glyph, GlyphForm{.size = 20 * 64, .step = 0});
            REQUIRE((large && small));
            sdf.push_back(*large);
            coverage.push_back(*small);
        }
        REQUIRE(atlas.page_count() > 1);
        const std::uint32_t rows = fewest_rows_between(coverage, sdf);
        // For text of 4 device px, one screen pixel is 12 px of the page.
        CHECK(rows > 12);
        // The images do meet on a page.
        CHECK(rows < 40);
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

namespace {

// The coverage image of the outline that `draw` gives to a sink.
template <typename Draw>
std::expected<GlyphImage, Error> coverage_of(const HostAllocator& allocator,
                                             Array<unsigned char>& pixels, float x_offset,
                                             Draw draw) {
    Array<OutlineEdge> edges(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<float> cells(allocator, RKUI_MEMORY_TAG_TEXT);
    OutlineSink sink(edges);
    if (!draw(sink) || !sink.close()) {
        return std::unexpected(Error::out_of_memory);
    }
    return rakit::ui::make_coverage(edges.span(), x_offset, cells, pixels);
}

// Adds a rectangle to a sink, counterclockwise (y up) when `clockwise` is
// false.
bool rectangle(OutlineSink& sink, float left, float bottom, float right, float top,
               bool clockwise = false) {
    if (clockwise) {
        return sink.move_to(left, bottom) && sink.line_to(left, top) && sink.line_to(right, top) &&
               sink.line_to(right, bottom) && sink.close();
    }
    return sink.move_to(left, bottom) && sink.line_to(right, bottom) && sink.line_to(right, top) &&
           sink.line_to(left, top) && sink.close();
}

} // namespace

TEST_CASE("a coverage image of a square on whole px is full inside") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> image =
        coverage_of(allocator, pixels, 0.0F,
                    [](OutlineSink& sink) { return rectangle(sink, 1.0F, -1.0F, 3.0F, 2.0F); });
    REQUIRE(image.has_value());
    CHECK(image->width == 2);
    CHECK(image->height == 3);
    CHECK(image->left == 1);
    CHECK(image->top == 2);
    REQUIRE(pixels.size() == 6);
    CHECK(std::ranges::all_of(pixels.span(), [](unsigned char value) { return value == 255; }));
}

TEST_CASE("a coverage image gives each pixel the part of its area in the outline") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    // From x = 0.5 to 2.5 and from y = 0 to 1.25: half of the first and last
    // columns, and a quarter of the top row.
    const std::expected<GlyphImage, Error> image =
        coverage_of(allocator, pixels, 0.0F,
                    [](OutlineSink& sink) { return rectangle(sink, 0.5F, 0.0F, 2.5F, 1.25F); });
    REQUIRE(image.has_value());
    REQUIRE(image->width == 3);
    REQUIRE(image->height == 2);
    CHECK(image->left == 0);
    CHECK(image->top == 2);
    CHECK(pixels[0] == 32);
    CHECK(pixels[1] == 64);
    CHECK(pixels[2] == 32);
    CHECK(pixels[3] == 128);
    CHECK(pixels[4] == 255);
    CHECK(pixels[5] == 128);
}

TEST_CASE("a coverage image moves right by the x offset") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> image =
        coverage_of(allocator, pixels, 0.25F,
                    [](OutlineSink& sink) { return rectangle(sink, 0.0F, 0.0F, 2.0F, 1.0F); });
    REQUIRE(image.has_value());
    REQUIRE(image->width == 3);
    REQUIRE(image->height == 1);
    CHECK(image->left == 0);
    CHECK(pixels[0] == 191);
    CHECK(pixels[1] == 255);
    CHECK(pixels[2] == 64);
}

TEST_CASE("a coverage image fills by the non-zero rule") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    // Two squares in the same direction overlap in the middle column, and a
    // square in the other direction makes a hole in the right one.
    const std::expected<GlyphImage, Error> image =
        coverage_of(allocator, pixels, 0.0F, [](OutlineSink& sink) {
            return rectangle(sink, 0.0F, 0.0F, 2.0F, 1.0F) &&
                   rectangle(sink, 1.0F, 0.0F, 4.0F, 1.0F) &&
                   rectangle(sink, 3.0F, 0.0F, 4.0F, 1.0F, true);
        });
    REQUIRE(image.has_value());
    REQUIRE(image->width == 4);
    CHECK(pixels[0] == 255);
    CHECK(pixels[1] == 255);
    CHECK(pixels[2] == 255);
    CHECK(pixels[3] == 0);
}

TEST_CASE("a coverage image of no outline or a too large outline is empty") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> empty =
        coverage_of(allocator, pixels, 0.0F, [](OutlineSink& /*sink*/) { return true; });
    REQUIRE(empty.has_value());
    CHECK(empty->width == 0);
    CHECK(empty->height == 0);
    const std::expected<GlyphImage, Error> large =
        coverage_of(allocator, pixels, 0.0F,
                    [](OutlineSink& sink) { return rectangle(sink, 0.0F, 0.0F, 3.0e6F, 3.0e6F); });
    REQUIRE(large.has_value());
    CHECK(large->width == 0);
    CHECK(pixels.empty());
}

TEST_CASE("a coverage image gives out of memory when the host has none") {
    CountingAllocator counting;
    const HostAllocator allocator(counting.interface());
    Array<OutlineEdge> edges(allocator, RKUI_MEMORY_TAG_TEXT);
    OutlineSink sink(edges);
    REQUIRE(rectangle(sink, 0.0F, 0.0F, 8.0F, 8.0F));
    counting.fail_after(0);
    Array<float> cells(allocator, RKUI_MEMORY_TAG_TEXT);
    Array<unsigned char> pixels(allocator, RKUI_MEMORY_TAG_TEXT);
    const std::expected<GlyphImage, Error> image =
        rakit::ui::make_coverage(edges.span(), 0.0F, cells, pixels);
    CHECK((!image && image.error() == Error::out_of_memory));
}
