#!/bin/sh
# Makes the GLSL, HLSL and MSL reference shaders of the SDL3 GPU backend from
# their Slang sources (backends/sdl3_gpu/shaders/slang): GLSL in shaders/, HLSL
# in shaders/hlsl/ and MSL (Metal) in shaders/msl/. It also makes the fragment
# shaders of the OpenGL backend (backends/opengl/shaders). The generated files
# are in the repository, so that an engine developer can read and copy them; CI
# runs this script and fails when a file changes.
#
# The GLSL of slangc is for Vulkan. For OpenGL 3.3, the script removes the
# bindings with descriptor sets and the locations of the inputs, and names the
# inputs as the outputs of backends/opengl/shaders/vertex.vert.
#
# Metal does not accept "main" as a function name, so the entry point of each
# MSL shader is "main_0".
#
#   scripts/generate-reference-shaders.sh SLANGC
#
# SLANGC is the slangc program of the pinned Slang release: CMake downloads it
# into the build folder (cmake/RakitSlang.cmake).
#
# Exit status: 0 on success, 2 on a usage or tool error.
set -eu

if [ $# -ne 1 ] || [ ! -x "$1" ]; then
    echo "usage: $0 SLANGC" >&2
    exit 2
fi
slangc=$1
root=$(cd "$(dirname "$0")/.." && pwd)
shaders="$root/backends/sdl3_gpu/shaders"
opengl="$root/backends/opengl/shaders"
mkdir -p "$shaders/hlsl" "$shaders/msl" "$opengl"

# Writes the OpenGL shader FILE from the GLSL shader GLSL. NAME is the name of
# the Slang source.
write_opengl() { # NAME GLSL FILE
    {
        echo "#version 330 core"
        sed -n '1,2p' "$2"
        sed -E \
            -e '1,2d' \
            -e '/^#version /d' \
            -e '/^layout\(row_major\) buffer;$/d' \
            -e '/^layout\(binding = [0-9]+, set = [0-9]+\)$/d' \
            -e '/^layout\(location = [0-9]+\)$/{N;s/^.*\n(in )/\1/;}' \
            -e 's/input_(color|uv|point)_0/varying_\1/g' "$2"
    } > "$3"
    # A new slangc can write the text in another way.
    if grep -E 'set = |binding = |#version 450|input_[a-z]+_0' "$3" >&2; then
        echo "$0: $1: these lines are not for OpenGL 3.3" >&2
        exit 2
    fi
}

# NAME STAGE OUTPUT: each shader, its stage and the base name of its output.
while read -r name stage output; do
    source="$shaders/slang/$name.slang"
    for target in glsl hlsl metal; do
        case $target in
            glsl) file="$shaders/$output" ;;
            hlsl) file="$shaders/hlsl/$output.hlsl" ;;
            metal) file="$shaders/msl/$output.metal" ;;
        esac
        {
            echo "// Generated from slang/$name.slang by scripts/generate-reference-shaders.sh."
            echo "// Do not change this file: change the Slang source and run the script."
        } > "$file"
        "$slangc" "$source" -I "$shaders/slang" -line-directive-mode none -target "$target" \
            -entry main -stage "$stage" -warnings-disable 40100 -o "$file.part" || exit 2
        cat "$file.part" >> "$file"
        rm "$file.part"
    done
    if [ "$stage" = fragment ]; then
        write_opengl "$name" "$shaders/$output" "$opengl/$output"
    fi
done <<'LIST'
solid_vert vertex solid.vert
solid fragment solid.frag
glyph fragment glyph.frag
glyph_coverage fragment glyph_coverage.frag
textured fragment textured.frag
rounded_box fragment rounded_box.frag
shadow fragment shadow.frag
gradient fragment gradient.frag
nine_slice fragment nine_slice.frag
LIST
