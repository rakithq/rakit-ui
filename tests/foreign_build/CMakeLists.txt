# The library as another build system builds it: a plain list of the source
# files, the include folders, the settings of the third-party code and a user
# config file, with none of the CMake files or options of the library
# (docs/c-api-rules.md, section 10). The tests rakit_ui_foreign_build,
# rakit_ui_user_config_read, rakit_ui_build_option_conflict and
# rakit_ui_build_option_bad_value build this project with
# `ctest --build-and-test` (tests/CMakeLists.txt).
#
# The project uses stb_truetype (third_party/stb) in place of FreeType, so it
# needs only HarfBuzz and Wuffs. A build with FreeType also compiles the
# FreeType files that cmake/RakitTextDependencies.cmake lists.
#
# Cache variables:
#   RAKIT_SOURCE_DIR              the source folder of the library
#   RAKIT_HARFBUZZ_DIR            the source folder of HarfBuzz 15.2.0
#   RAKIT_WUFFS_DIR               the folder of wuffs-v0.3.c
#   RAKIT_USER_CONFIG             the user config file (RKUI_USER_CONFIG)
#   RAKIT_EXPECTED_BUILD_OPTIONS  the bits that rkui_get_build_options() must
#                                 give for the options of that file
#   RAKIT_CHECK_ONLY              ON: compile only the file of the build
#                                 options, with RAKIT_EXTRA_DEFINES
#   RAKIT_EXTRA_DEFINES           more definitions for that file
cmake_minimum_required(VERSION 3.28)
project(rakit_ui_foreign_build LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# The library does not use C++ modules, so skip the module dependency scan.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(RAKIT_SOURCE_DIR "" CACHE PATH "The source folder of the library")
set(RAKIT_HARFBUZZ_DIR "" CACHE PATH "The source folder of HarfBuzz")
set(RAKIT_WUFFS_DIR "" CACHE PATH "The folder of wuffs-v0.3.c")
set(RAKIT_USER_CONFIG "" CACHE FILEPATH "The user config file")
set(RAKIT_EXPECTED_BUILD_OPTIONS "0U" CACHE STRING
    "The bits that rkui_get_build_options() must give")
option(RAKIT_CHECK_ONLY "Compile only the file of the build options" OFF)
set(RAKIT_EXTRA_DEFINES "" CACHE STRING "More definitions for the file of the build options")

set(_source "${RAKIT_SOURCE_DIR}")
set(_user_config "RKUI_USER_CONFIG=\"${RAKIT_USER_CONFIG}\"")

if(RAKIT_CHECK_ONLY)
    add_library(foreign_check OBJECT "${_source}/src/capi/build_options.cpp")
    target_include_directories(foreign_check PRIVATE "${_source}/include" "${_source}/src")
    target_compile_definitions(foreign_check PRIVATE "${_user_config}" ${RAKIT_EXTRA_DEFINES})
    return()
endif()

# The modules of Wuffs that the library uses. The PNG code and the Wuffs code
# must use the same list.
set(_wuffs_modules
    WUFFS_CONFIG__MODULES
    WUFFS_CONFIG__MODULE__BASE
    WUFFS_CONFIG__MODULE__ADLER32
    WUFFS_CONFIG__MODULE__CRC32
    WUFFS_CONFIG__MODULE__DEFLATE
    WUFFS_CONFIG__MODULE__PNG
    WUFFS_CONFIG__MODULE__ZLIB)

# All source files of the library. A file for a build option that is off
# compiles to nothing, so a build can take all of them.
file(GLOB _library_sources CONFIGURE_DEPENDS
    "${_source}/src/capi/*.cpp"
    "${_source}/src/core/*.cpp"
    "${_source}/src/image/*.c"
    "${_source}/src/image/*.cpp"
    "${_source}/src/text/*.c"
    "${_source}/src/text/*.cpp")
add_library(foreign_rakit_ui STATIC
    ${_library_sources}
    "${RAKIT_HARFBUZZ_DIR}/src/harfbuzz.cc")
target_include_directories(foreign_rakit_ui
    PUBLIC "${_source}/include"
    PRIVATE
        "${_source}/src"
        "${_source}/third_party/stb"
        "${RAKIT_HARFBUZZ_DIR}/src"
        "${RAKIT_WUFFS_DIR}")
target_compile_definitions(foreign_rakit_ui PRIVATE "${_user_config}" ${_wuffs_modules})
# HarfBuzz: the small build, with its memory through src/text/memory.cpp.
# Wuffs: the implementation goes into src/image/wuffs.c only.
set_source_files_properties("${RAKIT_HARFBUZZ_DIR}/src/harfbuzz.cc" PROPERTIES
    COMPILE_DEFINITIONS
        "HB_LEAN;hb_malloc_impl=rakit_ui_hb_malloc;hb_calloc_impl=rakit_ui_hb_calloc;hb_realloc_impl=rakit_ui_hb_realloc;hb_free_impl=rakit_ui_hb_free")
set_source_files_properties("${_source}/src/image/wuffs.c" PROPERTIES
    COMPILE_DEFINITIONS WUFFS_IMPLEMENTATION)
if(MSVC)
    target_compile_options(foreign_rakit_ui PRIVATE /bigobj /utf-8)
endif()

add_executable(foreign_host foreign_host.c)
target_link_libraries(foreign_host PRIVATE foreign_rakit_ui)
target_compile_definitions(foreign_host PRIVATE
    "RAKIT_EXPECTED_BUILD_OPTIONS=${RAKIT_EXPECTED_BUILD_OPTIONS}")
# The static library needs the C++ standard library.
set_target_properties(foreign_host PROPERTIES LINKER_LANGUAGE CXX)

enable_testing()
add_test(NAME foreign_host COMMAND foreign_host)
