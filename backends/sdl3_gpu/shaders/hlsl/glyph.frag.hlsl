// Generated from slang/glyph.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#pragma pack_matrix(column_major)
#ifdef SLANG_HLSL_ENABLE_NVAPI
#include "nvHLSLExtns.h"
#endif

#ifndef __DXC_VERSION_MAJOR
// warning X3557: loop doesn't seem to do anything, forcing loop to unroll
#pragma warning(disable : 3557)
#endif

Texture2D<float4 > atlas_texture_0 : register(t0);

SamplerState atlas_sampler_0 : register(s0);

float correct_0(float a_0, float3 color_0)
{
    float text_0 = pow(dot(pow(color_0, (float3)1.2000000476837158f), float3(0.2125999927520752f, 0.71520000696182251f, 0.072200000286102295f)), 0.83333331346511841f);
    float background_0 = 1.0f - text_0;
    float linear_text_0 = pow(text_0, 1.2000000476837158f);
    float linear_background_0 = pow(background_0, 1.2000000476837158f);
    float boosted_0 = a_0 + (1.0f - a_0) * 0.20000000298023224f * linear_background_0 * a_0;
    float _S1 = text_0 - background_0;
    if((abs(_S1)) < 0.00390625f)
    {
        return boosted_0;
    }
    return clamp((pow(linear_text_0 * boosted_0 + (1.0f - boosted_0) * linear_background_0, 0.83333331346511841f) - background_0) / _S1, 0.0f, 1.0f);
}

struct Varyings_0
{
    float4 position_0 : SV_Position;
    float4 color_1 : COLOR0;
    float2 uv_0 : TEXCOORD0;
};

float4 main(Varyings_0 input_0) : SV_TARGET
{
    float2 _S2 = input_0.uv_0;
    ;
    float d_0 = atlas_texture_0.Sample(atlas_sampler_0, _S2).x;
    float w_0 = (fwidth((d_0)));
    float coverage_0;
    if(w_0 > 0.0f)
    {
        coverage_0 = clamp((d_0 - 0.5f) / w_0 + 0.5f, 0.0f, 1.0f);
    }
    else
    {
        coverage_0 = step(0.5f, d_0);
    }
    return float4(input_0.color_1.xyz, input_0.color_1.w * correct_0(coverage_0, input_0.color_1.xyz));
}

