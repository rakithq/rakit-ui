#pragma once

#include "core/array.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The largest width and height of an image in px. A larger image is not
// loaded: a texture of that size is too large for many GPUs.
constexpr std::uint32_t max_image_size = 8192;

struct DecodedImage {
    std::uint32_t width;
    std::uint32_t height;
};

// Why an image file does not give an image.
enum class ImageFailure : std::uint8_t {
    // The file is not a PNG file that the decoder can read.
    not_png,
    // The image is wider or taller than max_image_size.
    too_large,
    out_of_memory,
};

// Decodes the PNG file in `bytes` into `pixels`: rows from the top, 4 bytes
// for each pixel, red, green, blue and alpha with the color premultiplied by
// alpha (RKUI_TEXTURE_FORMAT_RGBA8). `work` holds the decoder and its work
// memory; its items give the decoder the alignment that it needs. Neither
// buffer gets smaller, so a second image can use the memory of the first one.
std::expected<DecodedImage, ImageFailure> decode_png(std::span<const unsigned char> bytes,
                                                     Array<std::max_align_t>& work,
                                                     Array<unsigned char>& pixels) noexcept;

} // namespace rakit::ui
