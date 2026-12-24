#include "image/png.hpp"

#include "core/array.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

// The declarations of the Wuffs functions; src/image/wuffs.c has their
// implementation. CMake gives the list of modules.
// NOLINTNEXTLINE(bugprone-suspicious-include): Wuffs ships one .c file that is also its header.
#include "wuffs-v0.3.c"

namespace rakit::ui {
namespace {

// Makes `buffer` hold at least `size` bytes. It never gets smaller; new
// items are 0.
template <class T>
std::expected<void, ImageFailure> make_room(Array<T>& buffer, std::size_t size) noexcept {
    const std::size_t count = (size + sizeof(T) - 1) / sizeof(T);
    if (buffer.size() >= count) {
        return {};
    }
    if (!buffer.reserve(count)) {
        return std::unexpected(ImageFailure::out_of_memory);
    }
    while (buffer.size() < count) {
        buffer.push_back_within_capacity(T{});
    }
    return {};
}

} // namespace

std::expected<DecodedImage, ImageFailure> decode_png(std::span<const unsigned char> bytes,
                                                     Array<std::max_align_t>& work,
                                                     Array<unsigned char>& pixels) noexcept {
    // The decoder goes at the start of the work memory, and its work buffer
    // after it, at an address that suits each type.
    constexpr std::size_t alignment = alignof(std::max_align_t);
    const std::size_t decoder_size = sizeof__wuffs_png__decoder();
    const std::size_t decoder_room = (decoder_size + alignment - 1) / alignment * alignment;
    // The decoder tells the size of its work buffer only after it reads the
    // header. When the work memory must grow, the decoder would move, so it
    // starts again in the larger memory: at most two attempts.
    constexpr int attempts = 2;
    for (int attempt = 0; attempt < attempts; ++attempt) {
        if (const std::expected<void, ImageFailure> room = make_room(work, decoder_room); !room) {
            return std::unexpected(room.error());
        }
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the C API of Wuffs.
        auto* decoder = reinterpret_cast<wuffs_png__decoder*>(work.data());
        if (wuffs_png__decoder__initialize(decoder, decoder_size, WUFFS_VERSION,
                                           WUFFS_INITIALIZE__DEFAULT_OPTIONS)
                .repr != nullptr) {
            return std::unexpected(ImageFailure::not_png);
        }
        // Wuffs reads from a buffer that it does not change.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): the C API of Wuffs.
        auto* data = const_cast<std::uint8_t*>(bytes.data());
        wuffs_base__io_buffer source = wuffs_base__ptr_u8__reader(data, bytes.size(), true);
        wuffs_base__image_config config{};
        if (wuffs_png__decoder__decode_image_config(decoder, &config, &source).repr != nullptr) {
            return std::unexpected(ImageFailure::not_png);
        }
        const std::uint32_t width = wuffs_base__pixel_config__width(&config.pixcfg);
        const std::uint32_t height = wuffs_base__pixel_config__height(&config.pixcfg);
        if (width > max_image_size || height > max_image_size) {
            return std::unexpected(ImageFailure::too_large);
        }
        // It fits in 32 bits for an image of the largest size.
        const auto work_size =
            static_cast<std::size_t>(wuffs_png__decoder__workbuf_len(decoder).max_incl);
        if (work.size() * sizeof(std::max_align_t) < decoder_room + work_size) {
            if (const std::expected<void, ImageFailure> room =
                    make_room(work, decoder_room + work_size);
                !room) {
                return std::unexpected(room.error());
            }
            continue;
        }
        constexpr std::size_t bytes_per_pixel = 4;
        const std::size_t image_size = std::size_t{width} * height * bytes_per_pixel;
        if (const std::expected<void, ImageFailure> room = make_room(pixels, image_size); !room) {
            return std::unexpected(room.error());
        }
        wuffs_base__pixel_config pixel_config{};
        wuffs_base__pixel_config__set(&pixel_config, WUFFS_BASE__PIXEL_FORMAT__RGBA_PREMUL,
                                      WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, width, height);
        wuffs_base__pixel_buffer buffer{};
        if (wuffs_base__pixel_buffer__set_from_slice(
                &buffer, &pixel_config, wuffs_base__make_slice_u8(pixels.data(), image_size))
                .repr != nullptr) {
            return std::unexpected(ImageFailure::not_png);
        }
        const wuffs_base__status decoded = wuffs_png__decoder__decode_frame(
            decoder, &buffer, &source, WUFFS_BASE__PIXEL_BLEND__SRC,
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the C API of Wuffs.
            wuffs_base__make_slice_u8(reinterpret_cast<std::uint8_t*>(work.data()) + decoder_room,
                                      work_size),
            nullptr);
        if (decoded.repr != nullptr) {
            return std::unexpected(ImageFailure::not_png);
        }
        return DecodedImage{.width = width, .height = height};
    }
    return std::unexpected(ImageFailure::not_png);
}

} // namespace rakit::ui
