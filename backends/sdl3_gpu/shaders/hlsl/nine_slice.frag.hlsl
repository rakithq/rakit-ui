// Reference fragment shader for RKUI_MATERIAL_NINE_SLICE, in HLSL: an image
// in nine parts that fills the shape of the material data.
// ../nine_slice.frag has the same code in GLSL.
#include "material.hlsli"

// SDL GPU puts the samplers of a fragment shader in space 2.
Texture2D<float4> image : register(t0, space2);
SamplerState image_sampler : register(s0, space2);

// Changes a place on one axis of the box (from `low` to `high`) to a texture
// coordinate. `start` and `end` are the sizes of the two sides on the screen;
// `start_texture` and `end_texture` are the insets in texture coordinates.
float slice_axis(float place, float low, float high, float start, float end, float start_texture,
                 float end_texture) {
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

float4 main(Varyings input) : SV_Target0 {
    float4 rect = shape_rect;
    float2 coordinates = float2(
        slice_axis(input.uv.x, rect.x, rect.x + rect.z, slice_widths.w, slice_widths.y, slice.w,
                   slice.y),
        slice_axis(input.uv.y, rect.y, rect.y + rect.w, slice_widths.x, slice_widths.z, slice.x,
                   slice.z));
    float4 texel = image.Sample(image_sampler, coordinates);
    return straight(texel * float4(input.color.rgb * input.color.a, input.color.a) *
                    shape_coverage(input.uv));
}
