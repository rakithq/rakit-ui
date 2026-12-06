// The rules and the constants come from spatial navigation in Chrome
// (third_party/blink/renderer/core/page/spatial_navigation.cc), so that
// focus moves as in a browser with spatial navigation on. Chrome also gives
// a priority to pop-ups in their own paint layer, skips candidates that
// other elements hide and searches in scroll containers; the library has no
// paint layers and no scrolling yet.
#include "core/spatial_navigation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>

namespace rakit::ui {

namespace {

using Box = NavBox;

double to_layout_unit(float value) noexcept {
    constexpr double units_per_px = 64.0;
    return std::round(static_cast<double>(value) * units_per_px) / units_per_px;
}

Box to_box(NavRect rect) noexcept {
    const double left = to_layout_unit(rect.left);
    const double top = to_layout_unit(rect.top);
    return {
        .x = left,
        .y = top,
        .width = to_layout_unit(rect.right) - left,
        .height = to_layout_unit(rect.bottom) - top,
    };
}

NavRect to_rect(const Box& box) noexcept {
    return {
        .left = static_cast<float>(box.x),
        .top = static_cast<float>(box.y),
        .right = static_cast<float>(box.right()),
        .bottom = static_cast<float>(box.bottom()),
    };
}

// The common part of two boxes, or an empty box.
Box intersection(const Box& first, const Box& second) noexcept {
    const double left = std::max(first.x, second.x);
    const double top = std::max(first.y, second.y);
    const double right = std::min(first.right(), second.right());
    const double bottom = std::min(first.bottom(), second.bottom());
    if (left >= right || top >= bottom) {
        return {.x = 0.0, .y = 0.0, .width = 0.0, .height = 0.0};
    }
    return {.x = left, .y = top, .width = right - left, .height = bottom - top};
}

// True when the boxes overlap or touch.
bool touches(const Box& first, const Box& second) noexcept {
    return first.x <= second.right() && second.x <= first.right() && first.y <= second.bottom() &&
           second.y <= first.bottom();
}

bool holds(const Box& outer, const Box& inner) noexcept {
    return outer.x <= inner.x && inner.right() <= outer.right() && outer.y <= inner.y &&
           inner.bottom() <= outer.bottom();
}

// True when `first` is below `second`. Of two boxes that overlap, the one
// with the lower top edge is below.
bool below(const Box& first, const Box& second) noexcept {
    return first.y >= second.bottom() || (first.y > second.y && touches(first, second));
}

bool above(const Box& first, const Box& second) noexcept {
    return first.bottom() <= second.y ||
           (first.bottom() < second.bottom() && touches(first, second));
}

bool right_of(const Box& first, const Box& second) noexcept {
    return first.x >= second.right() || (first.x > second.x && touches(first, second));
}

bool left_of(const Box& first, const Box& second) noexcept {
    return first.right() <= second.x || (first.right() < second.right() && touches(first, second));
}

bool is_horizontal(NavDirection direction) noexcept {
    return direction == NavDirection::left || direction == NavDirection::right;
}

bool is_in_direction(NavDirection direction, const Box& origin, const Box& candidate) noexcept {
    // Focus leaves a box that holds the origin, so that it cannot stay in
    // the container, and goes into a box that the origin holds.
    if (holds(candidate, origin)) {
        return false;
    }
    if (holds(origin, candidate)) {
        return true;
    }
    switch (direction) {
    case NavDirection::up:
        return above(candidate, origin);
    case NavDirection::down:
        return below(candidate, origin);
    case NavDirection::left:
        return left_of(candidate, origin);
    case NavDirection::right:
        return right_of(candidate, origin);
    }
    return false;
}

// A box with no size on the edge of `box` that comes first in `direction`,
// 1 px outside it. For example, down gives the top edge.
Box opposite_edge(NavDirection direction, Box box) noexcept {
    switch (direction) {
    case NavDirection::left:
        box.x = box.right() + 1.0;
        box.width = 0.0;
        break;
    case NavDirection::right:
        box.x -= 1.0;
        box.width = 0.0;
        break;
    case NavDirection::down:
        box.y -= 1.0;
        box.height = 0.0;
        break;
    case NavDirection::up:
        box.y = box.bottom() + 1.0;
        box.height = 0.0;
        break;
    }
    return box;
}

// The size of the overlap of the two boxes on the axis across `direction`.
double projected_overlap(NavDirection direction, Box origin, Box candidate) noexcept {
    if (is_horizontal(direction)) {
        origin.width = 1.0;
        candidate.x = origin.x;
        return intersection(origin, candidate).height;
    }
    origin.height = 1.0;
    candidate.y = origin.y;
    return intersection(origin, candidate).width;
}

double alignment(NavDirection direction, const Box& origin, const Box& candidate) noexcept {
    constexpr double weight = 5.0;
    // The origin always has a size on this axis: a focus with no size is
    // outside the viewport, and an edge of the viewport has its size.
    const double size = is_horizontal(direction) ? origin.height : origin.width;
    return weight * projected_overlap(direction, origin, candidate) / size;
}

// A point on the edge of each box, so that the line between them is the
// shortest path from the origin to the candidate in the direction.
struct EdgePoints {
    double exit_x = 0.0;
    double exit_y = 0.0;
    double entry_x = 0.0;
    double entry_y = 0.0;
};

EdgePoints edge_points(NavDirection direction, const Box& origin, const Box& candidate) noexcept {
    // A candidate in the direction never starts before the exit edge, also
    // when it overlaps: then the origin is the edge on the other side.
    EdgePoints points;
    switch (direction) {
    case NavDirection::left:
        points.exit_x = origin.x;
        points.entry_x = candidate.right();
        break;
    case NavDirection::up:
        points.exit_y = origin.y;
        points.entry_y = candidate.bottom();
        break;
    case NavDirection::right:
        points.exit_x = origin.right();
        points.entry_x = candidate.x;
        break;
    case NavDirection::down:
        points.exit_y = origin.bottom();
        points.entry_y = candidate.y;
        break;
    }
    // On the other axis, a candidate that overlaps the origin there has no
    // distance: the points stay at zero. A candidate beyond the origin on
    // that axis never touches it, because the distance to a candidate that
    // touches starts at the edge on the other side.
    if (is_horizontal(direction)) {
        if (below(origin, candidate)) {
            points.exit_y = origin.y;
            points.entry_y = candidate.bottom();
        } else if (below(candidate, origin)) {
            points.exit_y = origin.bottom();
            points.entry_y = candidate.y;
        }
    } else {
        if (right_of(origin, candidate)) {
            points.exit_x = origin.x;
            points.entry_x = candidate.right();
        } else if (right_of(candidate, origin)) {
            points.exit_x = origin.right();
            points.entry_x = candidate.x;
        }
    }
    return points;
}

constexpr double max_distance = std::numeric_limits<double>::max();
// A distance below all real distances, for candidates that overlap the
// origin. It is a small number, so that the distance added to it stays
// exact.
constexpr double overlap_priority = static_cast<double>(std::numeric_limits<int>::lowest()) / 4.0;

double distance(NavDirection direction, Box origin, const Box& candidate) noexcept {
    if (!is_in_direction(direction, origin, candidate)) {
        return max_distance;
    }
    double result = 0.0;
    if (touches(origin, candidate)) {
        // The distance to a candidate that overlaps starts at the edge of
        // the origin on the other side.
        result = overlap_priority;
        origin = opposite_edge(direction, origin);
    }
    const EdgePoints points = edge_points(direction, origin, candidate);
    const double x_axis = std::abs(points.exit_x - points.entry_x);
    const double y_axis = std::abs(points.exit_y - points.entry_y);
    result += std::sqrt((x_axis * x_axis) + (y_axis * y_axis));

    // A candidate that is not on the same row or column gets a bias of half
    // the size of the origin. Left and right have a larger weight, so that
    // focus stays on a row.
    constexpr double left_right_weight = 30.0;
    constexpr double up_down_weight = 2.0;
    if (is_horizontal(direction)) {
        const bool aligned = origin.bottom() > candidate.y && origin.y < candidate.bottom();
        const double bias = aligned ? 0.0 : std::trunc(origin.height / 2.0);
        result += x_axis + ((y_axis + bias) * left_right_weight);
    } else {
        const bool aligned = origin.right() > candidate.x && origin.x < candidate.right();
        const double bias = aligned ? 0.0 : std::trunc(origin.width / 2.0);
        result += y_axis + ((x_axis + bias) * up_down_weight);
    }
    return result - alignment(direction, origin, candidate);
}

} // namespace

NavRect search_origin(NavRect viewport, const NavRect* focus, NavDirection direction) noexcept {
    const Box view = to_box(viewport);
    if (focus != nullptr) {
        const Box visible = intersection(to_box(*focus), view);
        if (!visible.empty()) {
            return to_rect(visible);
        }
    }
    return to_rect(opposite_edge(direction, view));
}

NavPicker::NavPicker(NavRect origin, NavDirection direction, NavRect viewport) noexcept
    : origin_(to_box(origin)), direction_(direction), viewport_(to_box(viewport)),
      best_distance_(max_distance) {}

void NavPicker::consider(std::size_t index, NavRect box) noexcept {
    const Box candidate = to_box(box);
    // A candidate outside the viewport cannot get focus.
    if (intersection(candidate, viewport_).empty()) {
        return;
    }
    const double candidate_distance = distance(direction_, origin_, candidate);
    if (candidate_distance == max_distance) {
        return;
    }
    // On a tie, a container wins over the candidate in it, because focus
    // goes from the outside in.
    const bool tie =
        std::abs(candidate_distance - best_distance_) < std::numeric_limits<double>::epsilon() &&
        holds(candidate, best_box_);
    if (candidate_distance < best_distance_ || tie) {
        best_ = index;
        best_distance_ = candidate_distance;
        best_box_ = candidate;
    }
}

std::size_t pick_candidate(NavRect origin, NavDirection direction,
                           std::span<const NavRect> candidates, NavRect viewport) noexcept {
    NavPicker picker(origin, direction, viewport);
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        picker.consider(index, candidates[index]);
    }
    return picker.best();
}

} // namespace rakit::ui
