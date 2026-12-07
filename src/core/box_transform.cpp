#include "core/box_transform.hpp"
#include "core/layout.hpp"
#include "core/math.hpp"
#include "core/style.hpp"
#include <cstddef>
#include <span>

namespace rakit::ui {

double resolve_length(Length length, double size) noexcept {
    constexpr double hundred = 100.0;
    if (length.type == LengthType::mixed) {
        return static_cast<double>(length.value) +
               (static_cast<double>(length.percent) * size / hundred);
    }
    return length.type == LengthType::percent ? static_cast<double>(length.value) * size / hundred
                                              : static_cast<double>(length.value);
}

Affine box_transform(const LayoutBox& box, const Style& style) noexcept {
    const auto width = static_cast<double>(box.width);
    const auto height = static_cast<double>(box.height);
    const double origin_x =
        static_cast<double>(box.x) + resolve_length(style.transform_origin[0], width);
    const double origin_y =
        static_cast<double>(box.y) + resolve_length(style.transform_origin[1], height);
    Affine result = translation(origin_x, origin_y);
    for (std::size_t index = 0; index < style.transform_count; ++index) {
        const TransformFunction& function = std::span(style.transforms)[index];
        switch (function.kind) {
        case TransformKind::translate:
            result = result * translation(resolve_length(function.offset[0], width),
                                          resolve_length(function.offset[1], height));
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
