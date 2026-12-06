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
    "Build the SDL3 GPU backend and the sample programs (needs SDL3 and glslangValidator)" OFF)

# The core: all behavior, in C++. Internal; tests at module seams use it.
add_library(rakit_ui_core OBJECT
    src/core/cascade.cpp
    src/core/context.cpp
    src/core/css_parser.cpp
    src/core/css_tokenizer.cpp
    src/core/document.cpp
    src/core/html_parser.cpp
    src/core/layout.cpp
    src/core/media_query.cpp
    src/core/style.cpp
    src/core/user_agent_sheet.cpp)
target_include_directories(rakit_ui_core PUBLIC include src)
target_compile_definitions(rakit_ui_core PRIVATE
    $<$<BOOL:${BUILD_SHARED_LIBS}>:RKUI_SHARED RKUI_BUILD>)

# The public library: the stable C API over the core.
add_library(rakit_ui
    src/capi/context.cpp
    src/capi/version.cpp
    $<TARGET_OBJECTS:rakit_ui_core>)
add_library(rakit::ui ALIAS rakit_ui)
target_include_directories(rakit_ui PRIVATE src)
rakit_configure_library(rakit_ui PREFIX RKUI VERSION ${PROJECT_VERSION})

# Desktop helpers: the default desktop file interface. The only module that
# calls the operating system, so it is a library of its own.
add_library(rakit_ui_desktop
    src/desktop/files.cpp)
add_library(rakit::ui_desktop ALIAS rakit_ui_desktop)
rakit_configure_library(rakit_ui_desktop PREFIX RKUI_DESKTOP VERSION ${PROJECT_VERSION})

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
