#!/bin/sh
# Makes the GLSL and HLSL reference shaders of the SDL3 GPU backend from their
# Slang sources (backends/sdl3_gpu/shaders/slang): GLSL in shaders/ and HLSL
# in shaders/hlsl/. The generated files are in the repository, so that an
# engine developer can read and copy them; CI runs this script and fails when
# a file changes.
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

# NAME STAGE OUTPUT: each shader, its stage and the base name of its output.
while read -r name stage output; do
    source="$shaders/slang/$name.slang"
    for target in glsl hlsl; do
        if [ "$target" = glsl ]; then
            file="$shaders/$output"
        else
            file="$shaders/hlsl/$output.hlsl"
        fi
        {
            echo "// Generated from slang/$name.slang by scripts/generate-reference-shaders.sh."
            echo "// Do not change this file: change the Slang source and run the script."
        } > "$file"
        "$slangc" "$source" -I "$shaders/slang" -line-directive-mode none -target "$target" \
            -entry main -stage "$stage" -o "$file.part" || exit 2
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
