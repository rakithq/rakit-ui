# Sample programs. Each one runs next to its HTML and CSS files.
add_executable(first_box first_box/main.c)
target_link_libraries(first_box PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_custom_command(TARGET first_box POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/first_box/first_box.html" "$<TARGET_FILE_DIR:first_box>"
    VERBATIM)

# The text sample uses the fonts of the browser fixtures.
add_executable(text text/main.c)
target_link_libraries(text PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_custom_command(TARGET text POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/text/text.html" "${CMAKE_CURRENT_SOURCE_DIR}/text/text.css"
        "$<TARGET_FILE_DIR:text>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:text>/fonts"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Regular.ttf"
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Bold.ttf"
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Italic.ttf"
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/Letters-Italic.ttf"
        "$<TARGET_FILE_DIR:text>/fonts"
    VERBATIM)

# The styles sample: each visual style, with its images and the fonts of the
# browser fixtures.
add_executable(styles styles/main.c)
target_link_libraries(styles PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_custom_command(TARGET styles POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/styles.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/styles.css" "$<TARGET_FILE_DIR:styles>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:styles>/images"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/images/picture.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/styles/images/frame.png" "$<TARGET_FILE_DIR:styles>/images"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:styles>/fonts"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Regular.ttf"
        "${PROJECT_SOURCE_DIR}/tests/browser/fonts/NotoSans-Bold.ttf"
        "$<TARGET_FILE_DIR:styles>/fonts"
    VERBATIM)
