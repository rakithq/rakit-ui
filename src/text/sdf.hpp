#pragma once

#include "core/array.hpp"
#include "core/error.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The em size of the SDF glyph images, and the distance in px of the images
// from the edge of a glyph to the value 0 or 255 (docs/adr/0003-text-stack.md).
constexpr float sdf_em_size = 48.0F;
constexpr int sdf_spread = 6;
// The largest outline in px and the most edges of a glyph that get an SDF
// image. A larger glyph does not fit an atlas page; a broken font can have
// one, and gets no image.
constexpr int max_sdf_size = 1000;
constexpr std::size_t max_sdf_edges = 20000;

// An SDF image of a glyph at sdf_em_size: one byte per pixel, rows from the
// top. 128 is the edge of the glyph, and higher values are inside it.
struct GlyphImage {
    std::uint32_t width;
    std::uint32_t height;
    // The place of the left column and of the top row, in px of the image,
    // from the origin of the glyph on the baseline. top goes up.
    std::int32_t left;
    std::int32_t top;
};

// A straight edge of a glyph outline, in px at sdf_em_size, y up.
struct OutlineEdge {
    float x0;
    float y0;
    float x1;
    float y1;
};

// Collects the outline of a glyph as straight edges: it cuts each curve into
// short lines. FreeType or stb_truetype gives the outline
// (src/text/raster.hpp). Coordinates are in px at sdf_em_size, y up.
class OutlineSink {
  public:
    explicit OutlineSink(Array<OutlineEdge>& edges) noexcept : edges_(&edges) {}

    std::expected<void, Error> move_to(float x_position, float y_position) noexcept;
    std::expected<void, Error> line_to(float x_position, float y_position) noexcept;
    // A quadratic curve with one control point.
    std::expected<void, Error> quad_to(float control_x, float control_y, float x_position,
                                       float y_position) noexcept;
    // A cubic curve with two control points.
    std::expected<void, Error> cubic_to(float control1_x, float control1_y, float control2_x,
                                        float control2_y, float x_position,
                                        float y_position) noexcept;
    // Closes the current contour with a line to its start.
    std::expected<void, Error> close() noexcept;

  private:
    Array<OutlineEdge>* edges_;
    float start_x_ = 0.0F;
    float start_y_ = 0.0F;
    float x_ = 0.0F;
    float y_ = 0.0F;
    bool open_ = false;
};

// The crossing of an edge with a row of pixels, for the inside test.
struct EdgeCrossing {
    float x;
    // +1 for an edge that goes up, -1 for one that goes down.
    int direction;
};

// Makes the SDF image of an outline: for each pixel, the distance to the
// nearest edge, positive inside the glyph (non-zero winding), mapped to 0 to
// 255 with 128 at the edge and sdf_spread px to each end. `crossings` and
// `distances` are buffers for the work. An outline with no edges, or larger
// than max_sdf_size or max_sdf_edges, gives an empty image.
std::expected<GlyphImage, Error> make_sdf(std::span<const OutlineEdge> edges,
                                          Array<EdgeCrossing>& crossings,
                                          Array<float>& distances,
                                          Array<unsigned char>& pixels) noexcept;

} // namespace rakit::ui
