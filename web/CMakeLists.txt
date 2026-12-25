# The WebAssembly program of the web demo: the game sides of the menu sample and
# of the HUD, with the OpenGL backend on a WebGL 2 canvas. web/build.mjs puts the
# page around it (web/README.md).
if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "RAKIT_UI_BUILD_WEB_DEMO needs Emscripten (web/README.md)")
endif()

add_executable(rakit_ui_web_demo
    demo.c
    examples/hud/hud_game.c
    "${PROJECT_SOURCE_DIR}/samples/menu/menu_game.c")
target_include_directories(rakit_ui_web_demo PRIVATE
    examples/hud
    "${PROJECT_SOURCE_DIR}/samples/menu")
target_link_libraries(rakit_ui_web_demo PRIVATE rakit::ui rakit::ui_opengl)
# The suffix .mjs makes a JavaScript module.
set_target_properties(rakit_ui_web_demo PROPERTIES OUTPUT_NAME rakit_ui_demo SUFFIX .mjs)
target_link_options(rakit_ui_web_demo PRIVATE
    # The library is C++, and the files of this program are C.
    -sDEFAULT_TO_CXX
    -sMIN_WEBGL_VERSION=2
    -sMAX_WEBGL_VERSION=2
    -sGL_ENABLE_GET_PROC_ADDRESS=1
    -sALLOW_MEMORY_GROWTH=1
    # A page can have 256 levels of elements, and the layout and the drawing
    # call themselves for each level. That does not fit in the 64 KB that
    # Emscripten gives, and a stack that is too small damages other memory.
    -sSTACK_SIZE=1MB
    -sENVIRONMENT=web
    -sFILESYSTEM=0
    # The parts that the page (web/src/drawing.js) uses.
    -sINCOMING_MODULE_JS_API=canvas,locateFile
    -sEXPORTED_RUNTIME_METHODS=ccall
    "SHELL:--js-library \"${CMAKE_CURRENT_SOURCE_DIR}/demo_library.js\"")
set_property(TARGET rakit_ui_web_demo APPEND PROPERTY
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/demo_library.js")

# The page shows the licenses of the parts that it contains, and the program
# contains code of Emscripten.
set(emscripten "${EMSCRIPTEN_ROOT_PATH}")
add_custom_command(TARGET rakit_ui_web_demo POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:rakit_ui_web_demo>/licenses"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${emscripten}/LICENSE"
        "$<TARGET_FILE_DIR:rakit_ui_web_demo>/licenses/emscripten.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${emscripten}/system/lib/libc/musl/COPYRIGHT"
        "$<TARGET_FILE_DIR:rakit_ui_web_demo>/licenses/musl.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${emscripten}/system/lib/libcxx/LICENSE.TXT"
        "$<TARGET_FILE_DIR:rakit_ui_web_demo>/licenses/llvm.txt"
    VERBATIM)
