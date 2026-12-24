# SDL3 GPU backend: draws a Rakit UI draw list with the SDL3 GPU API.
# The top-level CMakeLists.txt adds this folder only when it finds SDL3.
#
# The shaders are Slang sources in shaders/slang. slangc compiles them to
# SPIR-V (Vulkan) and MSL (Metal) for the backend. The GLSL, HLSL and MSL
# references in shaders/, shaders/hlsl and shaders/msl come from the same
# sources (scripts/generate-reference-shaders.sh).
include(RakitSlang)

set(_slang_dir "${CMAKE_CURRENT_SOURCE_DIR}/shaders/slang")
set(_slang_modules "${_slang_dir}/shapes.slang" "${_slang_dir}/text.slang")

# NAME:STAGE:HEADER for each shader: HEADER_spv.h has the SPIR-V and
# HEADER_msl.h the MSL source for renderer.c.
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
    set(msl "${CMAKE_CURRENT_BINARY_DIR}/${output}.metal")
    set(spirv_header "${CMAKE_CURRENT_BINARY_DIR}/${output}_spv.h")
    set(msl_header "${CMAKE_CURRENT_BINARY_DIR}/${output}_msl.h")
    # Metal does not accept "main" as a function name: slangc names the MSL
    # entry point "main_0" and warns (warning 40100).
    add_custom_command(
        OUTPUT "${spirv_header}" "${msl_header}"
        COMMAND "${RAKIT_SLANGC}" "${_slang_dir}/${name}.slang" -I "${_slang_dir}"
            -target spirv -entry main -stage ${stage} -o "${spirv}"
        COMMAND "${RAKIT_SLANGC}" "${_slang_dir}/${name}.slang" -I "${_slang_dir}"
            -line-directive-mode none -target metal -entry main -stage ${stage}
            -warnings-disable 40100 -o "${msl}"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${spirv} -DOUTPUT=${spirv_header}
            -DNAME=${output}_spv -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMAND "${CMAKE_COMMAND}" -DINPUT=${msl} -DOUTPUT=${msl_header} -DNAME=${output}_msl
            -P "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        DEPENDS "${_slang_dir}/${name}.slang" ${_slang_modules}
            "${PROJECT_SOURCE_DIR}/cmake/RakitEmbedFile.cmake"
        COMMENT "Compiling shader ${name}.slang"
        VERBATIM)
    list(APPEND shader_headers "${spirv_header}" "${msl_header}")
endforeach()

add_library(rakit_ui_sdl3_gpu STATIC renderer.c ${shader_headers})
add_library(rakit::ui_sdl3_gpu ALIAS rakit_ui_sdl3_gpu)
target_include_directories(rakit_ui_sdl3_gpu
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(rakit_ui_sdl3_gpu
    PUBLIC rakit::ui SDL3::SDL3
    PRIVATE rakit_ui_backend_common)
