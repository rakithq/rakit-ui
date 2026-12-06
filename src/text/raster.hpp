#pragma once

#include "core/array.hpp"
#include "core/error.hpp"
#include "core/host_allocator.hpp"
#include "text/font.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace rakit::ui {

// The code that makes SDF glyph images. The build option
// RAKIT_UI_TEXT_RASTERIZER selects raster_freetype.cpp or raster_stb.cpp;
// each one defines these functions.

std::expected<RasterLibrary*, Error> create_raster_library(const HostAllocator& allocator) noexcept;
void destroy_raster_library(RasterLibrary* library) noexcept;

// Opens the face of a font file. `bytes` stay valid while the face lives.
// Gives Error::parse when the code cannot read the font.
std::expected<RasterFace*, Error> create_raster_face(const RasterLibrary* library,
                                                     const HostAllocator& allocator,
                                                     std::span<const unsigned char> bytes) noexcept;
void destroy_raster_face(RasterFace* face) noexcept;

// Makes the SDF image of `glyph` at sdf_em_size with a spread of sdf_spread
// in `pixels`. See GlyphImage.
std::expected<GlyphImage, Error> render_raster_sdf(RasterFace* face, std::uint32_t glyph,
                                                   Array<unsigned char>& pixels) noexcept;

} // namespace rakit::ui
