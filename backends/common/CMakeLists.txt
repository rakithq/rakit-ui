# The code of the backends that calls no graphics API: the scissor rules, the
# uniform blocks, the copy of the draw list and the texture updates. It needs
# no SDL and no GPU. A build compiles it only when a backend or a test links
# it.
add_library(rakit_ui_backend_common STATIC EXCLUDE_FROM_ALL
    frame.c
    scissor.c
    texture_updates.c
    uniforms.c)
target_include_directories(rakit_ui_backend_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(rakit_ui_backend_common PUBLIC rakit::ui)
