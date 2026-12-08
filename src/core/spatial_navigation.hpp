#pragma once

#include <cstddef>
#include <cstdint>

namespace rakit::ui {

// A direction of spatial navigation.
enum class NavDirection : std::uint8_t {
    up,
    down,
    left,
    right,
};

// A rectangle in viewport coordinates, in CSS px.
struct NavRect {
    float left;
    float top;
    float right;
    float bottom;
};

// The result of NavPicker::best() when no candidate is in the direction.
constexpr std::size_t no_candidate = SIZE_MAX;

// Gives the rectangle that a search in `direction` starts from: the part of
// the focused element `focus` in the viewport, or, when `focus` is null or
// outside the viewport, the edge of the viewport on the other side, as in
// Chrome. For example, down with no focus searches from the top edge.
NavRect search_origin(NavRect viewport, const NavRect* focus, NavDirection direction) noexcept;

// A rectangle in CSS px, rounded to 1/64 px as in the layout of Chrome.
struct NavBox {
    double x;
    double y;
    double width;
    double height;

    [[nodiscard]] double right() const noexcept { return x + width; }
    [[nodiscard]] double bottom() const noexcept { return y + height; }
    [[nodiscard]] bool empty() const noexcept { return width <= 0.0 || height <= 0.0; }
};

// Picks the candidate that focus moves to from `origin` in `direction`, with
// the rules of spatial navigation in Chrome: only candidates in the
// direction and in the viewport, then the smallest distance. The distance
// adds the distance between the nearest edges, the distance on the axis of
// the direction and a weighted distance on the other axis, and removes a
// part for the overlap on the other axis. On equal distances, the first
// candidate wins, but a candidate that holds it wins over it. As in Chrome
// for elements in one paint layer: positioned boxes do not get the priority
// of their own paint layers.
//
// It takes one candidate at a time, in document order, so that the caller
// needs no list.
class NavPicker {
  public:
    NavPicker(NavRect origin, NavDirection direction, NavRect viewport) noexcept;

    // Considers the candidate with the number `index` and the box `box`.
    void consider(std::size_t index, NavRect box) noexcept { consider(index, box, box); }
    // The same, for a candidate that is in view when `reach` meets the
    // viewport: the box of the scroll container that can scroll it into
    // view.
    void consider(std::size_t index, NavRect box, NavRect reach) noexcept;

    // The number of the best candidate, or no_candidate.
    [[nodiscard]] std::size_t best() const noexcept { return best_; }

  private:
    NavBox origin_;
    NavDirection direction_;
    NavBox viewport_;
    std::size_t best_ = no_candidate;
    double best_distance_;
    NavBox best_box_{};
};

} // namespace rakit::ui
