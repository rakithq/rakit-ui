# OpenGL backend: draws a Rakit UI draw list in the OpenGL context of the host
# (OpenGL 3.3 core or OpenGL ES 3.0). It needs no OpenGL library, no SDL and no
# slangc: the host gives the OpenGL functions, and the shaders are in the
# repository (scripts/generate-reference-shaders.sh). A build compiles it only
# when a target links it.

set(shader_headers "")
foreach(shader IN ITEMS vertex.vert solid.frag glyph.frag glyph_coverage.frag textured.frag
                        rounded_box.frag shadow.frag gradient.frag nine_slice.frag)
    string(REPLACE "." "_" name "${shader}")
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}")
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${name}_glsl.h")
    add_custom_command(
        OUTPUT "${header}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${source} -DOUTPUT=${header} -DNAME=${name}_glsl
            -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        DEPENDS "${source}" "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMENT "Embedding shader ${shader}"
        VERBATIM)
    list(APPEND shader_headers "${header}")
endforeach()

add_library(rakit_ui_opengl STATIC EXCLUDE_FROM_ALL
    gl.c
    renderer.c
    state.c
    ${shader_headers})
add_library(rakit::ui_opengl ALIAS rakit_ui_opengl)
target_include_directories(rakit_ui_opengl
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rakit_ui_opengl
    PUBLIC rakit::ui
    PRIVATE rakit_ui_backend_common)
