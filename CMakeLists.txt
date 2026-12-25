cmake_minimum_required(VERSION 3.28)

# The public header holds the version number.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/include/rakit_ui.h" _version_lines
    REGEX "^#define RKUI_VERSION_(MAJOR|MINOR|PATCH) +[0-9]+")
foreach(_line IN LISTS _version_lines)
    if(_line MATCHES "^#define RKUI_VERSION_(MAJOR|MINOR|PATCH) +([0-9]+)")
        set(_version_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
    endif()
endforeach()

project(rakit_ui
    VERSION ${_version_MAJOR}.${_version_MINOR}.${_version_PATCH}
    DESCRIPTION "Rakit UI"
    LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(RakitBuild)

option(RAKIT_UI_BUILD_TESTS "Build the tests of Rakit UI" ${PROJECT_IS_TOP_LEVEL})
option(RAKIT_UI_BUILD_SAMPLES
    "Build the SDL3 GPU backend and the sample programs (needs SDL3; downloads slangc)" OFF)
option(RAKIT_UI_BUILD_WEB_DEMO "Build the WebAssembly program of the web demo (needs Emscripten)" OFF)
option(RAKIT_UI_BUILD_BENCHMARKS "Build the benchmarks of the C API (for development only)" OFF)
option(RAKIT_UI_BUILD_COMPARISON
    "Build the benchmark that compares Rakit UI with other UI libraries (for development only; needs SDL3; downloads the other libraries)"
    OFF)

# The core: all behavior, in C++. Internal; tests at module seams use it.
add_library(rakit_ui_core OBJECT
    src/core/animation.cpp
    src/core/animations.cpp
    src/core/binding.cpp
    src/core/box_transform.cpp
    src/core/cascade.cpp
    src/core/color.cpp
    src/core/color_mixes.cpp
    src/core/color_space.cpp
    src/core/context.cpp
    src/core/css_parser.cpp
    src/core/css_tokenizer.cpp
    src/core/css_units.cpp
    src/core/debug_overlay.cpp
    src/core/decimal.cpp
    src/core/document.cpp
    src/core/dom_edits.cpp
    src/core/easing.cpp
    src/core/expression.cpp
    src/core/form_controls.cpp
    src/core/grid.cpp
    src/core/grid_tracks.cpp
    src/core/html_parser.cpp
    src/core/inline_content.cpp
    src/core/layout.cpp
    src/core/length_formulas.cpp
    src/core/listeners.cpp
    src/core/localization.cpp
    src/core/math_functions.cpp
    src/core/math_operations.cpp
    src/core/media_query.cpp
    src/core/memory_meter.cpp
    src/core/models.cpp
    src/core/opacity_groups.cpp
    src/core/shape_cache.cpp
    src/core/spatial_navigation.cpp
    src/core/style.cpp
    src/core/templates.cpp
    src/core/track_lists.cpp
    src/core/transitions.cpp
    src/core/user_agent_sheet.cpp)
target_include_directories(rakit_ui_core PUBLIC include src)
target_compile_definitions(rakit_ui_core PRIVATE
    $<$<BOOL:${BUILD_SHARED_LIBS}>:RKUI_SHARED RKUI_BUILD>)

# The text module: fonts, shaping and glyph images, over HarfBuzz and FreeType
# or stb_truetype (docs/adr/0003-text-stack.md). Internal, as the core.
include(RakitTextDependencies)
add_library(rakit_ui_text OBJECT
    src/text/coverage.cpp
    src/text/font.cpp
    src/text/glyph_atlas.cpp
    src/text/memory.cpp
    src/text/raster_${RAKIT_UI_TEXT_RASTERIZER}.cpp
    src/text/sdf.cpp)
target_include_directories(rakit_ui_text PUBLIC include src)
target_link_libraries(rakit_ui_text PRIVATE rakit_ui_harfbuzz)
# The CMake value of the build option RKUI_TEXT_RASTERIZER
# (src/rkui_build_options.h).
string(TOUPPER "RKUI_TEXT_RASTERIZER_${RAKIT_UI_TEXT_RASTERIZER}" _text_rasterizer)
set(RAKIT_UI_BUILD_OPTIONS RKUI_CMAKE_TEXT_RASTERIZER=${_text_rasterizer})
target_compile_definitions(rakit_ui_text PRIVATE ${RAKIT_UI_BUILD_OPTIONS})
if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "freetype")
    target_link_libraries(rakit_ui_text PRIVATE rakit_ui_freetype)
    set(RAKIT_UI_RASTER_OBJECTS $<TARGET_OBJECTS:rakit_ui_freetype>)
    # Not built: it only gives clang-tidy the compile command of the other
    # rasterizer, which needs no download.
    add_library(rakit_ui_text_stb_commands OBJECT EXCLUDE_FROM_ALL src/text/raster_stb.cpp)
    target_include_directories(rakit_ui_text_stb_commands PRIVATE include src)
    target_compile_definitions(rakit_ui_text_stb_commands PRIVATE
        RKUI_CMAKE_TEXT_RASTERIZER=RKUI_TEXT_RASTERIZER_STB)
    target_include_directories(rakit_ui_text_stb_commands SYSTEM PRIVATE third_party/stb
        "${rakit_ui_harfbuzz_SOURCE_DIR}/src")
else()
    target_link_libraries(rakit_ui_text PRIVATE rakit_ui_stb)
    target_include_directories(rakit_ui_stb PRIVATE src)
    target_compile_definitions(rakit_ui_stb PRIVATE ${RAKIT_UI_BUILD_OPTIONS})
    set(RAKIT_UI_RASTER_OBJECTS $<TARGET_OBJECTS:rakit_ui_stb>)
endif()
# The objects of the text module and of its third-party code.
set(RAKIT_UI_TEXT_OBJECTS
    $<TARGET_OBJECTS:rakit_ui_text>
    $<TARGET_OBJECTS:rakit_ui_harfbuzz>
    ${RAKIT_UI_RASTER_OBJECTS})

# The image module: PNG files through Wuffs
# (docs/adr/0005-visual-style-materials.md). Internal, as the core.
include(RakitImageDependencies)
add_library(rakit_ui_image OBJECT
    src/image/png.cpp)
target_include_directories(rakit_ui_image PUBLIC include src)
target_include_directories(rakit_ui_image SYSTEM PRIVATE "${rakit_ui_wuffs_SOURCE_DIR}")
target_compile_definitions(rakit_ui_image PRIVATE ${RAKIT_UI_WUFFS_MODULES})
set(RAKIT_UI_IMAGE_OBJECTS
    $<TARGET_OBJECTS:rakit_ui_image>
    $<TARGET_OBJECTS:rakit_ui_wuffs>)

# The public library: the stable C API over the core.
add_library(rakit_ui
    src/capi/build_options.cpp
    src/capi/context.cpp
    src/capi/debug.cpp
    src/capi/version.cpp
    $<TARGET_OBJECTS:rakit_ui_core>
    ${RAKIT_UI_TEXT_OBJECTS}
    ${RAKIT_UI_IMAGE_OBJECTS})
add_library(rakit::ui ALIAS rakit_ui)
target_include_directories(rakit_ui PRIVATE src)
target_compile_definitions(rakit_ui PRIVATE ${RAKIT_UI_BUILD_OPTIONS})
rakit_configure_library(rakit_ui PREFIX RKUI VERSION ${PROJECT_VERSION})

# Desktop helpers: the default desktop file interface and the file watch for
# hot reload. The only module that calls the operating system, so it is a
# library of its own. The generic code comes from the desktop family files
# (docs/adr/0019-desktop-helpers-as-family-files.md).
add_library(rakit_ui_desktop
    src/desktop/file_system.cpp
    src/desktop/files.cpp
    src/desktop/native_path.cpp
    src/desktop/watch.cpp
    src/desktop/watch_list.cpp)
add_library(rakit::ui_desktop ALIAS rakit_ui_desktop)
target_include_directories(rakit_ui_desktop PRIVATE src)
rakit_configure_library(rakit_ui_desktop PREFIX RKUI_DESKTOP VERSION ${PROJECT_VERSION})
# The watch tells the context about changes.
target_link_libraries(rakit_ui_desktop PUBLIC rakit_ui)

# The OpenGL backend, and the code that the backends share. Nothing builds them
# until a target links them.
add_subdirectory(backends/common)
add_subdirectory(backends/opengl)

if(RAKIT_UI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(RAKIT_UI_BUILD_SAMPLES)
    find_package(SDL3 3.2 CONFIG COMPONENTS SDL3)
    if(SDL3_FOUND)
        add_subdirectory(backends/sdl3_gpu)
        add_subdirectory(samples)
    else()
        message(WARNING "RAKIT_UI_BUILD_SAMPLES is ON, but SDL3 3.2 or later was not found: "
            "the SDL3 GPU backend and the samples are not built. Set SDL3_DIR or SDL3_ROOT.")
    endif()
endif()

if(RAKIT_UI_BUILD_WEB_DEMO)
    add_subdirectory(web)
endif()

if(RAKIT_UI_BUILD_BENCHMARKS OR RAKIT_UI_BUILD_COMPARISON)
    add_subdirectory(benchmarks)
endif()
