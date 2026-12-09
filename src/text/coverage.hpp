#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "text/sdf.hpp"

#include <expected>
#include <span>

namespace rakit::ui {

// The largest coverage image in px. A larger glyph does not fit an atlas
// page; a broken font can have one, and gets no image.
constexpr int max_coverage_size = 1000;

// Makes the coverage image of an outline at its real size: for each pixel,
// the part of its area that is inside the outline by the non-zero winding
// rule, from 0 to 255. `edges` are in px, y up, from the origin of the glyph
// (OutlineSink). `x_offset`, from 0 to 1, moves the outline right, for a
// glyph whose origin is not on a whole px. The left and top of the image are
// whole px from the origin. `cells` is a buffer for the work. An outline with
// no edges, or larger than max_coverage_size, gives an empty image.
std::expected<GlyphImage, Error> make_coverage(std::span<const OutlineEdge> edges, float x_offset,
                                               Array<float>& cells,
                                               Array<unsigned char>& pixels) noexcept;

// Blurs the coverage image in `pixels` with a Gaussian blur of standard
// deviation `sigma` px, as a CSS shadow blur of 2 * sigma. The image grows by
// ceil(3 * sigma) px on each side, where the blur adds less than 1/256, and
// `pixels` gets the new image. `work` is a buffer for the work.
std::expected<GlyphImage, Error> blur_coverage(const GlyphImage& image, float sigma,
                                               Array<float>& work,
                                               Array<unsigned char>& pixels) noexcept;

} // namespace rakit::ui
