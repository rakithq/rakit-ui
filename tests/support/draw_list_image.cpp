#include "draw_list_image.hpp"

#include "rakit_ui.h"
#include "test_host.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

namespace rakit::test {
namespace {

constexpr float color_max = 255.0F;
// The coverage correction of the glyph shaders, as in Skia.
constexpr float gamma = 1.2F;
constexpr float contrast = 0.2F;

// A color target with three 8-bit channels, as floats from 0 to 1.
struct Target {
    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::array<float, 3>> pixels;
};

// An axis-aligned quad of the draw list: the place on the screen and in the
// texture, and the color of its first vertex.
struct ScreenQuad {
    float left;
    float top;
    float right;
    float bottom;
    float u0;
    float v0;
    float u1;
    float v1;
    std::array<std::uint8_t, 4> color;
};

// The value of an R8 texture at (u, v) with linear filtering and the edge
// clamped, from 0 to 1.
float sample(const FakeTextures::Texture& texture, float u_position, float v_position) {
    const float x_position = (u_position * static_cast<float>(texture.width)) - 0.5F;
    const float y_position = (v_position * static_cast<float>(texture.height)) - 0.5F;
    const float x_floor = std::floor(x_position);
    const float y_floor = std::floor(y_position);
    const float x_part = x_position - x_floor;
    const float y_part = y_position - y_floor;
    const auto texel = [&texture](float column, float row) {
        const auto max_column = static_cast<float>(texture.width - 1);
        const auto max_row = static_cast<float>(texture.height - 1);
        const auto x_index = static_cast<std::size_t>(std::clamp(column, 0.0F, max_column));
        const auto y_index = static_cast<std::size_t>(std::clamp(row, 0.0F, max_row));
        return static_cast<float>(texture.pixels[(y_index * texture.width) + x_index]) / color_max;
    };
    const float top =
        (texel(x_floor, y_floor) * (1.0F - x_part)) + (texel(x_floor + 1.0F, y_floor) * x_part);
    const float bottom = (texel(x_floor, y_floor + 1.0F) * (1.0F - x_part)) +
                         (texel(x_floor + 1.0F, y_floor + 1.0F) * x_part);
    return (top * (1.0F - y_part)) + (bottom * y_part);
}

// The texture value of a quad at the center of pixel (column, row). The
// texture coordinates change linearly, also outside the quad, as for the
// helper pixels of a GPU.
float value_at(const FakeTextures::Texture& texture, const ScreenQuad& quad, std::int64_t column,
               std::int64_t row) {
    const float center_x = static_cast<float>(column) + 0.5F;
    const float center_y = static_cast<float>(row) + 0.5F;
    const float u_position =
        quad.u0 + ((quad.u1 - quad.u0) * (center_x - quad.left) / (quad.right - quad.left));
    const float v_position =
        quad.v0 + ((quad.v1 - quad.v0) * (center_y - quad.top) / (quad.bottom - quad.top));
    return sample(texture, u_position, v_position);
}

// The coverage of RKUI_MATERIAL_GLYPH at pixel (column, row), as
// backends/sdl3_gpu/shaders/glyph.frag gives it before the correction.
float glyph_coverage(const FakeTextures::Texture& texture, const ScreenQuad& quad,
                     std::int64_t column, std::int64_t row) {
    // fwidth() of a GPU: the differences along the first row and the first
    // column of the 2 x 2 block, for all of its pixels. So a pixel in the quad
    // can get the differences of a row or a column outside of it.
    const std::int64_t block_column = column - (column % 2);
    const std::int64_t block_row = row - (row % 2);
    const float distance = value_at(texture, quad, column, row);
    const float corner = value_at(texture, quad, block_column, block_row);
    const float change_x = value_at(texture, quad, block_column + 1, block_row) - corner;
    const float change_y = value_at(texture, quad, block_column, block_row + 1) - corner;
    const float width = std::fabs(change_x) + std::fabs(change_y);
    if (width == 0.0F) {
        return distance >= 0.5F ? 1.0F : 0.0F;
    }
    return std::clamp(((distance - 0.5F) / width) + 0.5F, 0.0F, 1.0F);
}

// Corrects a coverage for the luminance of the text color, as correct() in
// the glyph shaders of backends/sdl3_gpu does (Skia: contrast 0.2, gamma
// 1.2).
float correct_coverage(float coverage, const std::array<std::uint8_t, 4>& color) {
    const auto linear_channel = [](std::uint8_t value) {
        return std::pow(static_cast<float>(value) / color_max, gamma);
    };
    const float linear = (0.2126F * linear_channel(color[0])) +
                         (0.7152F * linear_channel(color[1])) +
                         (0.0722F * linear_channel(color[2]));
    const float text = std::pow(linear, 1.0F / gamma);
    const float background = 1.0F - text;
    const float linear_text = std::pow(text, gamma);
    const float linear_background = std::pow(background, gamma);
    const float boosted = coverage + ((1.0F - coverage) * contrast * linear_background * coverage);
    if (std::fabs(text - background) < 1.0F / 256.0F) {
        return boosted;
    }
    const float wanted =
        std::pow((linear_text * boosted) + ((1.0F - boosted) * linear_background), 1.0F / gamma);
    return std::clamp((wanted - background) / (text - background), 0.0F, 1.0F);
}

// Rounds a channel to 8 bits, as a color target of 8 bits keeps it.
float quantize(float value) {
    return std::round(std::clamp(value, 0.0F, 1.0F) * color_max) / color_max;
}

// The size of one screen pixel in a local space, as pixel_size() and the
// axis sizes of rounded_rect_coverage() in shapes.slang give it.
struct PixelSize {
    // The mean of the lengths of ddx and ddy of the local point.
    float mean;
    // The length of the screen gradient of the local x and of the local y.
    float x;
    float y;
};

// The part of the pixel at the point (x, y) of the space of `shape` that is
// inside it, as rounded_rect_coverage() of shapes.slang gives it: the
// signed distance to the rounded rectangle over the size of one pixel, or
// near a square corner the parts inside each of the two edges multiplied.
float rounded_rect_coverage(const rkui_rounded_rect& shape, float x_position, float y_position,
                            const PixelSize& pixel) {
    const rkui_rect& rect = shape.rect;
    const float half_width = rect.width * 0.5F;
    const float half_height = rect.height * 0.5F;
    const float offset_x = x_position - (rect.x + half_width);
    const float offset_y = y_position - (rect.y + half_height);
    // The radii of the corner nearest to the point: top left, top right,
    // bottom right and bottom left.
    const std::span<const float, 8> radii(shape.radii);
    std::size_t corner = 0;
    if (offset_x >= 0.0F) {
        corner = offset_y < 0.0F ? 1 : 2;
    } else {
        corner = offset_y < 0.0F ? 0 : 3;
    }
    const float radius_x = std::min(radii[corner * 2], half_width);
    const float radius_y = std::min(radii[(corner * 2) + 1], half_height);
    const float edge_x = std::fabs(offset_x) - half_width;
    const float edge_y = std::fabs(offset_y) - half_height;
    if (radius_x <= 0.0F || radius_y <= 0.0F) {
        const float inside_x = std::clamp(0.5F - (edge_x / std::max(pixel.x, 1e-6F)), 0.0F, 1.0F);
        const float inside_y = std::clamp(0.5F - (edge_y / std::max(pixel.y, 1e-6F)), 0.0F, 1.0F);
        return inside_x * inside_y;
    }
    const float q_x = edge_x + radius_x;
    const float q_y = edge_y + radius_y;
    float distance = 0.0F;
    if (q_x > 0.0F && q_y > 0.0F && radius_x > 0.0F && radius_y > 0.0F) {
        const float scaled_x = q_x / radius_x;
        const float scaled_y = q_y / radius_y;
        const float size = std::hypot(scaled_x, scaled_y);
        const float gradient_x = q_x / (radius_x * radius_x) / std::max(size, 1e-6F);
        const float gradient_y = q_y / (radius_y * radius_y) / std::max(size, 1e-6F);
        distance = (size - 1.0F) / std::max(std::hypot(gradient_x, gradient_y), 1e-6F);
    } else {
        distance = std::hypot(std::max(edge_x, 0.0F), std::max(edge_y, 0.0F)) +
                   std::min(std::max(edge_x, edge_y), 0.0F);
    }
    return std::clamp(0.5F - (distance / std::max(pixel.mean, 1e-6F)), 0.0F, 1.0F);
}

// The part of the pixel at (x, y) that is inside the clip of a command, as
// clip_coverage() of shapes.slang gives it.
float clip_coverage(const rkui_command_clip& clip, float x_position, float y_position) {
    if (clip.kind != RKUI_CLIP_ROUNDED_RECT) {
        return 1.0F;
    }
    const std::span<const float, 6> matrix(clip.to_shape);
    const float shape_x = (matrix[0] * x_position) + (matrix[2] * y_position) + matrix[4];
    const float shape_y = (matrix[1] * x_position) + (matrix[3] * y_position) + matrix[5];
    // ddx and ddy of the point in the space of the clip are the columns of
    // the matrix, and the gradients of x and y are its rows.
    const PixelSize pixel{
        .mean = 0.5F * (std::hypot(matrix[0], matrix[1]) + std::hypot(matrix[2], matrix[3])),
        .x = std::hypot(matrix[0], matrix[2]),
        .y = std::hypot(matrix[1], matrix[3]),
    };
    return rounded_rect_coverage(clip.shape, shape_x, shape_y, pixel);
}

// A premultiplied color, from 0 to 1.
struct Premultiplied {
    std::array<float, 3> color;
    float alpha;
};

// The change of a local point for one screen pixel to the right (ddx) and
// one down (ddy).
struct LocalStep {
    std::array<float, 2> along_x;
    std::array<float, 2> along_y;
};

PixelSize pixel_size_of(const LocalStep& step) {
    return PixelSize{
        .mean = 0.5F * (std::hypot(step.along_x[0], step.along_x[1]) +
                        std::hypot(step.along_y[0], step.along_y[1])),
        .x = std::hypot(step.along_x[0], step.along_y[0]),
        .y = std::hypot(step.along_x[1], step.along_y[1]),
    };
}

// The border color at the local point (x, y), premultiplied, as
// border_color() of rounded_box.slang gives it: the color of the side with
// the smallest distance in border widths, blended with the next side over
// one screen pixel at their join.
Premultiplied border_color(const rkui_material_data& material, float x_position, float y_position,
                           const LocalStep& step) {
    const rkui_rect& rect = material.shape.rect;
    const std::array<float, 4> distances = {
        y_position - rect.y,
        rect.x + rect.width - x_position,
        rect.y + rect.height - y_position,
        x_position - rect.x,
    };
    const std::span<const float, 4> widths(material.border_widths);
    std::array<float, 4> parts{};
    std::array<std::array<float, 2>, 4> gradients{};
    for (std::size_t index = 0; index < 4; ++index) {
        const float width = std::max(widths[index], 1e-6F);
        // A side with no width gets no pixels.
        float& part = std::span(parts)[index];
        part = (std::span(distances)[index] / width) + (widths[index] <= 0.0F ? 1e9F : 0.0F);
    }
    gradients[0] = {0.0F, 1.0F / std::max(widths[0], 1e-6F)};
    gradients[1] = {-1.0F / std::max(widths[1], 1e-6F), 0.0F};
    gradients[2] = {0.0F, -1.0F / std::max(widths[2], 1e-6F)};
    gradients[3] = {1.0F / std::max(widths[3], 1e-6F), 0.0F};
    std::size_t first = 0;
    for (std::size_t index = 1; index < 4; ++index) {
        if (std::span(parts)[index] < std::span(parts)[first]) {
            first = index;
        }
    }
    std::size_t second = first == 0 ? 1 : 0;
    for (std::size_t index = 0; index < 4; ++index) {
        if (index != first && std::span(parts)[index] < std::span(parts)[second]) {
            second = index;
        }
    }
    const std::array<float, 2>& near_gradient = std::span(gradients)[first];
    const std::array<float, 2>& far_gradient = std::span(gradients)[second];
    const float gradient_x = far_gradient[0] - near_gradient[0];
    const float gradient_y = far_gradient[1] - near_gradient[1];
    const float screen_x = (gradient_x * step.along_x[0]) + (gradient_y * step.along_x[1]);
    const float screen_y = (gradient_x * step.along_y[0]) + (gradient_y * step.along_y[1]);
    const float pixels = (std::span(parts)[second] - std::span(parts)[first]) /
                         std::max(std::hypot(screen_x, screen_y), 1e-6F);
    const float near_weight = std::clamp(0.5F + pixels, 0.0F, 1.0F);
    const std::span<const std::uint8_t, 4> near(std::span(material.border_colors)[first]);
    const std::span<const std::uint8_t, 4> far(std::span(material.border_colors)[second]);
    const float near_alpha = static_cast<float>(near[3]) / color_max;
    const float far_alpha = static_cast<float>(far[3]) / color_max;
    Premultiplied out{};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        std::span(out.color)[channel] =
            (static_cast<float>(near[channel]) / color_max * near_alpha * near_weight) +
            (static_cast<float>(far[channel]) / color_max * far_alpha * (1.0F - near_weight));
    }
    out.alpha = (near_alpha * near_weight) + (far_alpha * (1.0F - near_weight));
    return out;
}

// The color of RKUI_MATERIAL_ROUNDED_BOX at the local point (u, v), as
// rounded_box.slang gives it before the clip.
Premultiplied rounded_box_color(const rkui_material_data& material,
                                const std::array<std::uint8_t, 4>& fill, float u_position,
                                float v_position, const LocalStep& step) {
    const PixelSize pixel = pixel_size_of(step);
    const rkui_rect& rect = material.shape.rect;
    const std::span<const float, 4> widths(material.border_widths);
    const std::span<const float, 8> radii(material.shape.radii);
    // The inner shape: the padding box, with each radius made smaller by
    // the border width on its axis.
    rkui_rounded_rect inner{};
    inner.rect = rkui_rect{
        .x = rect.x + widths[3],
        .y = rect.y + widths[0],
        .width = rect.width - widths[1] - widths[3],
        .height = rect.height - widths[0] - widths[2],
    };
    const std::array<float, 8> sides = {
        widths[3], widths[0], widths[1], widths[0], widths[1], widths[2], widths[3], widths[2],
    };
    const std::span<float, 8> inner_radii(inner.radii);
    for (std::size_t index = 0; index < 8; ++index) {
        inner_radii[index] = std::max(radii[index] - std::span(sides)[index], 0.0F);
    }
    const float outer = rounded_rect_coverage(material.shape, u_position, v_position, pixel);
    float inside = 0.0F;
    if (inner.rect.width > 0.0F && inner.rect.height > 0.0F) {
        inside = rounded_rect_coverage(inner, u_position, v_position, pixel);
    }
    const Premultiplied border = border_color(material, u_position, v_position, step);
    // The border covers the part of the pixel in the shape and not in the
    // inner shape, so a side with no width gives no border. The fill covers
    // the rest of the shape: under an opaque border it does not show at the
    // outer edge, as Chrome keeps the background from bleeding there.
    const float ring = std::max(outer - inside, 0.0F);
    const float border_alpha = border.alpha * ring;
    const float fill_alpha = static_cast<float>(fill[3]) / color_max * (outer - border_alpha);
    Premultiplied out{};
    for (std::size_t channel = 0; channel < 3; ++channel) {
        std::span(out.color)[channel] =
            (std::span(border.color)[channel] * ring) +
            (static_cast<float>(std::span(fill)[channel]) / color_max * fill_alpha);
    }
    out.alpha = border_alpha + fill_alpha;
    return out;
}

// The part of the target that a command can draw: the target, cut by the
// scissor of the command.
struct DrawArea {
    float left;
    float top;
    float right;
    float bottom;

    [[nodiscard]] bool has(float x_position, float y_position) const {
        return x_position >= left && x_position < right && y_position >= top && y_position < bottom;
    }
};

DrawArea draw_area(const Target& target, const rkui_draw_command& command) {
    DrawArea area{
        .left = 0.0F,
        .top = 0.0F,
        .right = static_cast<float>(target.width),
        .bottom = static_cast<float>(target.height),
    };
    // The renderer rounds each edge of the scissor to the nearest pixel,
    // with halves up (floor(x + 0.5)).
    const auto nearest = [](float value) { return std::floor(value + 0.5F); };
    if (command.use_scissor != 0) {
        area.left = std::max(area.left, nearest(command.scissor.x));
        area.top = std::max(area.top, nearest(command.scissor.y));
        area.right = std::min(area.right, nearest(command.scissor.x + command.scissor.width));
        area.bottom = std::min(area.bottom, nearest(command.scissor.y + command.scissor.height));
    }
    return area;
}

// Blends a premultiplied color with the coverage of the clip over a pixel
// of the target, in 8-bit channels.
void blend_pixel(std::array<float, 3>& pixel, const Premultiplied& shade, float clipped) {
    for (std::size_t channel = 0; channel < 3; ++channel) {
        float& value = std::span(pixel)[channel];
        value = quantize((std::span(shade.color)[channel] * clipped) +
                         (value * (1.0F - (shade.alpha * clipped))));
    }
}

// Draws one axis-aligned quad of a glyph command.
void draw_quad(Target& target, const rkui_draw_command& command, const rkui_command_clip& clip,
               const ScreenQuad& quad, const FakeTextures::Texture* texture) {
    const DrawArea area = draw_area(target, command);
    // A pixel belongs to the quad when its center is in it, with the left
    // and top edges in and the right and bottom edges out.
    const auto first_column = static_cast<std::int64_t>(std::ceil(quad.left - 0.5F));
    const auto end_column = static_cast<std::int64_t>(std::ceil(quad.right - 0.5F));
    const auto first_row = static_cast<std::int64_t>(std::ceil(quad.top - 0.5F));
    const auto end_row = static_cast<std::int64_t>(std::ceil(quad.bottom - 0.5F));
    for (std::int64_t row = first_row; row < end_row; ++row) {
        const float center_y = static_cast<float>(row) + 0.5F;
        for (std::int64_t column = first_column; column < end_column; ++column) {
            const float center_x = static_cast<float>(column) + 0.5F;
            if (!area.has(center_x, center_y)) {
                continue;
            }
            const float clipped = clip_coverage(clip, center_x, center_y);
            std::array<float, 3>& pixel =
                target.pixels[(static_cast<std::size_t>(row) * target.width) +
                              static_cast<std::size_t>(column)];
            float alpha = static_cast<float>(quad.color[3]) / color_max * clipped;
            if (command.material == RKUI_MATERIAL_GLYPH) {
                alpha *= correct_coverage(glyph_coverage(*texture, quad, column, row), quad.color);
            } else if (command.material == RKUI_MATERIAL_GLYPH_COVERAGE) {
                alpha *= correct_coverage(value_at(*texture, quad, column, row), quad.color);
            }
            const auto blend = [alpha](float& target_value, std::uint8_t source) {
                target_value = quantize((static_cast<float>(source) / color_max * alpha) +
                                        (target_value * (1.0F - alpha)));
            };
            blend(pixel[0], quad.color[0]);
            blend(pixel[1], quad.color[1]);
            blend(pixel[2], quad.color[2]);
        }
    }
}

// A vertex of the draw list on the screen.
struct ScreenVertex {
    float x;
    float y;
    float u;
    float v;
};

// The edge function of the point (x, y) for the edge from `tail` to
// `head`: twice the signed area of the triangle of the three points. It
// always computes from the same end of the edge, so the same edge in the
// other direction gives exactly the negative value, also after rounding.
float edge_value(const ScreenVertex& tail, const ScreenVertex& head, float x_position,
                 float y_position) {
    const bool swapped = head.y < tail.y || (head.y == tail.y && head.x < tail.x);
    const ScreenVertex& start = swapped ? head : tail;
    const ScreenVertex& end = swapped ? tail : head;
    const float value =
        ((end.x - start.x) * (y_position - start.y)) - ((end.y - start.y) * (x_position - start.x));
    return swapped ? -value : value;
}

// True when a pixel center on the edge from `tail` to `head` belongs to the
// triangle, as the top-left rule of a GPU gives it: the same edge in the
// other direction (in the next triangle) does not take it.
bool takes_edge(const ScreenVertex& tail, const ScreenVertex& head) {
    const float change_x = head.x - tail.x;
    const float change_y = head.y - tail.y;
    return change_y < 0.0F || (change_y == 0.0F && change_x > 0.0F);
}

// True when a pixel center with the edge functions `weights` is in the
// triangle: inside each edge, or on an edge that takes it.
bool inside_triangle(const std::array<float, 3>& weights, const std::array<bool, 3>& takes) {
    for (std::size_t index = 0; index < 3; ++index) {
        const float weight = std::span(weights)[index];
        if (weight < 0.0F || (weight == 0.0F && !std::span(takes)[index])) {
            return false;
        }
    }
    return true;
}

// The vertex color of RKUI_MATERIAL_SOLID, premultiplied.
Premultiplied solid_color(const std::array<std::uint8_t, 4>& color) {
    const float alpha = static_cast<float>(color[3]) / color_max;
    Premultiplied shade{};
    shade.alpha = alpha;
    for (std::size_t channel = 0; channel < 3; ++channel) {
        std::span(shade.color)[channel] =
            static_cast<float>(std::span(color)[channel]) / color_max * alpha;
    }
    return shade;
}

// Draws one triangle of an RKUI_MATERIAL_SOLID or RKUI_MATERIAL_ROUNDED_BOX
// command, as the GPU fills it: the pixels whose centers are in the
// triangle, u and v interpolated linearly, and the derivatives of u and v
// the same for each pixel.
void draw_shape_triangle(Target& target, const rkui_draw_command& command,
                         const rkui_command_clip& clip, const rkui_material_data& material,
                         std::array<ScreenVertex, 3> corners,
                         const std::array<std::uint8_t, 4>& color) {
    float area = edge_value(corners[0], corners[1], corners[2].x, corners[2].y);
    if (area == 0.0F) {
        return;
    }
    // One winding for all triangles, so that a shared edge goes in the
    // other direction in the next triangle.
    if (area < 0.0F) {
        std::swap(corners[1], corners[2]);
        area = -area;
    }
    const DrawArea clip_area = draw_area(target, command);
    // u and v as linear functions of x and y: u = a x + b y + c.
    const auto plane = [&corners, area](float ScreenVertex::* value) {
        const float first = corners[0].*value;
        const float second = corners[1].*value;
        const float third = corners[2].*value;
        const float along_x = (((second - first) * (corners[2].y - corners[0].y)) -
                               ((third - first) * (corners[1].y - corners[0].y))) /
                              area;
        const float along_y = (((third - first) * (corners[1].x - corners[0].x)) -
                               ((second - first) * (corners[2].x - corners[0].x))) /
                              area;
        return std::array<float, 2>{along_x, along_y};
    };
    const std::array<float, 2> u_plane = plane(&ScreenVertex::u);
    const std::array<float, 2> v_plane = plane(&ScreenVertex::v);
    const LocalStep step{
        .along_x = {u_plane[0], v_plane[0]},
        .along_y = {u_plane[1], v_plane[1]},
    };
    const float left = std::min({corners[0].x, corners[1].x, corners[2].x});
    const float right = std::max({corners[0].x, corners[1].x, corners[2].x});
    const float top = std::min({corners[0].y, corners[1].y, corners[2].y});
    const float bottom = std::max({corners[0].y, corners[1].y, corners[2].y});
    const auto first_column = std::max<std::int64_t>(
        static_cast<std::int64_t>(std::floor(std::max(left, clip_area.left))), 0);
    const auto end_column = std::min<std::int64_t>(
        static_cast<std::int64_t>(std::ceil(std::min(right, clip_area.right))), target.width);
    const auto first_row = std::max<std::int64_t>(
        static_cast<std::int64_t>(std::floor(std::max(top, clip_area.top))), 0);
    const auto end_row = std::min<std::int64_t>(
        static_cast<std::int64_t>(std::ceil(std::min(bottom, clip_area.bottom))), target.height);
    const std::array<bool, 3> takes = {
        takes_edge(corners[1], corners[2]),
        takes_edge(corners[2], corners[0]),
        takes_edge(corners[0], corners[1]),
    };
    for (std::int64_t row = first_row; row < end_row; ++row) {
        const float center_y = static_cast<float>(row) + 0.5F;
        for (std::int64_t column = first_column; column < end_column; ++column) {
            const float center_x = static_cast<float>(column) + 0.5F;
            if (!clip_area.has(center_x, center_y)) {
                continue;
            }
            const std::array<float, 3> weights = {
                edge_value(corners[1], corners[2], center_x, center_y),
                edge_value(corners[2], corners[0], center_x, center_y),
                edge_value(corners[0], corners[1], center_x, center_y),
            };
            if (!inside_triangle(weights, takes)) {
                continue;
            }
            Premultiplied shade = solid_color(color);
            if (command.material == RKUI_MATERIAL_ROUNDED_BOX) {
                const float u_position =
                    ((weights[0] * corners[0].u) + (weights[1] * corners[1].u) +
                     (weights[2] * corners[2].u)) /
                    area;
                const float v_position =
                    ((weights[0] * corners[0].v) + (weights[1] * corners[1].v) +
                     (weights[2] * corners[2].v)) /
                    area;
                shade = rounded_box_color(material, color, u_position, v_position, step);
            }
            blend_pixel(target.pixels[(static_cast<std::size_t>(row) * target.width) +
                                      static_cast<std::size_t>(column)],
                        shade, clip_coverage(clip, center_x, center_y));
        }
    }
}

std::uint32_t index_at(const rkui_draw_list& draw_list, std::uint32_t index) {
    return draw_list.index_size == 2 ? static_cast<const std::uint16_t*>(draw_list.indices)[index]
                                     : static_cast<const std::uint32_t*>(draw_list.indices)[index];
}

// Draws the triangles of an RKUI_MATERIAL_SOLID or RKUI_MATERIAL_ROUNDED_BOX
// command.
void draw_shape_command(Target& target, const rkui_draw_list& draw_list,
                        const rkui_draw_command& command, const rkui_command_clip& clip,
                        const rkui_material_data& material) {
    constexpr std::uint32_t indices_per_triangle = 3;
    for (std::uint32_t index = command.index_offset;
         index + indices_per_triangle <= command.index_offset + command.index_count;
         index += indices_per_triangle) {
        std::array<ScreenVertex, 3> corners{};
        for (std::uint32_t corner = 0; corner < indices_per_triangle; ++corner) {
            const rkui_vertex& vertex =
                draw_list.vertices[command.vertex_offset + index_at(draw_list, index + corner)];
            // A GPU puts the positions on a grid of 1/256 px (8 bits of
            // subpixel precision) before it tests the pixel centers.
            constexpr float subpixels = 256.0F;
            ScreenVertex& screen = std::span(corners)[corner];
            screen = ScreenVertex{
                .x = std::round(vertex.x * subpixels) / subpixels,
                .y = std::round(vertex.y * subpixels) / subpixels,
                .u = vertex.u,
                .v = vertex.v,
            };
        }
        const rkui_vertex& first =
            draw_list.vertices[command.vertex_offset + index_at(draw_list, index)];
        draw_shape_triangle(target, command, clip, material, corners,
                            {first.color[0], first.color[1], first.color[2], first.color[3]});
    }
}

// The rectangle of the quad whose first vertex is `first`: the library
// writes each rectangle as 4 vertices.
ScreenQuad quad_at(const rkui_draw_list& draw_list, std::uint32_t first) {
    constexpr std::uint32_t vertices_per_quad = 4;
    const rkui_vertex& corner = draw_list.vertices[first];
    ScreenQuad quad{
        .left = corner.x,
        .top = corner.y,
        .right = corner.x,
        .bottom = corner.y,
        .u0 = corner.u,
        .v0 = corner.v,
        .u1 = corner.u,
        .v1 = corner.v,
        .color = {corner.color[0], corner.color[1], corner.color[2], corner.color[3]},
    };
    for (std::uint32_t vertex = first; vertex < first + vertices_per_quad; ++vertex) {
        const rkui_vertex& point = draw_list.vertices[vertex];
        if (point.x < quad.left) {
            quad.left = point.x;
            quad.u0 = point.u;
        }
        if (point.x > quad.right) {
            quad.right = point.x;
            quad.u1 = point.u;
        }
        if (point.y < quad.top) {
            quad.top = point.y;
            quad.v0 = point.v;
        }
        if (point.y > quad.bottom) {
            quad.bottom = point.y;
            quad.v1 = point.v;
        }
    }
    return quad;
}

} // namespace

GrayImage draw_image(const rkui_draw_list& draw_list, const FakeTextures& textures,
                     std::uint32_t width, std::uint32_t height) {
    Target target{
        .width = width,
        .height = height,
        .pixels = std::vector<std::array<float, 3>>(static_cast<std::size_t>(width) * height,
                                                    std::array<float, 3>{1.0F, 1.0F, 1.0F}),
    };
    constexpr std::uint32_t indices_per_quad = 6;
    for (std::uint32_t command_index = 0; command_index < draw_list.command_count;
         ++command_index) {
        const rkui_draw_command& command = draw_list.commands[command_index];
        const FakeTextures::Texture* texture = nullptr;
        if (command.material != RKUI_MATERIAL_SOLID &&
            command.material != RKUI_MATERIAL_ROUNDED_BOX) {
            const auto found = textures.textures().find(command.texture);
            if (found == textures.textures().end()) {
                continue;
            }
            texture = &found->second;
        }
        const rkui_command_clip clip =
            draw_list.clips != nullptr ? draw_list.clips[command_index] : rkui_command_clip{};
        const rkui_material_data material = draw_list.material_data != nullptr
                                                ? draw_list.material_data[command_index]
                                                : rkui_material_data{};
        if (command.material == RKUI_MATERIAL_SOLID ||
            command.material == RKUI_MATERIAL_ROUNDED_BOX) {
            draw_shape_command(target, draw_list, command, clip, material);
            continue;
        }
        // The library writes each rectangle as 6 indices.
        for (std::uint32_t index = command.index_offset;
             index + indices_per_quad <= command.index_offset + command.index_count;
             index += indices_per_quad) {
            const ScreenQuad quad =
                quad_at(draw_list, command.vertex_offset + index_at(draw_list, index));
            if (quad.right > quad.left && quad.bottom > quad.top) {
                draw_quad(target, command, clip, quad, texture);
            }
        }
    }
    GrayImage image{.width = width, .height = height, .pixels = {}};
    image.pixels.reserve(target.pixels.size());
    for (const std::array<float, 3>& pixel : target.pixels) {
        const float sum = std::round(pixel[0] * color_max) + std::round(pixel[1] * color_max) +
                          std::round(pixel[2] * color_max);
        image.pixels.push_back(static_cast<unsigned char>((static_cast<int>(sum) + 1) / 3));
    }
    return image;
}

double mean_difference(const GrayImage& first, const GrayImage& second, std::uint32_t left,
                       std::uint32_t top, std::uint32_t right, std::uint32_t bottom) {
    std::uint64_t sum = 0;
    for (std::uint32_t row = top; row < bottom; ++row) {
        for (std::uint32_t column = left; column < right; ++column) {
            const int one = first.pixels[(static_cast<std::size_t>(row) * first.width) + column];
            const int two = second.pixels[(static_cast<std::size_t>(row) * second.width) + column];
            sum += static_cast<std::uint64_t>(std::abs(one - two));
        }
    }
    const std::uint64_t count = static_cast<std::uint64_t>(right - left) * (bottom - top);
    return count == 0 ? 0.0 : static_cast<double>(sum) / static_cast<double>(count);
}

int largest_difference(const GrayImage& first, const GrayImage& second, std::uint32_t left,
                       std::uint32_t top, std::uint32_t right, std::uint32_t bottom) {
    int largest = 0;
    for (std::uint32_t row = top; row < bottom; ++row) {
        for (std::uint32_t column = left; column < right; ++column) {
            const int one = first.pixels[(static_cast<std::size_t>(row) * first.width) + column];
            const int two = second.pixels[(static_cast<std::size_t>(row) * second.width) + column];
            largest = std::max(largest, std::abs(one - two));
        }
    }
    return largest;
}

} // namespace rakit::test
