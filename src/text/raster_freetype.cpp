// Glyph outlines with FreeType: the default value of the build option
// RKUI_TEXT_RASTERIZER (src/rkui_build_options.h). FreeType also gives light
// hinting. With the other value, the file compiles to nothing.
#include "rkui_build_options.h"

#if RKUI_TEXT_RASTERIZER == RKUI_TEXT_RASTERIZER_FREETYPE

#include "text/raster.hpp"

#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "rakit_ui.h"
#include "text/font.hpp"
#include "text/memory.hpp"
#include "text/sdf.hpp"

// FreeType needs ft2build.h before its other headers.
#include <ft2build.h>
// clang-format off
#include <freetype/freetype.h>
#include <freetype/ftmodapi.h>
#include <freetype/ftoutln.h>
// clang-format on

#include <cmath>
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
    FT_Library library = nullptr;
    // The bytes of the font file, which stay valid while the face lives.
    std::span<const unsigned char> bytes;
    // raster_outline() of a const face changes these two: it makes the
    // FreeType face again after an allocation failure, and it keeps the em
    // size of the face in 26.6 fixed point px, so that the size changes only
    // when a glyph needs another one. The face is null when FreeType could
    // not make it again.
    mutable FT_Face face = nullptr;
    mutable FT_F26Dot6 em_size = 0;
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
    face.library = library->library;
    face.bytes = bytes;
    const FT_Error error = FT_New_Memory_Face(library->library, bytes.data(),
                                              static_cast<FT_Long>(bytes.size()), 0, &face.face);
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

namespace {

// FreeType gives outline points in 26.6 fixed point px.
constexpr float fixed_one = 64.0F;

OutlineSink& sink_of(void* user) noexcept {
    return *static_cast<OutlineSink*>(user);
}

float to_px(FT_Pos value) noexcept {
    return static_cast<float>(value) / fixed_one;
}

// The callbacks of FT_Outline_Decompose give a FreeType error code: one for
// no memory, so that the decompose stops.
int result_of(const std::expected<void, Error>& result) noexcept {
    return result ? 0 : static_cast<int>(FT_Err_Out_Of_Memory);
}

int outline_move(const FT_Vector* target, void* user) {
    return result_of(sink_of(user).move_to(to_px(target->x), to_px(target->y)));
}

int outline_line(const FT_Vector* target, void* user) {
    return result_of(sink_of(user).line_to(to_px(target->x), to_px(target->y)));
}

int outline_conic(const FT_Vector* control, const FT_Vector* target, void* user) {
    return result_of(sink_of(user).quad_to(to_px(control->x), to_px(control->y), to_px(target->x),
                                           to_px(target->y)));
}

int outline_cubic(const FT_Vector* control1, const FT_Vector* control2, const FT_Vector* target,
                  void* user) {
    return result_of(sink_of(user).cubic_to(to_px(control1->x), to_px(control1->y),
                                            to_px(control2->x), to_px(control2->y),
                                            to_px(target->x), to_px(target->y)));
}

// Makes the FreeType face again from the bytes of the font. Leaves no face
// when FreeType cannot make it.
std::expected<void, Error> open_again(const RasterFace& face) noexcept {
    if (face.face != nullptr) {
        FT_Done_Face(face.face);
        face.face = nullptr;
    }
    face.em_size = 0;
    FT_Face opened = nullptr;
    if (const FT_Error error = FT_New_Memory_Face(
            face.library, face.bytes.data(), static_cast<FT_Long>(face.bytes.size()), 0, &opened);
        error != 0) {
        return std::unexpected(error_of(error));
    }
    face.face = opened;
    return {};
}

} // namespace

std::expected<void, Error> raster_outline(const RasterFace* face, std::uint32_t glyph,
                                          float em_size, bool hinted, OutlineSink& sink) noexcept {
    if (face->face == nullptr) {
        if (const std::expected<void, Error> opened = open_again(*face); !opened) {
            return opened;
        }
    }
    const std::size_t failures = allocation_failures();
    const auto size = static_cast<FT_F26Dot6>(std::lround(em_size * fixed_one));
    FT_Error error = 0;
    if (size != face->em_size) {
        // 72 dots per inch: one point is one px.
        constexpr FT_UInt dots_per_inch = 72;
        error = FT_Set_Char_Size(face->face, 0, size, dots_per_inch, dots_per_inch);
        face->em_size = error == 0 ? size : 0;
    }
    if (error == 0) {
        // Light hinting moves the outline to whole px vertically only. The
        // library builds FreeType with no bytecode interpreter, so the
        // auto-hinter of FreeType does the hinting of TrueType fonts. CFF
        // fonts get the light mode of the CFF hinter.
        error =
            FT_Load_Glyph(face->face, glyph,
                          FT_LOAD_NO_BITMAP | (hinted ? FT_LOAD_TARGET_LIGHT
                                                      : FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT));
    }
    if (allocation_failures() != failures) {
        // The auto-hinter keeps the data of a style that it made only in
        // part, and FreeType does not always give an error for it. A new
        // face starts with no such data.
        // When the new face also fails, the next glyph tries again.
        if (const std::expected<void, Error> opened = open_again(*face); !opened) {
            return opened;
        }
        return std::unexpected(Error::out_of_memory);
    }
    if (error != 0) {
        // A glyph that the font cannot give is drawn as nothing.
        return error == FT_Err_Out_Of_Memory
                   ? std::expected<void, Error>(std::unexpected(Error::out_of_memory))
                   : std::expected<void, Error>();
    }
    FT_GlyphSlot slot = face->face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE) {
        return {};
    }
    const FT_Outline_Funcs functions{
        .move_to = &outline_move,
        .line_to = &outline_line,
        .conic_to = &outline_conic,
        .cubic_to = &outline_cubic,
        .shift = 0,
        .delta = 0,
    };
    if (FT_Outline_Decompose(&slot->outline, &functions, &sink) != 0) {
        return std::unexpected(Error::out_of_memory);
    }
    return sink.close();
}

} // namespace rakit::ui

#endif
