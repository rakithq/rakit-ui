// Reference fragment shader for RKUI_MATERIAL_GLYPH, in HLSL: a glyph from an
// atlas of signed distance fields. ../glyph.frag has the same code in GLSL.
#include "common.hlsli"
#include "text.hlsli"

// SDL GPU puts the samplers of a fragment shader in space 2.
Texture2D<float4> atlas : register(t0, space2);
SamplerState atlas_sampler : register(s0, space2);

float4 main(Varyings input) : SV_Target0 {
    float d = atlas.Sample(atlas_sampler, input.uv).r;
    float w = fwidth(d);
    float coverage = w > 0.0 ? saturate((d - 0.5) / w + 0.5) : step(0.5, d);
    return float4(input.color.rgb, input.color.a * correct(coverage, input.color.rgb));
}
