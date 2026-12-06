#pragma once

#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "text/font.hpp"
#include "text/sdf.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The code that reads glyph outlines from font files. The build option
// RAKIT_UI_TEXT_RASTERIZER selects raster_freetype.cpp or raster_stb.cpp;
// each one defines these functions. src/text/sdf.cpp makes the SDF image
// from the outline, so that both options give the same images.

std::expected<RasterLibrary*, Error> create_raster_library(const HostAllocator& allocator) noexcept;
void destroy_raster_library(RasterLibrary* library) noexcept;

// Opens the face of a font file. `bytes` stay valid while the face lives.
// Gives Error::parse when the code cannot read the font.
std::expected<RasterFace*, Error> create_raster_face(const RasterLibrary* library,
                                                     const HostAllocator& allocator,
                                                     std::span<const unsigned char> bytes) noexcept;
void destroy_raster_face(RasterFace* face) noexcept;

// Gives the outline of `glyph` at sdf_em_size to `sink`. A glyph that the
// font cannot give has no outline. Gives Error::out_of_memory when the host
// has no memory.
std::expected<void, Error> raster_outline(const RasterFace* face, std::uint32_t glyph,
                                          OutlineSink& sink) noexcept;

} // namespace rakit::ui
