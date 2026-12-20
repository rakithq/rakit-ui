/*
 * The build options of Rakit UI: choices that change the compiled library
 * (docs/c-api-rules.md, section 10).
 *
 * Each source file that reads an option includes this file first. The public
 * headers never read an option, so an option never changes the C API or the
 * ABI. This file is C and C++.
 *
 * The order:
 * 1. The user config file: the file that RKUI_USER_CONFIG names, if it is
 *    set. A build that does not use the CMake files of the library sets the
 *    options there. config/rakit_ui_config_example.h lists all options.
 * 2. The CMake options: the CMake files of the library give each option as
 *    RKUI_CMAKE_<NAME>. An option that the user config file also sets stops
 *    the build, so that two values never meet silently.
 * 3. The default of each option that is still not set.
 * 4. A check of each value: an unknown value stops the build.
 */
#pragma once

/* The values of RKUI_TEXT_RASTERIZER. They come before the user config file,
 * so that the file can use them. They are macros, because #if reads them. */
/* NOLINTBEGIN(cppcoreguidelines-macro-usage) */
#define RKUI_TEXT_RASTERIZER_FREETYPE 1
#define RKUI_TEXT_RASTERIZER_STB 2
/* NOLINTEND(cppcoreguidelines-macro-usage) */

#ifdef RKUI_USER_CONFIG
#include RKUI_USER_CONFIG
#endif

/*
 * RKUI_TEXT_RASTERIZER: the code that reads glyph outlines
 * (docs/adr/0003-text-stack.md). RKUI_TEXT_RASTERIZER_FREETYPE (the default)
 * uses FreeType, which checks font files and gives light hinting.
 * RKUI_TEXT_RASTERIZER_STB uses stb_truetype (third_party/stb), which needs no
 * download but does not check font files: use it only with fonts that you
 * trust. CMake option: RAKIT_UI_TEXT_RASTERIZER (freetype or stb).
 */
#ifdef RKUI_CMAKE_TEXT_RASTERIZER
#ifdef RKUI_TEXT_RASTERIZER
#error "RKUI_TEXT_RASTERIZER: set the CMake option RAKIT_UI_TEXT_RASTERIZER, not RKUI_USER_CONFIG"
#endif
#define RKUI_TEXT_RASTERIZER RKUI_CMAKE_TEXT_RASTERIZER
#endif
#ifndef RKUI_TEXT_RASTERIZER
#define RKUI_TEXT_RASTERIZER RKUI_TEXT_RASTERIZER_FREETYPE
#endif
#if RKUI_TEXT_RASTERIZER != RKUI_TEXT_RASTERIZER_FREETYPE &&                                       \
    RKUI_TEXT_RASTERIZER != RKUI_TEXT_RASTERIZER_STB
#error "RKUI_TEXT_RASTERIZER must be RKUI_TEXT_RASTERIZER_FREETYPE or RKUI_TEXT_RASTERIZER_STB"
#endif
