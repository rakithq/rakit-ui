// Reference fragment shader for RKUI_MATERIAL_NINE_SLICE: an image in nine
// parts that fills the shape of the material data. The corners keep their
// size, the sides stretch on one axis, and the center stretches on both.
#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

// SDL GPU puts the samplers of a fragment shader in set 2.
layout(set = 2, binding = 0) uniform sampler2D image;

#include "material.glsl"

// Changes a place on one axis of the box (from `low` to `high`) to a texture
// coordinate. `start` and `end` are the sizes of the two sides on the screen;
// `start_texture` and `end_texture` are the insets in texture coordinates.
float slice_axis(float place, float low, float high, float start, float end,
                 float start_texture, float end_texture) {
    float size = high - low;
    // When the sides do not fit, they get smaller by the same factor.
    float factor = start + end > size ? size / max(start + end, 1e-6) : 1.0;
    start *= factor;
    end *= factor;
    float local = place - low;
    if (local < start) {
        return local / max(start, 1e-6) * start_texture;
    }
    if (local > size - end) {
        return 1.0 - (size - local) / max(end, 1e-6) * end_texture;
    }
    float middle = max(size - start - end, 1e-6);
    return start_texture + (local - start) / middle * (1.0 - start_texture - end_texture);
}

void main() {
    vec4 rect = material.shape_rect;
    vec4 slice = material.slice;
    vec4 widths = material.slice_widths;
    vec2 coordinates = vec2(
        slice_axis(in_uv.x, rect.x, rect.x + rect.z, widths.w, widths.y, slice.w, slice.y),
        slice_axis(in_uv.y, rect.y, rect.y + rect.w, widths.x, widths.z, slice.x, slice.z));
    vec4 texel = texture(image, coordinates);
    out_color = straight(texel * vec4(in_color.rgb * in_color.a, in_color.a) * shape_coverage(in_uv));
}
