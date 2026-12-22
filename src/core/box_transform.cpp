#include "core/box_transform.hpp"
#include "core/layout.hpp"
#include "core/length.hpp"
#include "core/math.hpp"
#include "core/style.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace rakit::ui {

std::array<float, radius_count> used_radii(const LayoutBox& box, const Style& style) noexcept {
    const auto resolve = [&style](const Length& length, float size) noexcept {
        // Each box that paints comes here, and most radii are in px.
        if (length.type == LengthType::pixels) {
            return std::max(length.value, 0.0F);
        }
        // A calc() can be below 0: a radius is 0 then.
        return static_cast<float>(
            std::max(resolve_length(length, static_cast<double>(size), style.formulas), 0.0));
    };
    std::array<float, radius_count> radii{};
    const std::span<float> out(radii);
    for (std::size_t corner = 0; corner < corner_count; ++corner) {
        const CornerRadius& radius = std::span(style.radii)[corner];
        out[corner * 2] = resolve(radius.horizontal, box.width);
        out[(corner * 2) + 1] = resolve(radius.vertical, box.height);
    }
    // When the two radii on a side need more than the side, all radii get
    // smaller by the same factor (CSS Backgrounds 3, section 5.5).
    const std::array<float, side_count> needed = {
        out[0] + out[2], // Top: horizontal radii of top left and top right.
        out[3] + out[5], // Right: vertical radii of top right and bottom right.
        out[4] + out[6], // Bottom: horizontal radii of bottom right and left.
        out[7] + out[1], // Left: vertical radii of bottom left and top left.
    };
    const std::array<float, side_count> sizes = {box.width, box.height, box.width, box.height};
    float factor = 1.0F;
    for (std::size_t side = 0; side < side_count; ++side) {
        if (std::span(needed)[side] > std::span(sizes)[side]) {
            factor = std::min(factor, std::span(sizes)[side] / std::span(needed)[side]);
        }
    }
    for (float& radius : radii) {
        radius *= factor;
    }
    return radii;
}

std::array<float, radius_count> padding_radii(const LayoutBox& box, const Style& style) noexcept {
    std::array<float, radius_count> radii = used_radii(box, style);
    const std::array<float, radius_count> borders = {
        box.border.left,  box.border.top,    box.border.right, box.border.top,
        box.border.right, box.border.bottom, box.border.left,  box.border.bottom,
    };
    for (std::size_t index = 0; index < radii.size(); ++index) {
        radii.at(index) = std::max(radii.at(index) - borders.at(index), 0.0F);
    }
    return radii;
}

Affine box_transform(const LayoutBox& box, const Style& style) noexcept {
    const auto width = static_cast<double>(box.width);
    const auto height = static_cast<double>(box.height);
    const double origin_x = static_cast<double>(box.x) +
                            resolve_length(style.transform_origin[0], width, style.formulas);
    const double origin_y = static_cast<double>(box.y) +
                            resolve_length(style.transform_origin[1], height, style.formulas);
    Affine result = translation(origin_x, origin_y);
    for (std::size_t index = 0; index < style.transform_count; ++index) {
        const TransformFunction& function = std::span(style.transforms)[index];
        switch (function.kind) {
        case TransformKind::translate:
            result =
                result * translation(resolve_length(function.offset[0], width, style.formulas),
                                     resolve_length(function.offset[1], height, style.formulas));
            break;
        case TransformKind::scale:
            result = result * scaling(static_cast<double>(function.factor[0]),
                                      static_cast<double>(function.factor[1]));
            break;
        case TransformKind::rotate:
            result = result * rotation(static_cast<double>(function.angle));
            break;
        case TransformKind::matrix: {
            const MatrixParts matrix = matrix_of(function);
            result = result * Affine{
                                  .a = static_cast<double>(matrix.a),
                                  .b = static_cast<double>(matrix.b),
                                  .c = static_cast<double>(matrix.c),
                                  .d = static_cast<double>(matrix.d),
                                  .e = static_cast<double>(matrix.e),
                                  .f = static_cast<double>(matrix.f),
                              };
            break;
        }
        }
    }
    return result * translation(-origin_x, -origin_y);
}

} // namespace rakit::ui
