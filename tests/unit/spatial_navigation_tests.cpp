// Unit tests of the spatial navigation picker: boxes and a direction in, the
// chosen box out. The expected choices come from Chrome with the
// --enable-spatial-navigation flag, for the same boxes in normal flow (in
// one grid cell, placed with margins): positioned boxes have their own paint
// layers, and Chrome measures them in another way.
#include "core/spatial_navigation.hpp"
#include "rakit_test.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

using rakit::ui::NavDirection;
using rakit::ui::NavPicker;
using rakit::ui::NavRect;
using rakit::ui::no_candidate;
using rakit::ui::search_origin;

namespace {

// The viewport of headless Chrome with --window-size=800,600 and no scroll
// bars, where the expected picks come from.
constexpr NavRect viewport{.left = 0.0F, .top = 0.0F, .right = 800.0F, .bottom = 457.0F};

constexpr std::size_t no_focus = SIZE_MAX;

// A rectangle from its place and size.
constexpr NavRect rect(float x_position, float y_position, float width, float height) {
    return {
        .left = x_position,
        .top = y_position,
        .right = x_position + width,
        .bottom = y_position + height,
    };
}

// The box that spatial navigation picks from the box at index `focus`, or
// from the edge of the viewport for no_focus.
template <std::size_t Size>
std::size_t pick(std::size_t focus, NavDirection direction,
                 const std::array<NavRect, Size>& boxes) {
    const NavRect origin =
        search_origin(viewport, focus == no_focus ? nullptr : &boxes.at(focus), direction);
    NavPicker picker(origin, direction, viewport);
    for (std::size_t index = 0; index < boxes.size(); ++index) {
        picker.consider(index, boxes.at(index));
    }
    return picker.best();
}

} // namespace

TEST_CASE("down picks the next box of a column") {
    const std::array boxes{rect(10, 10, 200, 40), rect(10, 60, 200, 40), rect(10, 110, 200, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("up picks the box before in a column") {
    const std::array boxes{rect(10, 10, 200, 40), rect(10, 60, 200, 40), rect(10, 110, 200, 40)};
    CHECK(pick(2, NavDirection::up, boxes) == 1);
}

TEST_CASE("right picks the next box of a grid row") {
    const std::array boxes{
        rect(10, 10, 100, 40), rect(120, 10, 100, 40), rect(230, 10, 100, 40),
        rect(10, 60, 100, 40), rect(120, 60, 100, 40), rect(230, 60, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("down picks the box under it in a grid") {
    const std::array boxes{
        rect(10, 10, 100, 40), rect(120, 10, 100, 40), rect(230, 10, 100, 40),
        rect(10, 60, 100, 40), rect(120, 60, 100, 40), rect(230, 60, 100, 40),
    };
    CHECK(pick(1, NavDirection::down, boxes) == 4);
}

TEST_CASE("left at the edge of a grid picks nothing") {
    const std::array boxes{
        rect(10, 10, 100, 40), rect(120, 10, 100, 40), rect(230, 10, 100, 40),
        rect(10, 60, 100, 40), rect(120, 60, 100, 40), rect(230, 60, 100, 40),
    };
    CHECK(pick(3, NavDirection::left, boxes) == no_candidate);
}

TEST_CASE("up picks the box over it in a grid") {
    const std::array boxes{
        rect(10, 10, 100, 40), rect(120, 10, 100, 40), rect(230, 10, 100, 40),
        rect(10, 60, 100, 40), rect(120, 60, 100, 40), rect(230, 60, 100, 40),
    };
    CHECK(pick(5, NavDirection::up, boxes) == 2);
}

TEST_CASE("down prefers a near box to the side over a far box in the column") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 300, 100, 40),
        rect(260, 160, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("down prefers the box in the column when the side box is a bit farther") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 300, 100, 40),
        rect(260, 170, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("right prefers a far box on the row over a near box under the row") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(600, 100, 100, 40),
        rect(420, 150, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("right prefers a near box that overlaps the row") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(600, 100, 100, 40),
        rect(420, 130, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 2);
}

TEST_CASE("left prefers a near box that overlaps the row") {
    const std::array boxes{rect(300, 100, 100, 40), rect(0, 100, 100, 40), rect(180, 130, 100, 40)};
    CHECK(pick(0, NavDirection::left, boxes) == 2);
}

TEST_CASE("down goes into a box that the focus holds before boxes outside") {
    const std::array boxes{
        rect(100, 100, 200, 100),
        rect(100, 205, 200, 40),
        rect(150, 150, 50, 30),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("down leaves a container and does not pick it") {
    const std::array boxes{
        rect(50, 50, 400, 300),
        rect(100, 100, 100, 40),
        rect(100, 400, 100, 40),
    };
    CHECK(pick(1, NavDirection::down, boxes) == 2);
}

TEST_CASE("down picks nothing when only the container of the focus is there") {
    const std::array boxes{rect(50, 50, 400, 300), rect(100, 100, 100, 40)};
    CHECK(pick(1, NavDirection::down, boxes) == no_candidate);
}

TEST_CASE("on equal distances the first box wins") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(450, 200, 100, 40),
        rect(150, 200, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("on equal distances a box that holds the first box wins") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 200, 100, 40),
        rect(100, 200, 100, 80),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("on equal distances a box held by the first box does not win") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 200, 100, 80),
        rect(100, 200, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("a box outside the viewport is not picked") {
    const std::array boxes{rect(100, 100, 100, 40), rect(100, 530, 100, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == no_candidate);
}

TEST_CASE("down prefers a box that overlaps the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(150, 120, 100, 40),
        rect(100, 150, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("up prefers a box that overlaps the focus") {
    const std::array boxes{rect(100, 100, 100, 40), rect(150, 80, 100, 40), rect(100, 40, 100, 40)};
    CHECK(pick(0, NavDirection::up, boxes) == 1);
}

TEST_CASE("right prefers a box that overlaps the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(150, 110, 100, 40),
        rect(205, 100, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("left prefers a box that overlaps the focus") {
    const std::array boxes{
        rect(200, 100, 100, 40),
        rect(150, 110, 100, 40),
        rect(95, 100, 100, 40),
    };
    CHECK(pick(0, NavDirection::left, boxes) == 1);
}

TEST_CASE("down with no focus picks the top box") {
    const std::array boxes{
        rect(300, 300, 100, 40),
        rect(10, 200, 100, 40),
        rect(600, 250, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::down, boxes) == 1);
}

TEST_CASE("up with no focus picks the bottom box") {
    const std::array boxes{
        rect(300, 300, 100, 40),
        rect(10, 200, 100, 40),
        rect(600, 250, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::up, boxes) == 0);
}

TEST_CASE("right with no focus picks the left box") {
    const std::array boxes{
        rect(300, 300, 100, 40),
        rect(10, 200, 100, 40),
        rect(600, 250, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::right, boxes) == 1);
}

TEST_CASE("left with no focus picks the right box") {
    const std::array boxes{
        rect(300, 300, 100, 40),
        rect(10, 200, 100, 40),
        rect(600, 250, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::left, boxes) == 2);
}

TEST_CASE("a focus outside the viewport searches from the edge of the viewport") {
    const std::array boxes{
        rect(300, 300, 100, 40),
        rect(10, 200, 100, 40),
        rect(600, 600, 100, 40),
    };
    CHECK(pick(2, NavDirection::down, boxes) == 1);
}

TEST_CASE("a focus below the viewport searches up from the bottom edge") {
    const std::array boxes{
        rect(100, 490, 100, 60),
        rect(100, 400, 100, 40),
        rect(300, 470, 100, 30),
        rect(400, 300, 100, 40),
    };
    CHECK(pick(0, NavDirection::up, boxes) == 1);
}

TEST_CASE("up adds half the width of a wide focus for a box beside it") {
    const std::array boxes{rect(100, 300, 300, 40), rect(420, 200, 50, 40), rect(100, 100, 50, 40)};
    CHECK(pick(0, NavDirection::up, boxes) == 2);
}

TEST_CASE("fractions of px give the same pick as in Chrome") {
    const std::array boxes{
        rect(10.3F, 10.7F, 100.2F, 40.1F),
        rect(10.6F, 60.9F, 100.4F, 40),
        rect(121.1F, 10.2F, 99.9F, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("positions are cut to 1/64 px before the distances, so a tiny offset still ties") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(450, 200, 100, 40),
        rect(150.004F, 200, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down measures a box that touches a corner of the focus like any other box") {
    const std::array boxes{
        rect(200, 100, 100, 40),
        rect(100, 140, 100, 40),
        rect(200, 150, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("down goes into a box that the focus holds, also at its top edge") {
    const std::array boxes{
        rect(100, 100, 200, 100),
        rect(100, 205, 200, 40),
        rect(150, 100, 50, 30),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("right with no focus searches from 1 px left of the viewport") {
    const std::array boxes{rect(300, 200, 100, 40), rect(-1, 200, 100, 40)};
    CHECK(pick(no_focus, NavDirection::right, boxes) == 1);
}

TEST_CASE("left with no focus searches from 1 px right of the viewport") {
    const std::array boxes{rect(300, 200, 100, 40), rect(701, 200, 100, 40)};
    CHECK(pick(no_focus, NavDirection::left, boxes) == 1);
}

TEST_CASE("down with no focus searches from 1 px above the viewport") {
    const std::array boxes{rect(100, 200, 100, 40), rect(300, -1, 100, 40)};
    CHECK(pick(no_focus, NavDirection::down, boxes) == 1);
}

// Headless Chrome searches up from the bottom of its window, not of its
// viewport, so this expected pick comes from the rule of the other edges.
TEST_CASE("up with no focus searches from 1 px below the viewport") {
    const std::array boxes{rect(100, 200, 100, 40), rect(300, 418, 100, 40)};
    CHECK(pick(no_focus, NavDirection::up, boxes) == 1);
}

TEST_CASE("right counts the distance on its axis twice, so a near box beside the row wins") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(600, 100, 100, 40),
        rect(200, 141, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 2);
}

TEST_CASE("down counts the distance on its axis twice, so a near box beside the column wins") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 200, 100, 40),
        rect(201, 140, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("a focus partly outside the viewport searches from its visible part") {
    const std::array boxes{rect(-60, 100, 100, 40), rect(45, 150, 100, 40), rect(0, 190, 40, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("right measures the gap to a box below the row from the bottom edge") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(600, 100, 100, 40),
        rect(220, 150, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("right measures the gap to a box above the row from the top edge") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(600, 100, 100, 40),
        rect(220, 50, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("right prefers a box on the row to a box at the same distance that overlaps less") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(420, 130, 100, 40),
        rect(420, 100, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 2);
}

TEST_CASE("down prefers a box in the column to a box at the same distance that overlaps less") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(160, 160, 100, 40),
        rect(100, 160, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("a box that only touches the bottom edge is not on the row") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(150, 140, 100, 40),
        rect(180, 110, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 2);
}

TEST_CASE("down measures a box that overlaps the focus from the bottom edge of the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 135, 100, 40),
        rect(100, 110, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("a box that only touches the right edge is not in the column") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(200, 120, 100, 40),
        rect(130, 130, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("right prefers a box on the row to a box that overlaps the top of the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(180, 100, 100, 40),
        rect(150, 80, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("right prefers a box on the row to a box that overlaps the bottom of the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(180, 100, 100, 40),
        rect(150, 120, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE("down prefers a box in the column to a box that overlaps the left of the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 135, 100, 40),
        rect(80, 120, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down prefers a box in the column to a box that overlaps the right of the focus") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 135, 100, 40),
        rect(120, 120, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down prefers a box under the focus to a box that overlaps its bottom edge") {
    const std::array boxes{rect(0, 0, 200, 100), rect(150, 90, 50, 50), rect(0, 100, 200, 30)};
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("down from a container prefers the widest box in it") {
    const std::array boxes{rect(0, 0, 300, 200), rect(20, 20, 100, 40), rect(20, 80, 260, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

TEST_CASE("down from a container prefers the box nearest to its top when it is wide too") {
    const std::array boxes{rect(0, 0, 300, 200), rect(20, 60, 260, 40), rect(20, 20, 100, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down with no focus gives no priority to a box that crosses the top edge") {
    const std::array boxes{rect(0, 1, 800, 40), rect(100, -1, 100, 40)};
    CHECK(pick(no_focus, NavDirection::down, boxes) == 0);
}

TEST_CASE("right with no focus gives no priority to a box that crosses the left edge") {
    const std::array boxes{rect(0, 0, 40, 400), rect(-1, 100, 100, 40)};
    CHECK(pick(no_focus, NavDirection::right, boxes) == 0);
}

TEST_CASE("right prefers a near box that overlaps the top of the focus to a far box on the row") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(150, 80, 100, 40),
        rect(400, 100, 100, 40),
    };
    CHECK(pick(0, NavDirection::right, boxes) == 1);
}

TEST_CASE(
    "down prefers a near box that overlaps the left of the focus to a far box in the column") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(80, 120, 100, 40),
        rect(100, 400, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down picks a box that overlaps the focus and touches only its right edge") {
    const std::array boxes{rect(100, 100, 100, 40), rect(200, 120, 100, 40)};
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("positions are cut down to 1/64 px as in Chrome, not rounded up") {
    const std::array boxes{
        rect(300, 100, 100, 40),
        rect(450, 200, 100, 40),
        rect(150.012F, 200, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 1);
}

TEST_CASE("down prefers a box with no gap to a box with a gap of half a px") {
    const std::array boxes{
        rect(100, 100, 100, 40),
        rect(100, 140.5F, 100, 40),
        rect(100, 140, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}

// Chrome keeps layout positions in 32-bit units of 1/64 px; a position
// past that range stops at its end.
TEST_CASE("a box that starts far outside the layout range is cut to the range") {
    const std::array boxes{
        NavRect{.left = -1.0e30F, .top = 100.0F, .right = 100.0F, .bottom = 140.0F},
        rect(300, 100, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::right, boxes) == 1);
}

TEST_CASE("a box with a position that is not a number starts at 0") {
    const std::array boxes{
        NavRect{
            .left = std::numeric_limits<float>::quiet_NaN(),
            .top = 100.0F,
            .right = 100.0F,
            .bottom = 140.0F,
        },
        rect(300, 100, 100, 40),
    };
    CHECK(pick(no_focus, NavDirection::right, boxes) == 0);
}

// The two distances differ by 0.011 px, so the root of the gap must be
// exact.
TEST_CASE("down prefers a diagonal box that is 0.011 px nearer than a box in the column") {
    const std::array boxes{
        rect(0, 0, 100, 40),
        rect(0, 158.71875F, 100, 40),
        rect(130, 70, 100, 40),
    };
    CHECK(pick(0, NavDirection::down, boxes) == 2);
}
