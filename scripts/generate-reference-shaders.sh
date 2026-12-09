#!/bin/sh
# Makes the GLSL, HLSL and MSL reference shaders of the SDL3 GPU backend from
# their Slang sources (backends/sdl3_gpu/shaders/slang): GLSL in shaders/, HLSL
# in shaders/hlsl/ and MSL (Metal) in shaders/msl/. The generated files are in
# the repository, so that an engine developer can read and copy them; CI runs
# this script and fails when a file changes.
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
mkdir -p "$shaders/hlsl" "$shaders/msl"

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
