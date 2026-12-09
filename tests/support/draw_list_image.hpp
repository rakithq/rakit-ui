// Draws a draw list into an image on the CPU, as the reference shaders of
// backends/sdl3_gpu draw it on the GPU, so that a test can compare the pixels
// of the library with the pixels of Chrome.
#pragma once

#include "rakit_ui.h"
#include "test_host.hpp"

#include <cstdint>
#include <vector>

namespace rakit::test {

// A gray image: one byte for each pixel, rows from the top.
struct GrayImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<unsigned char> pixels;
};

// Draws `draw_list` into an image of `width` x `height` px with a white
// background. It reads the glyph atlas from `textures`. Each pixel is the
// mean of red, green and blue, as scripts/record-browser-images.py makes the
// images of Chrome.
//
// It copies each step of the reference shaders (glyph.slang,
// glyph_coverage.slang, rounded_box.slang and the clip of shapes.slang), so a
// change to a shader
// must also change this file: the pixel centers that a quad covers, linear
// filtering with the edge clamped, fwidth() from the differences in each 2 x
// 2 block of pixels, the coverage correction for the text color, the clip
// coverage, and blending of 8-bit colors.
GrayImage draw_image(const rkui_draw_list& draw_list, const FakeTextures& textures,
                     std::uint32_t width, std::uint32_t height);

// The mean absolute difference of the pixels of `first` and `second` in the
// rectangle from (left, top) to (right, bottom), not included, from 0 to 255.
// The rectangle must be in both images.
double mean_difference(const GrayImage& first, const GrayImage& second, std::uint32_t left,
                       std::uint32_t top, std::uint32_t right, std::uint32_t bottom);

// The largest absolute difference of one pixel of `first` and `second` in the
// same rectangle as mean_difference(), from 0 to 255.
int largest_difference(const GrayImage& first, const GrayImage& second, std::uint32_t left,
                       std::uint32_t top, std::uint32_t right, std::uint32_t bottom);

} // namespace rakit::test
