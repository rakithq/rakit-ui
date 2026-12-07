// Reference fragment shader for RKUI_MATERIAL_TEXTURED, in HLSL: an image
// that fills the shape of the material data. ../textured.frag has the same
// code in GLSL.
#include "material.hlsli"

// SDL GPU puts the samplers of a fragment shader in space 2. The renderer
// gives a sampler with repeat on both axes.
Texture2D<float4> image : register(t0, space2);
SamplerState image_sampler : register(s0, space2);

// The coverage of the copies on one axis: on an axis with no repeat, only the
// part from 0 to 1 has the image, with a soft edge of one pixel.
float axis_coverage(float place, float pixels_per_unit) {
    float inside = min(place, 1.0 - place) * pixels_per_unit;
    return saturate(inside + 0.5);
}

float4 main(Varyings input) : SV_Target0 {
    float2 size = max(geometry.zw, 1e-6);
    float2 place = (input.uv - geometry.xy) / size;
    float2 texture_size;
    image.GetDimensions(texture_size.x, texture_size.y);
    float2 pixels = size / pixel_size(input.uv);
    float coverage = shape_coverage(input.uv);
    float2 coordinates = place;
    // With no repeat, the sample stays half a texel inside the image, so that
    // linear filtering does not take the other side of the image.
    float2 half_texel = 0.5 / texture_size;
    if (!has_flag(flag_repeat_x)) {
        coverage *= axis_coverage(place.x, pixels.x);
        coordinates.x = clamp(place.x, half_texel.x, 1.0 - half_texel.x);
    }
    if (!has_flag(flag_repeat_y)) {
        coverage *= axis_coverage(place.y, pixels.y);
        coordinates.y = clamp(place.y, half_texel.y, 1.0 - half_texel.y);
    }
    // SampleGrad with the derivatives of the place keeps the derivatives
    // smooth where a repeat starts again.
    float4 texel = image.SampleGrad(image_sampler, coordinates, ddx(place), ddy(place));
    return straight(texel * float4(input.color.rgb * input.color.a, input.color.a) * coverage);
}
