# The commit of the benchmark build, for the results: a header that
# write_commit.cmake writes again at each build. The script gets the git that
# the configure found: in script mode, CMake does not search the places of a
# Git for Windows install, only PATH.
find_package(Git QUIET)
set(RAKIT_BENCH_COMMIT_DIR "${CMAKE_CURRENT_BINARY_DIR}/commit")
add_custom_target(rakit_bench_commit
    COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
        -DOUTPUT=${RAKIT_BENCH_COMMIT_DIR}/bench_commit.hpp
        -P "${CMAKE_CURRENT_SOURCE_DIR}/write_commit.cmake"
    BYPRODUCTS "${RAKIT_BENCH_COMMIT_DIR}/bench_commit.hpp"
    VERBATIM)

# Copies the screens of one library form and the fonts to screens/DEST next
# to a program, at each build, so that a changed screen is there also when
# the program is not built again. A second form, when given, goes over the
# first one: the Chrome pages over the HTML screens.
function(rakit_bench_copy_screens target dest form)
    set(_to "$<TARGET_FILE_DIR:${target}>/screens/${dest}")
    set(_over "")
    if(ARGC GREATER 3)
        set(_over COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/screens/${ARGV3}" "${_to}")
    endif()
    add_custom_target(${target}_screens ALL
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_to}/fonts"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/screens/${form}"
            "${_to}"
        ${_over}
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Regular.ttf"
            "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Bold.ttf"
            "${_to}/fonts"
        VERBATIM)
    add_dependencies(${target} ${target}_screens)
    # Windows finds a DLL next to the program, so the SDL3 DLL goes there.
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:SDL3::SDL3>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()

if(RAKIT_UI_BUILD_BENCHMARKS)
    add_executable(rakit_ui_benchmarks capi/capi_benchmarks.cpp)
    target_link_libraries(rakit_ui_benchmarks PRIVATE rakit::ui)
    target_include_directories(rakit_ui_benchmarks PRIVATE "${RAKIT_BENCH_COMMIT_DIR}")
    add_dependencies(rakit_ui_benchmarks rakit_bench_commit)
    target_compile_definitions(rakit_ui_benchmarks PRIVATE
        RAKIT_BENCH_FONTS="${PROJECT_SOURCE_DIR}/tests/browser/fonts")
endif()

if(RAKIT_UI_BUILD_COMPARISON)
    find_package(SDL3 3.2 REQUIRED CONFIG COMPONENTS SDL3)
    if(NOT TARGET rakit::ui_sdl3_gpu)
        add_subdirectory("${PROJECT_SOURCE_DIR}/backends/sdl3_gpu"
            "${CMAKE_BINARY_DIR}/backends/sdl3_gpu")
    endif()

    add_library(rakit_bench_harness STATIC comparison/harness.cpp)
    target_include_directories(rakit_bench_harness PUBLIC comparison screens)
    target_link_libraries(rakit_bench_harness PUBLIC SDL3::SDL3)
    target_compile_features(rakit_bench_harness PUBLIC cxx_std_23)
    if(WIN32)
        target_link_libraries(rakit_bench_harness PRIVATE psapi)
    endif()

    add_executable(rakit_bench_rakit comparison/rakit_runner.cpp)
    target_link_libraries(rakit_bench_rakit PRIVATE rakit_bench_harness rakit::ui rakit::ui_desktop
        rakit::ui_sdl3_gpu)
    target_include_directories(rakit_bench_rakit PRIVATE "${RAKIT_BENCH_COMMIT_DIR}")
    add_dependencies(rakit_bench_rakit rakit_bench_commit)
    rakit_bench_copy_screens(rakit_bench_rakit html html)

    # RmlUi (MIT license), pinned by release and hash. It needs FreeType: the
    # one of the system, or else the release that the text module uses, built
    # with its own CMake files (for example on Windows).
    include(FetchContent)
    # After the first configure, the cache names the fetched target, and
    # FindFreetype then finds it: so fetch it again, also then.
    if(NOT RAKIT_BENCH_FREETYPE_FETCHED)
        find_package(Freetype QUIET)
    endif()
    if(RAKIT_BENCH_FREETYPE_FETCHED OR NOT Freetype_FOUND)
        set(RAKIT_BENCH_FREETYPE_FETCHED ON CACHE INTERNAL "")
        set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
        set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
        set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
        set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
        set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
        FetchContent_Declare(rakit_bench_freetype
            URL https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.xz
                https://downloads.sourceforge.net/project/freetype/freetype2/2.14.3/freetype-2.14.3.tar.xz
            URL_HASH SHA256=36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f
            INACTIVITY_TIMEOUT 30
            DOWNLOAD_EXTRACT_TIMESTAMP ON
            EXCLUDE_FROM_ALL)
        set(_shared ${BUILD_SHARED_LIBS})
        set(BUILD_SHARED_LIBS OFF)
        FetchContent_MakeAvailable(rakit_bench_freetype)
        set(BUILD_SHARED_LIBS ${_shared})
        # FindFreetype in RmlUi then takes this target.
        add_library(Freetype::Freetype ALIAS freetype)
        set(FREETYPE_LIBRARY freetype CACHE STRING "" FORCE)
        set(FREETYPE_INCLUDE_DIR_ft2build "${rakit_bench_freetype_SOURCE_DIR}/include" CACHE PATH "" FORCE)
        set(FREETYPE_INCLUDE_DIR_freetype2 "${rakit_bench_freetype_SOURCE_DIR}/include" CACHE PATH "" FORCE)
    endif()
    set(_shared ${BUILD_SHARED_LIBS})
    set(BUILD_SHARED_LIBS OFF)
    set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
    set(RMLUI_COMPILER_OPTIONS OFF CACHE BOOL "" FORCE)
    set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(rakit_bench_rmlui
        URL https://github.com/mikke89/RmlUi/archive/refs/tags/6.3.tar.gz
        URL_HASH SHA256=d977298bb6147610e5984d5db85ddf284020d655a8713913f6982074f1dbdede
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(rakit_bench_rmlui)
    set(BUILD_SHARED_LIBS ${_shared})

    add_executable(rakit_bench_rmlui comparison/rmlui_runner.cpp
        "${rakit_bench_rmlui_SOURCE_DIR}/Backends/RmlUi_Renderer_SDL_GPU.cpp")
    target_include_directories(rakit_bench_rmlui PRIVATE comparison/no_image
        "${rakit_bench_rmlui_SOURCE_DIR}/Backends")
    target_link_libraries(rakit_bench_rmlui PRIVATE rakit_bench_harness RmlUi::RmlUi)
    rakit_bench_copy_screens(rakit_bench_rmlui rmlui rmlui)

    # Dear ImGui (MIT license), pinned by release and hash: a reference point
    # only. It has no build of its own: the program compiles its files.
    FetchContent_Declare(rakit_bench_imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
        URL_HASH SHA256=ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
    FetchContent_MakeAvailable(rakit_bench_imgui)
    set(_imgui "${rakit_bench_imgui_SOURCE_DIR}")
    add_executable(rakit_bench_imgui comparison/imgui_runner.cpp
        "${_imgui}/imgui.cpp" "${_imgui}/imgui_draw.cpp" "${_imgui}/imgui_tables.cpp"
        "${_imgui}/imgui_widgets.cpp" "${_imgui}/backends/imgui_impl_sdlgpu3.cpp")
    target_include_directories(rakit_bench_imgui PRIVATE "${_imgui}" "${_imgui}/backends")
    target_link_libraries(rakit_bench_imgui PRIVATE rakit_bench_harness)
    # Only the fonts: the screens are code.
    rakit_bench_copy_screens(rakit_bench_imgui imgui imgui)

    # CEF (BSD license), from a CEF binary distribution that the developer
    # downloads from https://cef-builds.spotifycdn.com and names with
    # RAKIT_UI_BENCH_CEF_ROOT. The program uses the CEF build settings (on
    # Windows, the static C runtime), so it compiles the harness itself.
    set(RAKIT_UI_BENCH_CEF_ROOT "" CACHE PATH "A CEF binary distribution for the CEF benchmark")
    if(RAKIT_UI_BENCH_CEF_ROOT)
        set(CEF_ROOT "${RAKIT_UI_BENCH_CEF_ROOT}")
        list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
        find_package(CEF REQUIRED)
        # The top CMake file of the distribution makes this target, not FindCEF.
        ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
        add_subdirectory("${CEF_LIBCEF_DLL_WRAPPER_PATH}" libcef_dll_wrapper)
        add_executable(rakit_bench_cef comparison/cef_runner.cpp comparison/harness.cpp)
        SET_EXECUTABLE_TARGET_PROPERTIES(rakit_bench_cef)
        target_include_directories(rakit_bench_cef PRIVATE comparison "${CEF_ROOT}")
        target_link_libraries(rakit_bench_cef PRIVATE libcef_lib libcef_dll_wrapper SDL3::SDL3
            ${CEF_STANDARD_LIBS})
        target_compile_features(rakit_bench_cef PRIVATE cxx_std_23)
        if(WIN32)
            target_link_libraries(rakit_bench_cef PRIVATE psapi)
        endif()
        COPY_FILES(rakit_bench_cef "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}"
            "$<TARGET_FILE_DIR:rakit_bench_cef>")
        COPY_FILES(rakit_bench_cef "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}"
            "$<TARGET_FILE_DIR:rakit_bench_cef>")
        rakit_bench_copy_screens(rakit_bench_cef cef html chrome)
    endif()
endif()
