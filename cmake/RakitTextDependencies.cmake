# The third-party code of the text module: HarfBuzz for shaping, and FreeType
# or stb_truetype for glyph outlines (docs/adr/0003-text-stack.md).
#
# FetchContent downloads the pinned release archives and checks their SHA-256.
# The library builds them with its own targets and flags, not with their build
# systems, so that their memory goes through the host allocator. For a build
# with no network, set FETCHCONTENT_SOURCE_DIR_RAKIT_UI_HARFBUZZ and
# FETCHCONTENT_SOURCE_DIR_RAKIT_UI_FREETYPE to folders with the same releases.
#
# The first server of FreeType is sometimes down, so FreeType has a second
# address. CMake tries it when the first one fails or sends nothing for 30 s.
#
# Makes these object libraries:
#   rakit_ui_harfbuzz  HarfBuzz
#   rakit_ui_freetype  FreeType, only when RAKIT_UI_TEXT_RASTERIZER is freetype
#   rakit_ui_stb       stb_truetype, only when RAKIT_UI_TEXT_RASTERIZER is stb

include_guard(DIRECTORY)
include(FetchContent)

set(RAKIT_UI_TEXT_RASTERIZER "freetype" CACHE STRING
    "The code that reads glyph outlines: freetype, or stb (stb_truetype, for trusted fonts only)")
set_property(CACHE RAKIT_UI_TEXT_RASTERIZER PROPERTY STRINGS freetype stb)
if(NOT RAKIT_UI_TEXT_RASTERIZER MATCHES "^(freetype|stb)$")
    message(FATAL_ERROR
        "RAKIT_UI_TEXT_RASTERIZER is '${RAKIT_UI_TEXT_RASTERIZER}': use freetype or stb")
endif()

# SOURCE_SUBDIR names a folder with no CMakeLists.txt, so that FetchContent
# only gets the files and does not add the build of the project.
FetchContent_Declare(rakit_ui_harfbuzz
    URL https://github.com/harfbuzz/harfbuzz/releases/download/15.2.0/harfbuzz-15.2.0.tar.xz
    URL_HASH SHA256=e2ec49090744383cdbe7df808c1cedaafba06a97be8dc4211fe546ba585f12cb
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SOURCE_SUBDIR rakit-no-build)
set(_rakit_text_dependencies rakit_ui_harfbuzz)
if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "freetype")
    FetchContent_Declare(rakit_ui_freetype
        URL https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.xz
            https://downloads.sourceforge.net/project/freetype/freetype2/2.14.3/freetype-2.14.3.tar.xz
        URL_HASH SHA256=36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f
        INACTIVITY_TIMEOUT 30
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SOURCE_SUBDIR rakit-no-build)
    list(APPEND _rakit_text_dependencies rakit_ui_freetype)
endif()
FetchContent_MakeAvailable(${_rakit_text_dependencies})

# Third-party code keeps its own style, so the project warnings do not apply
# to it. The other options (no exceptions, no RTTI, sanitizers) stay.
function(_rakit_third_party_options target)
    get_directory_property(options COMPILE_OPTIONS)
    list(FILTER options EXCLUDE REGEX "(^|[:>])[-/]W")
    if(MSVC)
        list(APPEND options /w)
    else()
        list(APPEND options -w)
        # FreeType adds zero to null pointers, which Clang's undefined
        # behavior check reports; the C standard libraries of all targets
        # accept it.
        if("undefined" IN_LIST RAKIT_SANITIZE)
            list(APPEND options -fno-sanitize=pointer-overflow)
        endif()
    endif()
    set_target_properties(${target} PROPERTIES COMPILE_OPTIONS "${options}")
endfunction()

# HarfBuzz as its one-file build. The hb_*_impl names send its memory calls to
# src/text/memory.cpp.
add_library(rakit_ui_harfbuzz OBJECT "${rakit_ui_harfbuzz_SOURCE_DIR}/src/harfbuzz.cc")
target_include_directories(rakit_ui_harfbuzz SYSTEM PUBLIC "${rakit_ui_harfbuzz_SOURCE_DIR}/src")
target_compile_definitions(rakit_ui_harfbuzz PRIVATE
    HB_LEAN
    hb_malloc_impl=rakit_ui_hb_malloc
    hb_calloc_impl=rakit_ui_hb_calloc
    hb_realloc_impl=rakit_ui_hb_realloc
    hb_free_impl=rakit_ui_hb_free)
_rakit_third_party_options(rakit_ui_harfbuzz)
if(MSVC)
    target_compile_options(rakit_ui_harfbuzz PRIVATE /bigobj)
endif()

if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "freetype")
    # Only the modules for TrueType and CFF fonts and the auto-hinter: the
    # library reads outlines and makes its glyph images itself, so it needs
    # no renderer.
    # src/text/freetype/ has the module list, the options, a system file
    # with no heap and no file access, and the base module with a fix.
    set(_ft "${rakit_ui_freetype_SOURCE_DIR}/src")
    add_library(rakit_ui_freetype OBJECT
        "${_ft}/autofit/autofit.c"
        "${PROJECT_SOURCE_DIR}/src/text/freetype/ftbase.c"
        "${_ft}/base/ftbitmap.c"
        "${_ft}/base/ftdebug.c"
        "${_ft}/base/ftinit.c"
        "${_ft}/base/ftmm.c"
        "${_ft}/cff/cff.c"
        "${_ft}/psaux/psaux.c"
        "${_ft}/pshinter/pshinter.c"
        "${_ft}/psnames/psnames.c"
        "${_ft}/sfnt/sfnt.c"
        "${_ft}/truetype/truetype.c"
        "${PROJECT_SOURCE_DIR}/src/text/freetype/system.c")
    target_include_directories(rakit_ui_freetype SYSTEM PUBLIC
        "${PROJECT_SOURCE_DIR}/src/text/freetype"
        "${rakit_ui_freetype_SOURCE_DIR}/include")
    # src/text/freetype/ftbase.c includes base/ftbase.c of the release.
    target_include_directories(rakit_ui_freetype PRIVATE "${_ft}")
    target_compile_definitions(rakit_ui_freetype
        PUBLIC
            "FT_CONFIG_OPTIONS_H=<rakit_ftoption.h>"
            "FT_CONFIG_MODULES_H=<rakit_ftmodule.h>"
        PRIVATE FT2_BUILD_LIBRARY)
    _rakit_third_party_options(rakit_ui_freetype)
endif()

if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "stb")
    # stb_truetype is one header in third_party/stb, with no download.
    add_library(rakit_ui_stb OBJECT "${PROJECT_SOURCE_DIR}/src/text/stb_truetype.c")
    target_include_directories(rakit_ui_stb SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/third_party/stb")
    _rakit_third_party_options(rakit_ui_stb)
endif()
