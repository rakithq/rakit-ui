# The third-party code of images: Wuffs for PNG files
# (docs/adr/0005-visual-style-materials.md).
#
# FetchContent downloads the single C file of the pinned stable release and
# checks its SHA-256. The library builds only its PNG decoder and the modules
# that the decoder needs. Wuffs makes no allocations: the library gives it all
# memory from the host allocator. For a build with no network, set
# FETCHCONTENT_SOURCE_DIR_RAKIT_UI_WUFFS to a folder with the same file.
#
# Makes this object library:
#   rakit_ui_wuffs  the Wuffs PNG decoder

include_guard(DIRECTORY)
include(FetchContent)

FetchContent_Declare(rakit_ui_wuffs
    URL https://raw.githubusercontent.com/google/wuffs/v0.3.6/release/c/wuffs-v0.3.c
    URL_HASH SHA256=8295f8cc851c6bc8bf6bd1720623372c6983a8c6dbd2875c5aace259d4b3c5d3
    DOWNLOAD_NO_EXTRACT ON
    SOURCE_SUBDIR rakit-no-build)
FetchContent_MakeAvailable(rakit_ui_wuffs)

# The modules of Wuffs that the library uses: the PNG decoder and what it
# needs. The declarations and the implementation must use the same list.
set(RAKIT_UI_WUFFS_MODULES
    WUFFS_CONFIG__MODULES
    WUFFS_CONFIG__MODULE__BASE
    WUFFS_CONFIG__MODULE__ADLER32
    WUFFS_CONFIG__MODULE__CRC32
    WUFFS_CONFIG__MODULE__DEFLATE
    WUFFS_CONFIG__MODULE__PNG
    WUFFS_CONFIG__MODULE__ZLIB)

add_library(rakit_ui_wuffs OBJECT "${PROJECT_SOURCE_DIR}/src/image/wuffs.c")
target_include_directories(rakit_ui_wuffs PRIVATE "${rakit_ui_wuffs_SOURCE_DIR}")
target_compile_definitions(rakit_ui_wuffs PRIVATE WUFFS_IMPLEMENTATION ${RAKIT_UI_WUFFS_MODULES})
_rakit_third_party_options(rakit_ui_wuffs)
