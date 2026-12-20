// Glyph outlines with stb_truetype: the build option RKUI_TEXT_RASTERIZER
// (src/rkui_build_options.h) at RKUI_TEXT_RASTERIZER_STB. It gives no hinting.
// With the other value, the file compiles to nothing.
#include "rkui_build_options.h"

#if RKUI_TEXT_RASTERIZER == RKUI_TEXT_RASTERIZER_STB

#include "text/raster.hpp"

#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"
#include "text/memory.hpp"
#include "text/sdf.hpp"

#include <stb_truetype.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

struct RasterLibrary {
    explicit RasterLibrary(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
};

struct RasterFace {
    explicit RasterFace(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
    // The user data of stb_truetype.
    rkui_allocator callbacks = allocator.callbacks();
    stbtt_fontinfo info{};
};

} // namespace rakit::ui

// NOLINTBEGIN(misc-use-internal-linkage): src/text/stb_truetype.c calls these.
// The user data of stb_truetype is the allocator of the face.
extern "C" void* rakit_ui_stb_allocate(std::size_t size, const void* user_data) {
    return rakit::ui::allocate_with_header(*static_cast<const rkui_allocator*>(user_data), size);
}

extern "C" void rakit_ui_stb_release(void* block, const void* user_data) {
    (void)user_data;
    rakit::ui::release_with_header(block);
}
// NOLINTEND(misc-use-internal-linkage)

namespace rakit::ui {

std::expected<RasterLibrary*, Error>
create_raster_library(const HostAllocator& allocator) noexcept {
    return allocator.create<RasterLibrary>(RKUI_MEMORY_TAG_TEXT, allocator);
}

void destroy_raster_library(RasterLibrary* library) noexcept {
    const HostAllocator allocator = library->allocator;
    allocator.destroy(library, RKUI_MEMORY_TAG_TEXT);
}

std::expected<RasterFace*, Error>
create_raster_face(const RasterLibrary* library, const HostAllocator& allocator,
                   std::span<const unsigned char> bytes) noexcept {
    (void)library;
    const std::expected<RasterFace*, Error> created =
        allocator.create<RasterFace>(RKUI_MEMORY_TAG_TEXT, allocator);
    if (!created) {
        return created;
    }
    RasterFace& face = **created;
    const int offset = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
    if (offset < 0 || stbtt_InitFont(&face.info, bytes.data(), offset) == 0) {
        destroy_raster_face(*created);
        return std::unexpected(Error::parse);
    }
    face.info.userdata = &face.callbacks;
    return created;
}

void destroy_raster_face(RasterFace* face) noexcept {
    const HostAllocator allocator = face->allocator;
    allocator.destroy(face, RKUI_MEMORY_TAG_TEXT);
}

std::expected<void, Error> raster_outline(const RasterFace* face, std::uint32_t glyph,
                                          float em_size, bool hinted, OutlineSink& sink) noexcept {
    (void)hinted;
    stbtt_vertex* vertices = nullptr;
    const int count = stbtt_GetGlyphShape(&face->info, static_cast<int>(glyph), &vertices);
    // stb_truetype gives no shape when it has no memory, too: Font sees
    // that from allocation_failures().
    if (count <= 0 || vertices == nullptr) {
        return {};
    }
    const float scale = stbtt_ScaleForMappingEmToPixels(&face->info, em_size);
    std::expected<void, Error> result;
    for (const stbtt_vertex& vertex :
         std::span<const stbtt_vertex>(vertices, static_cast<std::size_t>(count))) {
        const float x_position = static_cast<float>(vertex.x) * scale;
        const float y_position = static_cast<float>(vertex.y) * scale;
        switch (vertex.type) {
        case STBTT_vmove:
            result = sink.move_to(x_position, y_position);
            break;
        case STBTT_vline:
            result = sink.line_to(x_position, y_position);
            break;
        case STBTT_vcurve:
            result = sink.quad_to(static_cast<float>(vertex.cx) * scale,
                                  static_cast<float>(vertex.cy) * scale, x_position, y_position);
            break;
        case STBTT_vcubic:
            result = sink.cubic_to(static_cast<float>(vertex.cx) * scale,
                                   static_cast<float>(vertex.cy) * scale,
                                   static_cast<float>(vertex.cx1) * scale,
                                   static_cast<float>(vertex.cy1) * scale, x_position, y_position);
            break;
        default:
            break;
        }
        if (!result) {
            break;
        }
    }
    stbtt_FreeShape(&face->info, vertices);
    if (!result) {
        return result;
    }
    return sink.close();
}

} // namespace rakit::ui

#endif
