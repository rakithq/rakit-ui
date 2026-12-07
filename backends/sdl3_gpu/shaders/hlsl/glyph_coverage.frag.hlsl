// Reference fragment shader for RKUI_MATERIAL_GLYPH_COVERAGE, in HLSL: a
// glyph of small text from an atlas of coverage images at the size of device
// pixels. ../glyph_coverage.frag has the same code in GLSL.
#include "common.hlsli"
#include "text.hlsli"

// SDL GPU puts the samplers of a fragment shader in space 2.
Texture2D<float4> atlas : register(t0, space2);
SamplerState atlas_sampler : register(s0, space2);

float4 main(Varyings input) : SV_Target0 {
    float coverage = atlas.Sample(atlas_sampler, input.uv).r;
    return float4(input.color.rgb, input.color.a * correct(coverage, input.color.rgb));
}
