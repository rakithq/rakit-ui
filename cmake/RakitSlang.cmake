# The Slang compiler of the SDL3 GPU backend: slangc of a pinned release of
# github.com/shader-slang/slang (docs/adr/0005-visual-style-materials.md).
#
# FetchContent downloads the release package of the host platform and checks
# its SHA-256. Only the build uses slangc: it compiles the Slang shaders to
# SPIR-V and MSL, and scripts/generate-reference-shaders.sh makes the GLSL,
# HLSL and MSL references with it. To use another slangc of the same version,
# set RAKIT_SLANGC.
#
# Sets RAKIT_SLANGC, the path of slangc.

include_guard(DIRECTORY)
include(FetchContent)

set(RAKIT_SLANGC "" CACHE FILEPATH "slangc of Slang 2026.23.1; empty: download it")
if(NOT RAKIT_SLANGC)
    set(_slang_release "https://github.com/shader-slang/slang/releases/download/v2026.23.1")
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        set(_slang_url "${_slang_release}/slang-2026.23.1-linux-x86_64-glibc-2.28.tar.gz")
        set(_slang_hash 1027518f8cb6930142f5dd6323bb22151c6cf0faa24dd0cd83c80f3ee8522f42)
        set(_slang_program slangc)
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows" AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
        set(_slang_url "${_slang_release}/slang-2026.23.1-windows-x86_64.zip")
        set(_slang_hash 88957ecbd51e0c45f6eab1c884138dc8a8f77a7f6b8963c9f01931a12e2eca43)
        set(_slang_program slangc.exe)
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_slang_url "${_slang_release}/slang-2026.23.1-macos-aarch64.tar.gz")
        set(_slang_hash 34b09a55e2c3b1417e11846a259638f178b725c74613b04e863c095016fb21c6)
        set(_slang_program slangc)
    else()
        message(FATAL_ERROR "no pinned Slang release for this host: set RAKIT_SLANGC to slangc 2026.23.1")
    endif()
    FetchContent_Declare(rakit_ui_slang
        URL "${_slang_url}"
        URL_HASH SHA256=${_slang_hash}
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SOURCE_SUBDIR rakit-no-build)
    FetchContent_MakeAvailable(rakit_ui_slang)
    set(RAKIT_SLANGC "${rakit_ui_slang_SOURCE_DIR}/bin/${_slang_program}")
endif()
