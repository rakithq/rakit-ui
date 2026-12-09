#include "text/coverage.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "text/sdf.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {
namespace {

// The cells of the image: one float for each pixel, plus room for the cell
// after the last pixel of a row. Each edge adds the signed area that it
// covers in each cell, and the sum of the cells from the left of a row gives
// the coverage (the method of font-rs).
class Cells {
  public:
    Cells(Array<float>& cells, std::size_t width, std::size_t height) noexcept
        : cells_(&cells), width_(width), height_(height) {}

    // Adds the signed area of the edge from (start_x, start_y) to (end_x,
    // end_y), in px of the image with y down.
    void add_edge(float start_x, float start_y, float end_x, float end_y) noexcept;

  private:
    void add(std::size_t row, std::int64_t column, float area) noexcept {
        const std::int64_t index = (static_cast<std::int64_t>(row * width_)) + column;
        if (index >= 0 && static_cast<std::size_t>(index) < cells_->size()) {
            (*cells_)[static_cast<std::size_t>(index)] += area;
        }
    }

    Array<float>* cells_;
    std::size_t width_;
    std::size_t height_;
};

void Cells::add_edge(float start_x, float start_y, float end_x, float end_y) noexcept {
    if (start_y == end_y) {
        return;
    }
    // Down edges add, up edges remove.
    float direction = 1.0F;
    if (start_y > end_y) {
        std::swap(start_x, end_x);
        std::swap(start_y, end_y);
        direction = -1.0F;
    }
    const float slope = (end_x - start_x) / (end_y - start_y);
    float x_position = start_x;
    const auto first_row = static_cast<std::size_t>(std::max(start_y, 0.0F));
    const auto end_row =
        std::min(height_, static_cast<std::size_t>(std::max(std::ceil(end_y), 0.0F)));
    for (std::size_t row = first_row; row < end_row; ++row) {
        const auto row_top = static_cast<float>(row);
        const float height = std::min(row_top + 1.0F, end_y) - std::max(row_top, start_y);
        const float next_x = x_position + (slope * height);
        const float area = height * direction;
        const float left = std::min(x_position, next_x);
        const float right = std::max(x_position, next_x);
        const float left_floor = std::floor(left);
        const auto left_column = static_cast<std::int64_t>(left_floor);
        const float right_ceil = std::ceil(right);
        const auto right_column = static_cast<std::int64_t>(right_ceil);
        if (right_column <= left_column + 1) {
            // The edge stays in one column in this row.
            const float middle = (0.5F * (x_position + next_x)) - left_floor;
            add(row, left_column, area - (area * middle));
            add(row, left_column + 1, area * middle);
        } else {
            const float step = 1.0F / (right - left);
            const float left_part = left - left_floor;
            const float first = 0.5F * step * (1.0F - left_part) * (1.0F - left_part);
            const float right_part = right - right_ceil + 1.0F;
            const float last = 0.5F * step * right_part * right_part;
            add(row, left_column, area * first);
            if (right_column == left_column + 2) {
                add(row, left_column + 1, area * (1.0F - first - last));
            } else {
                const float second = step * (1.5F - left_part);
                add(row, left_column + 1, area * (second - first));
                for (std::int64_t column = left_column + 2; column < right_column - 1; ++column) {
                    add(row, column, area * step);
                }
                const float before_last =
                    second + (static_cast<float>(right_column - left_column - 3) * step);
                add(row, right_column - 1, area * (1.0F - before_last - last));
            }
            add(row, right_column, area * last);
        }
        x_position = next_x;
    }
}

} // namespace

std::expected<GlyphImage, Error> make_coverage(std::span<const OutlineEdge> edges, float x_offset,
                                               Array<float>& cells,
                                               Array<unsigned char>& pixels) noexcept {
    pixels.clear();
    const GlyphImage empty{.width = 0, .height = 0, .left = 0, .top = 0};
    if (edges.empty()) {
        return empty;
    }
    float min_x = edges[0].x0;
    float max_x = edges[0].x0;
    float min_y = edges[0].y0;
    float max_y = edges[0].y0;
    for (const OutlineEdge& edge : edges) {
        min_x = std::min({min_x, edge.x0, edge.x1});
        max_x = std::max({max_x, edge.x0, edge.x1});
        min_y = std::min({min_y, edge.y0, edge.y1});
        max_y = std::max({max_y, edge.y0, edge.y1});
    }
    min_x += x_offset;
    max_x += x_offset;
    constexpr auto limit = static_cast<float>(max_coverage_size);
    if (!(max_x - min_x <= limit) || !(max_y - min_y <= limit) || !(std::fabs(min_x) <= limit) ||
        !(std::fabs(min_y) <= limit)) {
        return empty;
    }
    const float left = std::floor(min_x);
    const float top = std::ceil(max_y);
    const auto width = static_cast<std::size_t>(std::ceil(max_x) - left);
    const auto height = static_cast<std::size_t>(top - std::floor(min_y));
    if (width == 0 || height == 0) {
        return empty;
    }
    cells.clear();
    const std::size_t cell_count = (width * height) + width + 2;
    if (const std::expected<void, Error> reserved = cells.reserve(cell_count); !reserved) {
        return std::unexpected(reserved.error());
    }
    if (const std::expected<void, Error> reserved = pixels.reserve(width * height); !reserved) {
        return std::unexpected(reserved.error());
    }
    for (std::size_t index = 0; index < cell_count; ++index) {
        cells.push_back_within_capacity(0.0F);
    }
    Cells image(cells, width, height);
    const auto image_width = static_cast<float>(width);
    const auto image_height = static_cast<float>(height);
    for (const OutlineEdge& edge : edges) {
        image.add_edge(std::clamp(edge.x0 + x_offset - left, 0.0F, image_width),
                       std::clamp(top - edge.y0, 0.0F, image_height),
                       std::clamp(edge.x1 + x_offset - left, 0.0F, image_width),
                       std::clamp(top - edge.y1, 0.0F, image_height));
    }
    // The sum runs on over the ends of the rows: each closed outline adds
    // nothing over a full row.
    constexpr float full = 255.0F;
    float sum = 0.0F;
    for (std::size_t index = 0; index < width * height; ++index) {
        sum += cells[index];
        const float coverage = std::min(std::fabs(sum), 1.0F);
        pixels.push_back_within_capacity(static_cast<unsigned char>(std::lround(coverage * full)));
    }
    return GlyphImage{
        .width = static_cast<std::uint32_t>(width),
        .height = static_cast<std::uint32_t>(height),
        .left = static_cast<std::int32_t>(left),
        .top = static_cast<std::int32_t>(top),
    };
}

namespace {

// Blurs `source` (rows of `width` floats) along each row into `out`, which
// gets rows of width + 2 * pad floats.
void blur_rows(std::span<const float> kernel, std::span<const float> source, std::size_t width,
               std::size_t pad, Array<float>& out) noexcept {
    const std::size_t wide = width + (2 * pad);
    const std::size_t height = source.size() / width;
    for (std::size_t row = 0; row < height; ++row) {
        const std::span<const float> line = source.subspan(row * width, width);
        for (std::size_t column = 0; column < wide; ++column) {
            float sum = 0.0F;
            // The source column of each tap is column - 2 * pad + tap.
            for (std::size_t tap = 0; tap < kernel.size(); ++tap) {
                if (column + tap >= 2 * pad && column + tap - (2 * pad) < width) {
                    sum += kernel[tap] * line[column + tap - (2 * pad)];
                }
            }
            out.push_back_within_capacity(sum);
        }
    }
}

// Blurs `rows` (`height` rows of `wide` floats) along each column into
// `pixels`, which gets height + 2 * pad rows of bytes.
void blur_columns(std::span<const float> kernel, std::span<const float> rows, std::size_t wide,
                  std::size_t pad, Array<unsigned char>& pixels) noexcept {
    constexpr float full = 255.0F;
    const std::size_t height = rows.size() / wide;
    const std::size_t tall = height + (2 * pad);
    for (std::size_t row = 0; row < tall; ++row) {
        for (std::size_t column = 0; column < wide; ++column) {
            float sum = 0.0F;
            for (std::size_t tap = 0; tap < kernel.size(); ++tap) {
                if (row + tap >= 2 * pad && row + tap - (2 * pad) < height) {
                    sum += kernel[tap] * rows[((row + tap - (2 * pad)) * wide) + column];
                }
            }
            pixels.push_back_within_capacity(
                static_cast<unsigned char>(std::lround(std::clamp(sum, 0.0F, 1.0F) * full)));
        }
    }
}

// Adds the weights of a Gaussian kernel of `2 * pad + 1` taps to `work`. The
// weights add up to 1.
void add_kernel(float sigma, std::size_t pad, Array<float>& work) noexcept {
    const std::size_t kernel_size = (2 * pad) + 1;
    float total = 0.0F;
    for (std::size_t index = 0; index < kernel_size; ++index) {
        const float distance = static_cast<float>(index) - static_cast<float>(pad);
        const float weight = std::exp(-(distance * distance) / (2.0F * sigma * sigma));
        work.push_back_within_capacity(weight);
        total += weight;
    }
    for (std::size_t index = 0; index < kernel_size; ++index) {
        work[index] /= total;
    }
}

} // namespace

std::expected<GlyphImage, Error> blur_coverage(const GlyphImage& image, float sigma,
                                               Array<float>& work,
                                               Array<unsigned char>& pixels) noexcept {
    if (image.width == 0 || image.height == 0 || !(sigma > 0.0F)) {
        return image;
    }
    constexpr float deviations = 3.0F;
    constexpr float full = 255.0F;
    const auto pad = static_cast<std::size_t>(std::ceil(deviations * sigma));
    const std::size_t width = image.width;
    const std::size_t height = image.height;
    const std::size_t wide = width + (2 * pad);
    const std::size_t tall = height + (2 * pad);
    if (wide > static_cast<std::size_t>(max_coverage_size) ||
        tall > static_cast<std::size_t>(max_coverage_size)) {
        return GlyphImage{.width = 0, .height = 0, .left = 0, .top = 0};
    }
    // The work buffer holds the weights of the kernel, the image, and the
    // image blurred along each row.
    const std::size_t kernel_size = (2 * pad) + 1;
    work.clear();
    if (const std::expected<void, Error> reserved =
            work.reserve(kernel_size + (width * height) + (wide * height));
        !reserved) {
        return std::unexpected(reserved.error());
    }
    add_kernel(sigma, pad, work);
    for (const unsigned char value : pixels.span().first(width * height)) {
        work.push_back_within_capacity(static_cast<float>(value) / full);
    }
    blur_rows(work.span().first(kernel_size), work.span().subspan(kernel_size, width * height),
              width, pad, work);
    pixels.clear();
    if (const std::expected<void, Error> reserved = pixels.reserve(wide * tall); !reserved) {
        return std::unexpected(reserved.error());
    }
    blur_columns(work.span().first(kernel_size),
                 work.span().subspan(kernel_size + (width * height), wide * height), wide, pad,
                 pixels);
    const auto grow = static_cast<std::int32_t>(pad);
    return GlyphImage{
        .width = static_cast<std::uint32_t>(wide),
        .height = static_cast<std::uint32_t>(tall),
        .left = image.left - grow,
        .top = image.top + grow,
    };
}

} // namespace rakit::ui
