# SDL3 GPU backend: draws a Rakit UI draw list with the SDL3 GPU API.
# The top-level CMakeLists.txt adds this folder only when it finds SDL3.
#
# The shaders are Slang sources in shaders/slang. slangc compiles them to
# SPIR-V for the backend. The GLSL and HLSL references in shaders/ and
# shaders/hlsl come from the same sources (scripts/generate-reference-shaders.sh).
include(RakitSlang)

set(_slang_dir "${CMAKE_CURRENT_SOURCE_DIR}/shaders/slang")
set(_slang_modules "${_slang_dir}/shapes.slang" "${_slang_dir}/text.slang")

# NAME:STAGE:HEADER for each shader: the header has the SPIR-V for renderer.c.
set(shader_headers "")
foreach(entry IN ITEMS solid_vert:vertex:solid_vert solid:fragment:solid_frag
                       glyph:fragment:glyph_frag glyph_coverage:fragment:glyph_coverage_frag
                       textured:fragment:textured_frag rounded_box:fragment:rounded_box_frag
                       shadow:fragment:shadow_frag gradient:fragment:gradient_frag
                       nine_slice:fragment:nine_slice_frag)
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 stage)
    list(GET parts 2 output)
    set(spirv "${CMAKE_CURRENT_BINARY_DIR}/${output}.spv")
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${output}_spv.h")
    add_custom_command(
        OUTPUT "${header}"
        COMMAND "${RAKIT_SLANGC}" "${_slang_dir}/${name}.slang" -I "${_slang_dir}"
            -target spirv -entry main -stage ${stage} -o "${spirv}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${spirv} -DOUTPUT=${header} -DNAME=${output}_spv
            -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        DEPENDS "${_slang_dir}/${name}.slang" ${_slang_modules}
            "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMENT "Compiling shader ${name}.slang"
        VERBATIM)
    list(APPEND shader_headers "${header}")
endforeach()

add_library(rakit_ui_sdl3_gpu STATIC renderer.c ${shader_headers})
add_library(rakit::ui_sdl3_gpu ALIAS rakit_ui_sdl3_gpu)
target_include_directories(rakit_ui_sdl3_gpu
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rakit_ui_sdl3_gpu PUBLIC rakit::ui SDL3::SDL3)
