// Unit tests of the comparison of styles that decides on a new layout.
#include "core/animation.hpp"
#include "core/color.hpp"
#include "core/length.hpp"
#include "core/style.hpp"
#include "rakit_test.hpp"

#include <cstddef>
#include <cstring>

using rakit::ui::Alignment;
using rakit::ui::AspectRatio;
using rakit::ui::Color;
using rakit::ui::Display;
using rakit::ui::GridAutoFlow;
using rakit::ui::GridLine;
using rakit::ui::Length;
using rakit::ui::LengthType;
using rakit::ui::pixels;
using rakit::ui::same_layout;
using rakit::ui::Style;

namespace {

TEST_CASE("two styles with the same values give the same layout when their unused bytes differ") {
    const Style before;
    Style after;
    // A length has an unused byte after its type.
    constexpr std::size_t unused = offsetof(Length, type) + sizeof(LengthType);
    static_assert(unused < offsetof(Length, formula));
    const unsigned char other = 0xA5;
    std::memcpy(reinterpret_cast<unsigned char*>(&after.width) + unused, &other, 1);
    CHECK(same_layout(before, after));
}

TEST_CASE("a value that changes the size of a box does not give the same layout") {
    const Style before;
    Style wide;
    wide.width = pixels(10.0F);
    CHECK(!same_layout(before, wide));

    Style ratio;
    ratio.aspect_ratio = AspectRatio{.width = 16.0F, .height = 9.0F, .has_ratio = true};
    CHECK(!same_layout(before, ratio));

    Style flex;
    flex.display = Display::inline_flex;
    CHECK(!same_layout(before, flex));

    Style grid;
    grid.display = Display::grid;
    CHECK(!same_layout(before, grid));

    Style columns;
    columns.tracks.front() = 1;
    CHECK(!same_layout(before, columns));

    Style flow;
    flow.grid_auto_flow = GridAutoFlow::column;
    CHECK(!same_layout(before, flow));

    Style placed;
    placed.grid_lines.front() = GridLine{.line = 2, .span = 0};
    CHECK(!same_layout(before, placed));

    Style item;
    item.justify_self = Alignment::center;
    CHECK(!same_layout(before, item));

    Style large;
    large.font_size = 20.0F;
    CHECK(!same_layout(before, large));
}

TEST_CASE("a value that changes only the look of a box gives the same layout") {
    const Style before;
    Style after;
    after.background_color = Color{.red = 255, .green = 0, .blue = 0, .alpha = 255};
    after.opacity = 0.5F;
    after.transform_count = 1;
    after.sounds[0] = 1;
    after.background_mix = 1;
    CHECK(same_layout(before, after));
}

} // namespace
