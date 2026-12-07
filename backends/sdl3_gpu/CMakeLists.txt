# SDL3 GPU backend: draws a Rakit UI draw list with the SDL3 GPU API.
# The top-level CMakeLists.txt adds this folder only when it finds SDL3.
find_program(RAKIT_GLSLANG glslangValidator REQUIRED)

# The reference shaders exist in GLSL (shaders/) and in HLSL (shaders/hlsl/).
# Both compile to SPIR-V with glslangValidator; this option selects the set
# that the backend uses. CI builds both, so that both stay correct.
set(RAKIT_UI_SHADER_LANGUAGE "GLSL" CACHE STRING "The source of the backend shaders: GLSL or HLSL")
set_property(CACHE RAKIT_UI_SHADER_LANGUAGE PROPERTY STRINGS GLSL HLSL)
if(NOT RAKIT_UI_SHADER_LANGUAGE MATCHES "^(GLSL|HLSL)$")
    message(FATAL_ERROR "RAKIT_UI_SHADER_LANGUAGE is '${RAKIT_UI_SHADER_LANGUAGE}': use GLSL or HLSL")
endif()

set(_shader_dir "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(_glsl_includes "${_shader_dir}/material.glsl")
set(_hlsl_includes "${_shader_dir}/hlsl/common.hlsli" "${_shader_dir}/hlsl/material.hlsli"
    "${_shader_dir}/hlsl/text.hlsli")

# Compile each shader to SPIR-V, and put the SPIR-V in a C header.
set(shader_headers "")
foreach(shader IN ITEMS solid.vert solid.frag glyph.frag glyph_coverage.frag textured.frag
                        rounded_box.frag shadow.frag gradient.frag nine_slice.frag)
    string(REPLACE "." "_" name "${shader}")
    string(REGEX REPLACE "^.*\\." "" stage "${shader}")
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/${name}.spv")
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${name}_spv.h")
    if(RAKIT_UI_SHADER_LANGUAGE STREQUAL "HLSL")
        # --auto-sampled-textures makes each Texture2D and SamplerState pair
        # one combined sampler, as SDL GPU needs.
        set(source "${_shader_dir}/hlsl/${shader}.hlsl")
        set(compile -D -V --quiet -S ${stage} -e main --auto-sampled-textures)
        set(includes ${_hlsl_includes})
    else()
        set(source "${_shader_dir}/${shader}")
        set(compile -V --quiet)
        set(includes ${_glsl_includes})
    endif()
    add_custom_command(
        OUTPUT "${header}"
        COMMAND "${RAKIT_GLSLANG}" ${compile} -o "${spirv}" "${source}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${spirv} -DOUTPUT=${header} -DNAME=${name}_spv
            -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        DEPENDS "${source}" ${includes} "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMENT "Compiling shader ${shader} (${RAKIT_UI_SHADER_LANGUAGE})"
        VERBATIM)
    list(APPEND shader_headers "${header}")
endforeach()

add_library(rakit_ui_sdl3_gpu STATIC renderer.c ${shader_headers})
add_library(rakit::ui_sdl3_gpu ALIAS rakit_ui_sdl3_gpu)
target_include_directories(rakit_ui_sdl3_gpu
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rakit_ui_sdl3_gpu PUBLIC rakit::ui SDL3::SDL3)
