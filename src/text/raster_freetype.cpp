// SDF glyph images with FreeType: the default value of the build option
// RAKIT_UI_TEXT_RASTERIZER.
#include "text/raster.hpp"

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"
#include "text/memory.hpp"

// FreeType needs ft2build.h before its other headers.
#include <ft2build.h>
// clang-format off
#include <freetype/freetype.h>
#include <freetype/ftmodapi.h>
// clang-format on

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>

namespace rakit::ui {

struct RasterLibrary {
    explicit RasterLibrary(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
    // FreeType keeps a pointer to this struct, so it stays in this object.
    FT_MemoryRec_ memory{};
    FT_Library library = nullptr;
};

struct RasterFace {
    explicit RasterFace(const HostAllocator& host) noexcept : allocator(host) {}

    HostAllocator allocator;
    FT_Face face = nullptr;
};

namespace {

const rkui_allocator& callbacks_of(FT_Memory memory) noexcept {
    return static_cast<const RasterLibrary*>(memory->user)->allocator.callbacks();
}

void* freetype_allocate(FT_Memory memory, long size) {
    return size <= 0 ? nullptr
                     : allocate_with_header(callbacks_of(memory), static_cast<std::size_t>(size));
}

void freetype_release(FT_Memory memory, void* block) {
    (void)memory;
    release_with_header(block);
}

void* freetype_reallocate(FT_Memory memory, long current_size, long new_size, void* block) {
    (void)current_size;
    if (block == nullptr) {
        return freetype_allocate(memory, new_size);
    }
    return reallocate_with_header(block, new_size <= 0 ? 0 : static_cast<std::size_t>(new_size));
}

Error error_of(FT_Error error) noexcept {
    return error == FT_Err_Out_Of_Memory ? Error::out_of_memory : Error::parse;
}

} // namespace

std::expected<RasterLibrary*, Error>
create_raster_library(const HostAllocator& allocator) noexcept {
    const std::expected<RasterLibrary*, Error> created =
        allocator.create<RasterLibrary>(RKUI_MEMORY_TAG_TEXT, allocator);
    if (!created) {
        return created;
    }
    RasterLibrary& library = **created;
    library.memory.user = &library;
    library.memory.alloc = &freetype_allocate;
    library.memory.free = &freetype_release;
    library.memory.realloc = &freetype_reallocate;
    if (const FT_Error error = FT_New_Library(&library.memory, &library.library); error != 0) {
        library.library = nullptr;
        destroy_raster_library(*created);
        return std::unexpected(Error::out_of_memory);
    }
    FT_Add_Default_Modules(library.library);
    FT_Int spread = sdf_spread;
    (void)FT_Property_Set(library.library, "sdf", "spread", &spread);
    return created;
}

void destroy_raster_library(RasterLibrary* library) noexcept {
    if (library->library != nullptr) {
        FT_Done_Library(library->library);
    }
    const HostAllocator allocator = library->allocator;
    allocator.destroy(library, RKUI_MEMORY_TAG_TEXT);
}

std::expected<RasterFace*, Error>
create_raster_face(const RasterLibrary* library, const HostAllocator& allocator,
                   std::span<const unsigned char> bytes) noexcept {
    const std::expected<RasterFace*, Error> created =
        allocator.create<RasterFace>(RKUI_MEMORY_TAG_TEXT, allocator);
    if (!created) {
        return created;
    }
    RasterFace& face = **created;
    FT_Error error = FT_New_Memory_Face(library->library, bytes.data(),
                                        static_cast<FT_Long>(bytes.size()), 0, &face.face);
    if (error == 0) {
        error = FT_Set_Pixel_Sizes(face.face, 0, static_cast<FT_UInt>(sdf_em_size));
    }
    if (error != 0) {
        destroy_raster_face(*created);
        return std::unexpected(error_of(error));
    }
    return created;
}

void destroy_raster_face(RasterFace* face) noexcept {
    if (face->face != nullptr) {
        FT_Done_Face(face->face);
    }
    const HostAllocator allocator = face->allocator;
    allocator.destroy(face, RKUI_MEMORY_TAG_TEXT);
}

// NOLINTNEXTLINE(misc-const-correctness): the same signature in raster_stb.cpp changes the face.
std::expected<GlyphImage, Error> render_raster_sdf(RasterFace* face, std::uint32_t glyph,
                                                   Array<unsigned char>& pixels) noexcept {
    pixels.clear();
    const GlyphImage empty{.width = 0, .height = 0, .left = 0, .top = 0};
    FT_Error error = FT_Load_Glyph(face->face, glyph,
                                   FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_NO_AUTOHINT);
    if (error != 0) {
        // A glyph that the font cannot give is drawn as nothing.
        return error == FT_Err_Out_Of_Memory
                   ? std::expected<GlyphImage, Error>(std::unexpected(Error::out_of_memory))
                   : empty;
    }
    FT_GlyphSlot slot = face->face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE || slot->outline.n_points == 0) {
        return empty;
    }
    error = FT_Render_Glyph(slot, FT_RENDER_MODE_SDF);
    if (error != 0) {
        return error == FT_Err_Out_Of_Memory
                   ? std::expected<GlyphImage, Error>(std::unexpected(Error::out_of_memory))
                   : empty;
    }
    const FT_Bitmap& bitmap = slot->bitmap;
    const std::size_t width = bitmap.width;
    const std::size_t rows = bitmap.rows;
    if (const std::expected<void, Error> reserved = pixels.reserve(width * rows); !reserved) {
        return std::unexpected(reserved.error());
    }
    const auto pitch = static_cast<std::ptrdiff_t>(bitmap.pitch);
    for (std::size_t row = 0; row < rows; ++row) {
        // A negative pitch means that the rows go up from the bottom.
        const std::ptrdiff_t source_row = pitch >= 0 ? static_cast<std::ptrdiff_t>(row)
                                                     : static_cast<std::ptrdiff_t>(rows - 1 - row);
        const unsigned char* source = bitmap.buffer + (source_row * (pitch >= 0 ? pitch : -pitch));
        pixels.append_within_capacity(std::span<const unsigned char>(source, width));
    }
    return GlyphImage{
        .width = static_cast<std::uint32_t>(width),
        .height = static_cast<std::uint32_t>(rows),
        .left = slot->bitmap_left,
        .top = slot->bitmap_top,
    };
}

} // namespace rakit::ui
