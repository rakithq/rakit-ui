# Sample programs. Each one runs next to its HTML and CSS files.
add_executable(first_box first_box/main.c)
target_link_libraries(first_box PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_custom_command(TARGET first_box POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/first_box/first_box.html" "$<TARGET_FILE_DIR:first_box>"
    VERBATIM)

# The text, styles and menu samples use the fonts of the browser fixtures, from
# one folder next to the programs. One target copies them: when each sample
# copies the same files after its link, two copies can run at the same time,
# and one of them can fail.
set(sample_fonts
    "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Regular.ttf"
    "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Bold.ttf"
    "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Italic.ttf"
    "${PROJECT_SOURCE_DIR}/tests/browser/fonts/Letters-Italic.ttf")
add_custom_target(sample_fonts
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:first_box>/fonts"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${sample_fonts}
        "$<TARGET_FILE_DIR:first_box>/fonts"
    COMMENT "Copying the fonts of the samples"
    VERBATIM)

# scaled_list.c has no SDL code, and a test of the C API also uses it.
add_executable(text text/main.c text/scaled_list.c)
target_link_libraries(text PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_dependencies(text sample_fonts)
add_custom_command(TARGET text POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/text/text.html" "${CMAKE_CURRENT_SOURCE_DIR}/text/text.css"
        "$<TARGET_FILE_DIR:text>"
    VERBATIM)

# The styles sample: each visual style, with its images and the fonts of the
# browser fixtures.
add_executable(styles styles/main.c)
target_link_libraries(styles PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_dependencies(styles sample_fonts)
add_custom_command(TARGET styles POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/styles.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/styles.css" "$<TARGET_FILE_DIR:styles>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:styles>/images"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/images/picture.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/images/frame.png" "$<TARGET_FILE_DIR:styles>/images"
    VERBATIM)

# The menu sample: a main menu and a settings screen from one HTML file and
# one CSS file, with the fonts of the browser fixtures. menu_game.c is the
# game side, which the flow test of the C API also uses.
add_executable(menu menu/main.c menu/menu_game.c menu/menu_input.c menu/menu_sounds.c)
target_link_libraries(menu PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_dependencies(menu sample_fonts)
add_custom_command(TARGET menu POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/menu/menu.html" "${CMAKE_CURRENT_SOURCE_DIR}/menu/menu.css"
        "$<TARGET_FILE_DIR:menu>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/menu/sounds" "$<TARGET_FILE_DIR:menu>/sounds"
    VERBATIM)

set(samples first_box text styles menu)

# The OpenGL menu sample: the menu over a 3D scene of plain OpenGL, with the
# files of the menu sample. The library does not support OpenGL on macOS
# (docs/adr/0016-macos-through-ci.md).
if(NOT APPLE)
    add_executable(opengl_menu opengl_menu/main.c opengl_menu/scene.c menu/menu_game.c
        menu/menu_input.c)
    target_include_directories(opengl_menu PRIVATE menu)
    target_link_libraries(opengl_menu PRIVATE rakit::ui rakit::ui_desktop rakit::ui_opengl
        SDL3::SDL3)
    # The menu sample copies menu.html, menu.css and the fonts.
    add_dependencies(opengl_menu menu)
    list(APPEND samples opengl_menu)
endif()

# Windows finds a DLL next to the program, so the SDL3 DLL goes next to the
# samples. Without it, a sample does not start, and each sample test runs
# until its timeout. One target copies the DLL for all samples: they are in
# the same folder, and two copies of one file at the same time can fail.
if(WIN32)
    add_custom_target(rakit_ui_samples_sdl3_dll
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:SDL3::SDL3>" "$<TARGET_FILE_DIR:first_box>"
        VERBATIM)
    foreach(sample IN LISTS samples)
        add_dependencies(${sample} rakit_ui_samples_sdl3_dll)
    endforeach()
endif()

# The input of both menu samples, with events of SDL3 and no display.
if(RAKIT_UI_BUILD_TESTS)
    add_executable(rakit_ui_menu_input_tests menu/menu_game.c menu/menu_input.c
        "${PROJECT_SOURCE_DIR}/tests/samples/menu_input_tests.c")
    target_include_directories(rakit_ui_menu_input_tests PRIVATE menu)
    target_link_libraries(rakit_ui_menu_input_tests PRIVATE rakit::ui rakit::ui_desktop SDL3::SDL3)
    # The menu sample copies menu.html, menu.css and the fonts.
    add_dependencies(rakit_ui_menu_input_tests menu)
    add_test(NAME rakit_ui_menu_input_tests COMMAND rakit_ui_menu_input_tests)
    set_tests_properties(rakit_ui_menu_input_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy"
        TIMEOUT 60)
    if(WIN32)
        add_dependencies(rakit_ui_menu_input_tests rakit_ui_samples_sdl3_dll)
    endif()
endif()

# --frames takes digits only, from 1 to 100000. A sample checks it before it
# starts SDL, so these tests need no GPU.
if(RAKIT_UI_BUILD_TESTS)
    function(add_frames_test sample name value)
        add_test(NAME ${sample}_frames_rejects_${name} COMMAND ${sample} --frames "${value}")
        set_tests_properties(${sample}_frames_rejects_${name} PROPERTIES
            PASS_REGULAR_EXPRESSION "the frames must be from 1 to 100000" TIMEOUT 10)
    endfunction()
    foreach(sample IN LISTS samples)
        add_frames_test(${sample} zero "0")
        add_frames_test(${sample} too_many "100001")
        add_frames_test(${sample} letter_after "5x")
        add_frames_test(${sample} fraction "3.9")
        add_frames_test(${sample} plus "+2")
        add_frames_test(${sample} space " 2")
        add_frames_test(${sample} wrap "-4294967295")
        add_frames_test(${sample} empty "")
    endforeach()
endif()
