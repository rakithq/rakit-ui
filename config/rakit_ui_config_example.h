/*
 * An example user config file for Rakit UI.
 *
 * A build that does not use the CMake files of the library can set the build
 * options in one file of its own:
 *
 * 1. Copy this file into your project, for example as my_rakit_ui_config.h.
 * 2. Remove the comment marks of the options that you want to change, and
 *    set their values.
 * 3. Compile all source files of the library with
 *    RKUI_USER_CONFIG="my_rakit_ui_config.h" (for example
 *    -DRKUI_USER_CONFIG='"my_rakit_ui_config.h"'), and put the folder of the
 *    file on the include path.
 *
 * With the CMake files of the library, use the CMake options instead. An
 * option that the user config file and a CMake option both set stops the
 * build. The options never change the public header or the ABI, so a host
 * needs none of them. rkui_get_build_options() tells the options of a
 * compiled library.
 *
 * tests/foreign_build/CMakeLists.txt shows a build with a user config file:
 * the source files, the include folders and the settings of the third-party
 * code.
 */

/*
 * RKUI_TEXT_RASTERIZER: the code that reads glyph outlines.
 *   RKUI_TEXT_RASTERIZER_FREETYPE  FreeType (default). It checks font files
 *                                  and gives light hinting. Compile the
 *                                  FreeType files that
 *                                  cmake/RakitTextDependencies.cmake lists.
 *   RKUI_TEXT_RASTERIZER_STB       stb_truetype (third_party/stb). It needs
 *                                  no download, but it does not check font
 *                                  files: use it only with fonts that you
 *                                  trust. It gives no hinting.
 * CMake option: RAKIT_UI_TEXT_RASTERIZER (freetype or stb).
 */
/* #define RKUI_TEXT_RASTERIZER RKUI_TEXT_RASTERIZER_STB */
