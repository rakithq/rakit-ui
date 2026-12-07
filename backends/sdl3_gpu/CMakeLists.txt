# SDL3 GPU backend: draws a Rakit UI draw list with the SDL3 GPU API.
# The top-level CMakeLists.txt adds this folder only when it finds SDL3.
find_program(RAKIT_GLSLANG glslangValidator REQUIRED)

# Compile each GLSL shader to SPIR-V, and put the SPIR-V in a C header.
set(shader_headers "")
foreach(shader IN ITEMS solid.vert solid.frag glyph.frag glyph_coverage.frag)
    string(REPLACE "." "_" name "${shader}")
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/${name}.spv")
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${name}_spv.h")
    add_custom_command(
        OUTPUT "${header}"
        COMMAND "${RAKIT_GLSLANG}" -V --quiet -o "${spirv}"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${spirv} -DOUTPUT=${header} -DNAME=${name}_spv
            -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        DEPENDS "shaders/${shader}" "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMENT "Compiling shader ${shader}"
        VERBATIM)
    list(APPEND shader_headers "${header}")
endforeach()

add_library(rakit_ui_sdl3_gpu STATIC renderer.c ${shader_headers})
add_library(rakit::ui_sdl3_gpu ALIAS rakit_ui_sdl3_gpu)
target_include_directories(rakit_ui_sdl3_gpu
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rakit_ui_sdl3_gpu PUBLIC rakit::ui SDL3::SDL3)
