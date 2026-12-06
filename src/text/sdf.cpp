#include "text/sdf.hpp"

#include "core/array.hpp"
#include "core/error.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>

namespace rakit::ui {
namespace {

// The most short lines for one curve.
constexpr int max_quad_steps = 16;
constexpr int max_cubic_steps = 32;
// The number of steps grows with the square root of how far a curve bends,
// so that each line stays within about 0.1 px of the curve.
constexpr float steps_per_bend = 3.0F;

int steps_for(float bend, int max_steps) noexcept {
    const auto steps = 1 + static_cast<int>(std::sqrt(bend) * steps_per_bend);
    return std::min(steps, max_steps);
}

// The squared distance from a point to an edge.
float squared_distance(const OutlineEdge& edge, float x_position, float y_position) noexcept {
    const float edge_x = edge.x1 - edge.x0;
    const float edge_y = edge.y1 - edge.y0;
    const float length = (edge_x * edge_x) + (edge_y * edge_y);
    float along = 0.0F;
    if (length > 0.0F) {
        along = std::clamp((((x_position - edge.x0) * edge_x) + ((y_position - edge.y0) * edge_y)) /
                               length,
                           0.0F, 1.0F);
    }
    const float near_x = edge.x0 + (along * edge_x) - x_position;
    const float near_y = edge.y0 + (along * edge_y) - y_position;
    return (near_x * near_x) + (near_y * near_y);
}

} // namespace

std::expected<void, Error> OutlineSink::move_to(float x_position, float y_position) noexcept {
    if (const std::expected<void, Error> closed = close(); !closed) {
        return closed;
    }
    start_x_ = x_position;
    start_y_ = y_position;
    x_ = x_position;
    y_ = y_position;
    open_ = true;
    return {};
}

std::expected<void, Error> OutlineSink::line_to(float x_position, float y_position) noexcept {
    if (x_position == x_ && y_position == y_) {
        return {};
    }
    const std::expected<void, Error> added =
        edges_->push_back(OutlineEdge{.x0 = x_, .y0 = y_, .x1 = x_position, .y1 = y_position});
    x_ = x_position;
    y_ = y_position;
    return added;
}

std::expected<void, Error> OutlineSink::quad_to(float control_x, float control_y, float x_position,
                                                float y_position) noexcept {
    const float start_x = x_;
    const float start_y = y_;
    const float bend = std::abs(start_x - (2.0F * control_x) + x_position) +
                       std::abs(start_y - (2.0F * control_y) + y_position);
    const int steps = steps_for(bend, max_quad_steps);
    for (int step = 1; step <= steps; ++step) {
        const float amount = static_cast<float>(step) / static_cast<float>(steps);
        const float rest = 1.0F - amount;
        const float point_x = (rest * rest * start_x) + (2.0F * rest * amount * control_x) +
                              (amount * amount * x_position);
        const float point_y = (rest * rest * start_y) + (2.0F * rest * amount * control_y) +
                              (amount * amount * y_position);
        if (const std::expected<void, Error> added = line_to(point_x, point_y); !added) {
            return added;
        }
    }
    return {};
}

std::expected<void, Error> OutlineSink::cubic_to(float control1_x, float control1_y,
                                                 float control2_x, float control2_y,
                                                 float x_position, float y_position) noexcept {
    const float start_x = x_;
    const float start_y = y_;
    const float bend = std::max(std::abs(start_x - (2.0F * control1_x) + control2_x) +
                                    std::abs(start_y - (2.0F * control1_y) + control2_y),
                                std::abs(control1_x - (2.0F * control2_x) + x_position) +
                                    std::abs(control1_y - (2.0F * control2_y) + y_position));
    const int steps = steps_for(bend, max_cubic_steps);
    for (int step = 1; step <= steps; ++step) {
        const float amount = static_cast<float>(step) / static_cast<float>(steps);
        const float rest = 1.0F - amount;
        const float first = rest * rest * rest;
        const float second = 3.0F * rest * rest * amount;
        const float third = 3.0F * rest * amount * amount;
        const float fourth = amount * amount * amount;
        const float point_x = (first * start_x) + (second * control1_x) + (third * control2_x) +
                              (fourth * x_position);
        const float point_y = (first * start_y) + (second * control1_y) + (third * control2_y) +
                              (fourth * y_position);
        if (const std::expected<void, Error> added = line_to(point_x, point_y); !added) {
            return added;
        }
    }
    return {};
}

std::expected<void, Error> OutlineSink::close() noexcept {
    if (!open_) {
        return {};
    }
    open_ = false;
    return line_to(start_x_, start_y_);
}

namespace {

constexpr float half = 0.5F;

// The pixels of an SDF image in px of the outline: the left side of its first
// column and the top of its first row.
struct ImageArea {
    int left;
    int top;
    std::size_t width;
    std::size_t height;
};

// Lowers the squared distance of each pixel near an edge, up to the spread
// around the edge, to its distance to the edge.
void update_distances(const OutlineEdge& edge, const ImageArea& area,
                      std::span<float> distances) noexcept {
    const auto spread = static_cast<float>(sdf_spread);
    const auto first_column = static_cast<std::size_t>(std::max(
        0.0F, std::floor(std::min(edge.x0, edge.x1) - spread - static_cast<float>(area.left))));
    const auto last_column = std::min(
        area.width, static_cast<std::size_t>(std::ceil(std::max(edge.x0, edge.x1) + spread -
                                                         static_cast<float>(area.left))));
    const auto first_row = static_cast<std::size_t>(std::max(
        0.0F, std::floor(static_cast<float>(area.top) - std::max(edge.y0, edge.y1) - spread)));
    const auto last_row = std::min(
        area.height, static_cast<std::size_t>(std::ceil(static_cast<float>(area.top) -
                                                         std::min(edge.y0, edge.y1) + spread)));
    for (std::size_t row = first_row; row < last_row; ++row) {
        const float y_position = static_cast<float>(area.top) - static_cast<float>(row) - half;
        for (std::size_t column = first_column; column < last_column; ++column) {
            const float x_position =
                static_cast<float>(area.left) + static_cast<float>(column) + half;
            float& distance = distances[(row * area.width) + column];
            distance = std::min(distance, squared_distance(edge, x_position, y_position));
        }
    }
}

// Finds the crossings of the edges with the line through the centers of the
// pixels of a row.
std::expected<void, Error> find_crossings(std::span<const OutlineEdge> edges, float y_position,
                                          Array<EdgeCrossing>& crossings) noexcept {
    crossings.clear();
    for (const OutlineEdge& edge : edges) {
        const bool rising = edge.y0 <= y_position && y_position < edge.y1;
        const bool falling = edge.y1 <= y_position && y_position < edge.y0;
        if (!rising && !falling) {
            continue;
        }
        const float along = (y_position - edge.y0) / (edge.y1 - edge.y0);
        if (const std::expected<void, Error> added = crossings.push_back(EdgeCrossing{
                .x = edge.x0 + (along * (edge.x1 - edge.x0)),
                .direction = rising ? 1 : -1,
            });
            !added) {
            return added;
        }
    }
    return {};
}

// The value of the SDF at one point, from 0 to 255, from the squared
// distance to the nearest edge and the inside test (non-zero winding: the
// sum of the crossings to the right).
unsigned char sdf_value(float squared, std::span<const EdgeCrossing> crossings,
                        float x_position) noexcept {
    constexpr float edge_value = 128.0F;
    constexpr float max_value = 255.0F;
    int winding = 0;
    for (const EdgeCrossing& crossing : crossings) {
        winding += crossing.x > x_position ? crossing.direction : 0;
    }
    const float distance = std::sqrt(squared) * (winding != 0 ? 1.0F : -1.0F);
    const float value = std::clamp(
        edge_value + (distance * edge_value / static_cast<float>(sdf_spread)), 0.0F, max_value);
    return static_cast<unsigned char>(value + half);
}

} // namespace

std::expected<GlyphImage, Error> make_sdf(std::span<const OutlineEdge> edges,
                                          Array<EdgeCrossing>& crossings,
                                          Array<float>& distances,
                                          Array<unsigned char>& pixels) noexcept {
    const GlyphImage empty{.width = 0, .height = 0, .left = 0, .top = 0};
    pixels.clear();
    if (edges.empty() || edges.size() > max_sdf_edges) {
        return empty;
    }
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    for (const OutlineEdge& edge : edges) {
        min_x = std::min({min_x, edge.x0, edge.x1});
        max_x = std::max({max_x, edge.x0, edge.x1});
        min_y = std::min({min_y, edge.y0, edge.y1});
        max_y = std::max({max_y, edge.y0, edge.y1});
    }
    // A glyph larger than an atlas page cannot be drawn, so a broken font
    // with a huge outline costs no time.
    constexpr auto max_size = static_cast<float>(max_sdf_size);
    if (!(max_x - min_x <= max_size && max_y - min_y <= max_size)) {
        return empty;
    }
    const int left = static_cast<int>(std::floor(min_x)) - sdf_spread;
    const int right = static_cast<int>(std::ceil(max_x)) + sdf_spread;
    const int bottom = static_cast<int>(std::floor(min_y)) - sdf_spread;
    const int top = static_cast<int>(std::ceil(max_y)) + sdf_spread;
    const auto width = static_cast<std::size_t>(right - left);
    const auto height = static_cast<std::size_t>(top - bottom);
    if (const std::expected<void, Error> reserved = pixels.reserve(width * height); !reserved) {
        return std::unexpected(reserved.error());
    }
    // The squared distance of each pixel to the nearest edge, up to the
    // spread: each edge changes only the pixels near it.
    const auto spread = static_cast<float>(sdf_spread);
    const float far = (spread + 1.0F) * (spread + 1.0F);
    distances.clear();
    if (const std::expected<void, Error> reserved = distances.reserve(width * height);
        !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < width * height; ++index) {
        distances.push_back_within_capacity(far);
    }
    for (const OutlineEdge& edge : edges) {
        update_distances(edge, ImageArea{.left = left, .top = top, .width = width,
                                         .height = height},
                         distances.span());
    }
    for (std::size_t row = 0; row < height; ++row) {
        const float y_position = static_cast<float>(top) - static_cast<float>(row) - half;
        if (const std::expected<void, Error> found = find_crossings(edges, y_position, crossings);
            !found) {
            return std::unexpected(found.error());
        }
        for (std::size_t column = 0; column < width; ++column) {
            const float x_position = static_cast<float>(left) + static_cast<float>(column) + half;
            pixels.push_back_within_capacity(
                sdf_value(distances[(row * width) + column], crossings.span(), x_position));
        }
    }
    return GlyphImage{
        .width = static_cast<std::uint32_t>(width),
        .height = static_cast<std::uint32_t>(height),
        .left = left,
        .top = top,
    };
}

} // namespace rakit::ui
