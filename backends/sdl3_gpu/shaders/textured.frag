// Reference fragment shader for RKUI_MATERIAL_TEXTURED: an image that fills
// the shape of the material data. The geometry is the rectangle of one copy
// of the image, and the copies repeat on the axes of the repeat flags.
#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

// SDL GPU puts the samplers of a fragment shader in set 2. The renderer gives
// a sampler with repeat on both axes.
layout(set = 2, binding = 0) uniform sampler2D image;

#include "material.glsl"

// The coverage of the copies on one axis: on an axis with no repeat, only the
// part from 0 to 1 has the image, with a soft edge of one pixel.
float axis_coverage(float place, float pixels_per_unit) {
    float inside = min(place, 1.0 - place) * pixels_per_unit;
    return clamp(inside + 0.5, 0.0, 1.0);
}

void main() {
    vec4 geometry = material.geometry;
    vec2 size = max(geometry.zw, vec2(1e-6));
    vec2 place = (in_uv - geometry.xy) / size;
    vec2 texture_size = vec2(textureSize(image, 0));
    vec2 pixels = size / pixel_size(in_uv);
    float coverage = shape_coverage(in_uv);
    vec2 coordinates = place;
    // With no repeat, the sample stays half a texel inside the image, so that
    // linear filtering does not take the other side of the image.
    vec2 half_texel = 0.5 / texture_size;
    if (!has_flag(flag_repeat_x)) {
        coverage *= axis_coverage(place.x, pixels.x);
        coordinates.x = clamp(place.x, half_texel.x, 1.0 - half_texel.x);
    }
    if (!has_flag(flag_repeat_y)) {
        coverage *= axis_coverage(place.y, pixels.y);
        coordinates.y = clamp(place.y, half_texel.y, 1.0 - half_texel.y);
    }
    // textureGrad with the derivatives of the place keeps the derivatives
    // smooth where a repeat starts again.
    vec4 texel = textureGrad(image, coordinates, dFdx(place), dFdy(place));
    out_color = straight(texel * vec4(in_color.rgb * in_color.a, in_color.a) * coverage);
}
