# Sample programs. Each one runs next to its HTML and CSS files.
add_executable(first_box first_box/main.c)
target_link_libraries(first_box PRIVATE rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu)
add_custom_command(TARGET first_box POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/first_box/first_box.html" "$<TARGET_FILE_DIR:first_box>"
    VERBATIM)
