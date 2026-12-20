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
// RKUI_TEXT_RASTERIZER (src/rkui_build_options.h) selects raster_freetype.cpp or
// raster_stb.cpp; each one defines these functions. src/text/sdf.cpp and
// src/text/coverage.cpp make the images from the outline, so that both
// options give the same images (FreeType adds hinting).

std::expected<RasterLibrary*, Error> create_raster_library(const HostAllocator& allocator) noexcept;
void destroy_raster_library(RasterLibrary* library) noexcept;

// Opens the face of a font file. `bytes` stay valid while the face lives.
// Gives Error::parse when the code cannot read the font.
std::expected<RasterFace*, Error> create_raster_face(const RasterLibrary* library,
                                                     const HostAllocator& allocator,
                                                     std::span<const unsigned char> bytes) noexcept;
void destroy_raster_face(RasterFace* face) noexcept;

// Gives the outline of `glyph` at `em_size` px per em to `sink`. With
// `hinted`, FreeType moves the outline to whole px vertically only (light
// hinting), so that the advances do not change; stb_truetype has no hinting
// and ignores it. A glyph that the font cannot give has no outline. Gives
// Error::out_of_memory when the host has no memory.
std::expected<void, Error> raster_outline(const RasterFace* face, std::uint32_t glyph,
                                          float em_size, bool hinted, OutlineSink& sink) noexcept;

} // namespace rakit::ui
