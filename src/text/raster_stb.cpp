// SDF glyph images with stb_truetype: the build option
// RAKIT_UI_TEXT_RASTERIZER=stb.
#include "text/raster.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"
#include "text/memory.hpp"

#include <stb_truetype.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {
namespace {

// The memory of stb_truetype for one face. stbtt_GetGlyphSDF does not check
// for null from its allocator, so a render gets all of its memory from the
// host first, as one block, and stb_truetype takes its parts from it.
struct StbMemory {
    const rkui_allocator* allocator;
    unsigned char* block;
    std::size_t block_size;
    std::size_t block_used;
};

constexpr std::size_t stb_alignment = alignof(std::max_align_t);

} // namespace

struct RasterLibrary {
    explicit RasterLibrary(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
};

struct RasterFace {
    explicit RasterFace(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
    StbMemory memory{};
    stbtt_fontinfo info{};
    float scale = 0.0F;
};

} // namespace rakit::ui

// NOLINTBEGIN(misc-use-internal-linkage): src/text/stb_truetype.c calls these.
extern "C" void* rakit_ui_stb_allocate(std::size_t size, void* user_data) {
    auto* memory = static_cast<rakit::ui::StbMemory*>(user_data);
    if (memory->block == nullptr) {
        return rakit::ui::allocate_with_header(*memory->allocator, size);
    }
    const std::size_t rounded =
        (size + rakit::ui::stb_alignment - 1) & ~(rakit::ui::stb_alignment - 1);
    if (rounded > memory->block_size - memory->block_used) {
        return nullptr;
    }
    unsigned char* part = memory->block + memory->block_used;
    memory->block_used += rounded;
    return part;
}

extern "C" void rakit_ui_stb_release(void* block, const void* user_data) {
    const auto* memory = static_cast<const rakit::ui::StbMemory*>(user_data);
    const auto* bytes = static_cast<const unsigned char*>(block);
    if (memory->block != nullptr && bytes >= memory->block &&
        bytes < memory->block + memory->block_size) {
        return;
    }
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
    face.memory.allocator = &face.allocator.callbacks();
    const int offset = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
    if (offset < 0 || stbtt_InitFont(&face.info, bytes.data(), offset) == 0) {
        destroy_raster_face(*created);
        return std::unexpected(Error::parse);
    }
    face.info.userdata = &face.memory;
    face.scale = stbtt_ScaleForMappingEmToPixels(&face.info, sdf_em_size);
    return created;
}

void destroy_raster_face(RasterFace* face) noexcept {
    const HostAllocator allocator = face->allocator;
    allocator.destroy(face, RKUI_MEMORY_TAG_TEXT);
}

std::expected<GlyphImage, Error> render_raster_sdf(RasterFace* face, std::uint32_t glyph,
                                                   Array<unsigned char>& pixels) noexcept {
    pixels.clear();
    const GlyphImage empty{.width = 0, .height = 0, .left = 0, .top = 0};
    const auto index = static_cast<int>(glyph);
    stbtt_vertex* vertices = nullptr;
    const int vertex_count = stbtt_GetGlyphShape(&face->info, index, &vertices);
    if (vertices != nullptr) {
        stbtt_FreeShape(&face->info, vertices);
    }
    int box_left = 0;
    int box_top = 0;
    int box_right = 0;
    int box_bottom = 0;
    stbtt_GetGlyphBitmapBox(&face->info, index, face->scale, face->scale, &box_left, &box_top,
                            &box_right, &box_bottom);
    if (vertex_count <= 0 || box_left >= box_right || box_top >= box_bottom) {
        return empty;
    }
    // The memory of stbtt_GetGlyphSDF: the shape (with room for the
    // vertices of composite glyphs), one float for each vertex, and the
    // image.
    const std::size_t border = std::size_t{2} * sdf_spread;
    const std::size_t width = static_cast<std::size_t>(box_right - box_left) + border;
    const std::size_t height = static_cast<std::size_t>(box_bottom - box_top) + border;
    const auto vertices_size = static_cast<std::size_t>(vertex_count) * 2 * sizeof(stbtt_vertex);
    const std::size_t block_size = vertices_size +
                                   (static_cast<std::size_t>(vertex_count) * 2 * sizeof(float)) +
                                   (width * height) + (8 * stb_alignment);
    auto* block =
        static_cast<unsigned char*>(allocate_with_header(face->allocator.callbacks(), block_size));
    if (block == nullptr) {
        return std::unexpected(Error::out_of_memory);
    }
    face->memory.block = block;
    face->memory.block_size = block_size;
    face->memory.block_used = 0;
    int image_width = 0;
    int image_height = 0;
    int left = 0;
    int top = 0;
    constexpr unsigned char edge_value = 128;
    constexpr float distance_scale = 128.0F / static_cast<float>(sdf_spread);
    unsigned char* image =
        stbtt_GetGlyphSDF(&face->info, face->scale, index, sdf_spread, edge_value, distance_scale,
                          &image_width, &image_height, &left, &top);
    std::expected<GlyphImage, Error> result = empty;
    if (image != nullptr && image_width > 0 && image_height > 0) {
        const std::size_t size =
            static_cast<std::size_t>(image_width) * static_cast<std::size_t>(image_height);
        if (const std::expected<void, Error> copied =
                pixels.append(std::span<const unsigned char>(image, size));
            copied) {
            // stb_truetype gives the offset of the top row down from the
            // baseline.
            result = GlyphImage{
                .width = static_cast<std::uint32_t>(image_width),
                .height = static_cast<std::uint32_t>(image_height),
                .left = left,
                .top = -top,
            };
        } else {
            result = std::unexpected(copied.error());
        }
    }
    face->memory.block = nullptr;
    release_with_header(block);
    return result;
}

} // namespace rakit::ui
