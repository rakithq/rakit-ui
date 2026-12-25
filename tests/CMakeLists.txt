add_library(rakit_test_runner STATIC support/rakit_test_main.cpp)
target_include_directories(rakit_test_runner PUBLIC support)

# Self-test of the test runner.
add_executable(rakit_test_runner_cases runner/runner_cases.cpp)
target_link_libraries(rakit_test_runner_cases PRIVATE rakit_test_runner)
add_executable(rakit_test_runner_no_cases runner/no_cases.cpp)
target_link_libraries(rakit_test_runner_no_cases PRIVATE rakit_test_runner)
add_test(NAME rakit_test_runner_self_test
    COMMAND ${CMAKE_COMMAND}
        -DCASES=$<TARGET_FILE:rakit_test_runner_cases>
        -DNO_CASES=$<TARGET_FILE:rakit_test_runner_no_cases>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/runner/check_runner.cmake)

# Shared test code (docs/adr/0017-family-files-copied-into-each-library.md):
# the golden file compare and the counter of the global operator new. A test
# program that links the counter counts all its calls to operator new.
add_library(rakit_test_golden STATIC support/golden.cpp)
target_include_directories(rakit_test_golden PUBLIC support)
# The golden compare uses the standard C file functions, which MSVC marks as
# deprecated.
target_compile_definitions(rakit_test_golden PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)
add_library(rakit_test_new_counter STATIC support/global_new_counter.cpp)
target_include_directories(rakit_test_new_counter PUBLIC support)

# Self-test of the shared test code.
rakit_add_test(rakit_test_support_self_test
    SOURCES runner/support_cases.cpp
    LIBRARIES rakit_test_golden rakit_test_new_counter)
target_compile_definitions(rakit_test_support_self_test PRIVATE
    RAKIT_TEST_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/runner/golden"
    $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

# Headless test host: the host side of the C API.
add_library(rakit_ui_test_host STATIC
    support/browser_boxes.cpp
    support/test_host.cpp
    support/draw_list_text.cpp
    support/draw_list_image.cpp)
target_include_directories(rakit_ui_test_host PUBLIC support)
target_compile_definitions(rakit_ui_test_host PRIVATE
    RAKIT_UI_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    RAKIT_UI_BROWSER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/browser"
    RAKIT_UI_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    # Test code uses the standard C file functions, which MSVC marks as
    # deprecated.
    $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)
target_link_libraries(rakit_ui_test_host PUBLIC rakit::ui rakit_test_golden rakit_test_new_counter)

# Tests of the check scripts, with fake tools. They need a POSIX shell.
if(NOT WIN32)
    add_test(NAME rakit_check_scripts_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_scripts.sh ${PROJECT_SOURCE_DIR})
    add_test(NAME rakit_check_install_packages_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_install_packages.sh
            ${PROJECT_SOURCE_DIR})
    add_test(NAME rakit_check_family_files_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_family_files.sh ${PROJECT_SOURCE_DIR})
    add_test(NAME rakit_check_build_options_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_build_options.sh ${PROJECT_SOURCE_DIR})
    # The --options mode of the ABI check, with fake tools. It needs git.
    find_package(Git)
    if(Git_FOUND)
        add_test(NAME rakit_check_abi_check_test
            COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_abi_check.sh ${PROJECT_SOURCE_DIR})
    endif()
    add_test(NAME rakit_check_desktop_includes_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_desktop_includes.sh
            ${PROJECT_SOURCE_DIR})
    # No core file of this library includes a desktop header
    # (docs/adr/0019-desktop-helpers-as-family-files.md).
    add_test(NAME rakit_check_desktop_includes
        COMMAND sh ${PROJECT_SOURCE_DIR}/scripts/check-desktop-includes.sh
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
    # The build options of this library are in all the places that they must
    # be in, and no public header reads them (docs/c-api-rules.md, section 10).
    add_test(NAME rakit_check_build_options
        COMMAND sh ${PROJECT_SOURCE_DIR}/scripts/check-build-options.sh
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# Test of the changelog script, in a new git repository. It needs a POSIX
# shell and git.
find_package(Git)
if(Git_FOUND AND NOT WIN32)
    add_test(NAME rakit_check_changelog_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_changelog.sh ${PROJECT_SOURCE_DIR})
endif()

# Tests of the ABI struct check, with small ABI files, and of the benchmark
# comparison, with fake benchmark programs. They need Python 3.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND NOT WIN32)
    add_test(NAME rakit_check_abi_structs_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_abi_structs.sh ${PROJECT_SOURCE_DIR})
    add_test(NAME rakit_check_compare_benchmarks_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_compare_benchmarks.sh
            ${PROJECT_SOURCE_DIR})
    add_test(NAME rakit_check_run_all_test
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_run_all.sh ${PROJECT_SOURCE_DIR})
endif()

# The library gets no memory from the heap (docs/c-api-rules.md, rule 7.2),
# and a self-test shows that the check finds heap calls.
set(_text_targets rakit_ui_text rakit_ui_harfbuzz)
foreach(_target rakit_ui_freetype rakit_ui_stb)
    if(TARGET ${_target})
        list(APPEND _text_targets ${_target})
    endif()
endforeach()
rakit_add_heap_check(rakit_ui_heap_check
    TARGETS rakit_ui_core ${_text_targets} rakit_ui_image rakit_ui_wuffs rakit_ui)
add_library(rakit_heap_check_fixture OBJECT support/heap_check_fixture.cpp)
rakit_add_heap_check(rakit_heap_check_self_test TARGETS rakit_heap_check_fixture
    EXPECT_HEAP_CALLS)

# The game code of the menu sample (samples/menu), for its flow test.
add_library(rakit_ui_menu_game STATIC "${PROJECT_SOURCE_DIR}/samples/menu/menu_game.c")
target_include_directories(rakit_ui_menu_game PUBLIC "${PROJECT_SOURCE_DIR}/samples/menu")
target_link_libraries(rakit_ui_menu_game PUBLIC rakit::ui)

# The code of the text sample that scales a draw list (samples/text), for its
# test.
add_library(rakit_ui_scaled_list STATIC "${PROJECT_SOURCE_DIR}/samples/text/scaled_list.c")
target_include_directories(rakit_ui_scaled_list PUBLIC "${PROJECT_SOURCE_DIR}/samples/text")
target_link_libraries(rakit_ui_scaled_list PUBLIC rakit::ui)

# Main seam: the public C API, used the way a host uses it.
rakit_add_test(rakit_ui_capi_tests
    SOURCES
        capi/binding_tests.cpp
        capi/browser_tests.cpp
        capi/build_options_tests.cpp
        capi/context_tests.cpp
        capi/debug_tests.cpp
        capi/document_tests.cpp
        capi/dom_tests.cpp
        capi/draw_patch_tests.cpp
        capi/focus_tests.cpp
        capi/form_control_tests.cpp
        capi/frame_tests.cpp
        capi/framework_tests.cpp
        capi/input_tests.cpp
        capi/keyframe_tests.cpp
        capi/layout_tests.cpp
        capi/localization_tests.cpp
        capi/math_function_tests.cpp
        capi/menu_sample_tests.cpp
        capi/opacity_group_tests.cpp
        capi/press_tests.cpp
        capi/reload_tests.cpp
        capi/scaled_list_tests.cpp
        capi/selector_state_tests.cpp
        capi/style_tests.cpp
        capi/scroll_tests.cpp
        capi/sound_tests.cpp
        capi/stacking_tests.cpp
        capi/template_tests.cpp
        capi/text_tests.cpp
        capi/transform_hit_tests.cpp
        capi/transition_tests.cpp
        capi/version_tests.cpp
        capi/visual_style_tests.cpp
    LIBRARIES rakit_ui_test_host rakit_ui_menu_game rakit_ui_scaled_list
    SHARDS 16)

# Module seams: the C++ interfaces of core modules, for fast unit tests.
rakit_add_test(rakit_ui_unit_tests
    SOURCES
        unit/unit_tests.cpp
        unit/cascade_tests.cpp
        unit/animation_tests.cpp
        unit/color_mixes_tests.cpp
        unit/expression_tests.cpp
        unit/context_tests.cpp
        unit/font_tests.cpp
        unit/frame_tests.cpp
        unit/grid_tests.cpp
        unit/host_allocator_tests.cpp
        unit/html_parser_tests.cpp
        unit/layout_tests.cpp
        unit/length_formulas_tests.cpp
        unit/math_operations_tests.cpp
        unit/pictures_tests.cpp
        unit/scissor_tests.cpp
        unit/spatial_navigation_tests.cpp
        unit/track_lists_tests.cpp
    LIBRARIES rakit_ui_core rakit_ui_text rakit_ui_image rakit_ui_wuffs rakit_ui_test_host
        rakit_ui_backend_common)
# The bits that rkui_get_build_options() must give for the CMake options of
# this build.
if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "stb")
    set(_build_options RKUI_BUILD_OPTION_TEXT_RASTERIZER_STB)
else()
    set(_build_options 0U)
endif()
target_compile_definitions(rakit_ui_capi_tests PRIVATE RAKIT_TEST_BUILD_OPTIONS=${_build_options})
# Only FreeType gives hinted glyphs (docs/adr/0003-text-stack.md).
if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "freetype")
    target_compile_definitions(rakit_ui_unit_tests PRIVATE RAKIT_UI_TEST_HINTING)
    target_compile_definitions(rakit_ui_capi_tests PRIVATE RAKIT_UI_TEST_HINTING)
endif()

# The desktop helpers, with real files.
rakit_add_test(rakit_ui_desktop_tests
    SOURCES
        desktop/file_system_tests.cpp
        desktop/files_tests.cpp
        desktop/watch_list_tests.cpp
        desktop/watch_tests.cpp
    LIBRARIES rakit_ui_desktop rakit_ui_test_host)
# The tests of the desktop family files use the code in src/desktop/.
target_include_directories(rakit_ui_desktop_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
# The file watcher tests wait for short times, so no other test runs with them.
set_tests_properties(rakit_ui_desktop_tests PROPERTIES RUN_SERIAL ON)

# A C program that uses the C API. It checks that the header is valid C11 and
# that a C host can link the library.
add_executable(rakit_ui_c_host capi/c_host.c)
target_link_libraries(rakit_ui_c_host PRIVATE rakit::ui)
set_target_properties(rakit_ui_c_host PROPERTIES LINKER_LANGUAGE CXX)
add_test(NAME rakit_ui_c_host COMMAND rakit_ui_c_host)

# The library built as another build system builds it, with a user config
# file and none of the CMake files of the library (docs/c-api-rules.md,
# section 10). The project uses the third-party code that this build got.
#   rakit_ui_foreign_build           builds the library with stb_truetype
#                                    from tests/foreign_build/user_config.h,
#                                    and checks rkui_get_build_options()
#   rakit_ui_user_config_read        a user config file with #error stops the
#                                    build: the library reads the file
#   rakit_ui_build_option_conflict   an option from CMake and from the user
#                                    config file stops the build
#   rakit_ui_build_option_bad_value  an unknown value stops the build
set(_foreign_source "${CMAKE_CURRENT_SOURCE_DIR}/foreign_build")
set(_foreign_options
    -DCMAKE_BUILD_TYPE=Debug
    "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DCMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER}"
    "-DCMAKE_CXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER}"
    "-DRAKIT_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DRAKIT_HARFBUZZ_DIR=${rakit_ui_harfbuzz_SOURCE_DIR}"
    "-DRAKIT_WUFFS_DIR=${rakit_ui_wuffs_SOURCE_DIR}")
add_test(NAME rakit_ui_foreign_build
    COMMAND ${CMAKE_CTEST_COMMAND}
        --build-and-test "${_foreign_source}" "${CMAKE_CURRENT_BINARY_DIR}/foreign_build"
        --build-generator "${CMAKE_GENERATOR}"
        --build-options ${_foreign_options}
            "-DRAKIT_USER_CONFIG=${_foreign_source}/user_config.h"
            -DRAKIT_EXPECTED_BUILD_OPTIONS=RKUI_BUILD_OPTION_TEXT_RASTERIZER_STB
        --test-command ${CMAKE_CTEST_COMMAND} --output-on-failure)
# The other tests compile only the file of the build options.
function(_rakit_ui_build_option_test name config message)
    add_test(NAME ${name}
        COMMAND ${CMAKE_CTEST_COMMAND}
            --build-and-test "${_foreign_source}" "${CMAKE_CURRENT_BINARY_DIR}/${name}"
            --build-generator "${CMAKE_GENERATOR}"
            --build-options ${_foreign_options} -DRAKIT_CHECK_ONLY=ON
                "-DRAKIT_USER_CONFIG=${_foreign_source}/${config}" ${ARGN})
    set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${message}")
endfunction()
_rakit_ui_build_option_test(rakit_ui_user_config_read user_config_error.h
    "rakit test: the library reads the user config file")
_rakit_ui_build_option_test(rakit_ui_build_option_conflict user_config.h
    "RKUI_TEXT_RASTERIZER: set the CMake option RAKIT_UI_TEXT_RASTERIZER"
    "-DRAKIT_EXTRA_DEFINES=RKUI_CMAKE_TEXT_RASTERIZER=RKUI_TEXT_RASTERIZER_FREETYPE")
_rakit_ui_build_option_test(rakit_ui_build_option_bad_value user_config_bad_value.h
    "RKUI_TEXT_RASTERIZER must be RKUI_TEXT_RASTERIZER_FREETYPE or RKUI_TEXT_RASTERIZER_STB")

# The OpenGL backend, drawn with no window: EGL and Mesa, which draws in
# software. The tests need Linux and the EGL files.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(OpenGL COMPONENTS EGL)
endif()
if(OpenGL_EGL_FOUND)
    rakit_add_test(rakit_ui_opengl_tests
        SOURCES opengl/opengl_tests.cpp support/opengl_context.cpp
        LIBRARIES rakit::ui_opengl rakit_ui_test_host OpenGL::EGL)
    # The oldest versions that the backend supports.
    # One test asks for more memory than there is: the address sanitizer must
    # give null then, as malloc does.
    set(_mesa_software LIBGL_ALWAYS_SOFTWARE=1 ASAN_OPTIONS=allocator_may_return_null=1)
    set_tests_properties(rakit_ui_opengl_tests PROPERTIES ENVIRONMENT
        "${_mesa_software};MESA_GL_VERSION_OVERRIDE=3.3;MESA_GLES_VERSION_OVERRIDE=3.0")
    # The newest versions of Mesa, which have more states.
    add_test(NAME rakit_ui_opengl_latest_tests COMMAND rakit_ui_opengl_tests)
    set_tests_properties(rakit_ui_opengl_latest_tests PROPERTIES ENVIRONMENT "${_mesa_software}")
    # The oldest versions, with no extension that the backend uses.
    set(_extensions -GL_ARB_draw_buffers_blend -GL_OES_draw_buffers_indexed
        -GL_EXT_draw_buffers_indexed -GL_ARB_clip_control -GL_EXT_clip_control
        -GL_ARB_sample_shading -GL_OES_sample_shading -GL_ARB_ES3_compatibility
        -GL_EXT_depth_bounds_test)
    list(JOIN _extensions " " _extensions)
    add_test(NAME rakit_ui_opengl_plain_tests COMMAND rakit_ui_opengl_tests)
    set_tests_properties(rakit_ui_opengl_plain_tests PROPERTIES ENVIRONMENT
        "${_mesa_software};MESA_GL_VERSION_OVERRIDE=3.3;MESA_GLES_VERSION_OVERRIDE=3.0;MESA_EXTENSION_OVERRIDE=${_extensions}")
    if(RAKIT_UI_TEXT_RASTERIZER STREQUAL "freetype")
        target_compile_definitions(rakit_ui_opengl_tests PRIVATE RAKIT_UI_TEST_HINTING)
    endif()
endif()
