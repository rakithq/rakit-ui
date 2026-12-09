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

struct Clip_0
{
    float4 rect_0;
    float4  radii_0[2L];
    float4 matrix_0;
    float4 offset_kind_0;
};

cbuffer clip_0 : register(b1)
{
    Clip_0 clip_0;
}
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

float pixel_size_0(float2 p_0)
{
    return max(0.5f * (length(ddx(p_0)) + length(ddy(p_0))), 9.99999997475242708e-07f);
}

float2 corner_radii_0(float2 offset_0, float4 radii_top_0, float4 radii_bottom_0)
{
    float2 _S2;
    if((offset_0.x) < 0.0f)
    {
        if((offset_0.y) < 0.0f)
        {
            _S2 = radii_top_0.xy;
        }
        else
        {
            _S2 = radii_bottom_0.zw;
        }
        return _S2;
    }
    if((offset_0.y) < 0.0f)
    {
        _S2 = radii_top_0.zw;
    }
    else
    {
        _S2 = radii_bottom_0.xy;
    }
    return _S2;
}

float rounded_rect_distance_0(float2 p_1, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_1.zw * 0.5f;
    float2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    float2 _S3 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    float2 edge_0 = abs(offset_1) - half_size_0;
    float2 q_0 = edge_0 + _S3;
    bool _S4;
    if((q_0.x) > 0.0f)
    {
        _S4 = (q_0.y) > 0.0f;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        _S4 = (_S3.x) > 0.0f;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        _S4 = (_S3.y) > 0.0f;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        float size_0 = length(q_0 / _S3);
        return (size_0 - 1.0f) / max(length(q_0 / (_S3 * _S3) / max(size_0, 9.99999997475242708e-07f)), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, (float2)0.0f)) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_2);
    float _S5 = p_2.x;
    float _S6 = p_2.y;
    float2 _S7 = max(float2(length(float2(ddx(_S5), ddy(_S5))), length(float2(ddx(_S6), ddy(_S6)))), (float2)9.99999997475242708e-07f);
    float2 half_size_1 = rect_2.zw * 0.5f;
    float2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    float2 _S8 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S9;
    if((_S8.x) <= 0.0f)
    {
        _S9 = true;
    }
    else
    {
        _S9 = (_S8.y) <= 0.0f;
    }
    if(_S9)
    {
        float2 inside_0 = saturate(0.5f - (abs(offset_2) - half_size_1) / _S7);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float clip_coverage_0(float2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S10 = point_0.x;
    float _S11 = point_0.y;
    return rounded_rect_coverage_0(float2(clip_0.matrix_0.x * _S10 + clip_0.matrix_0.z * _S11 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S10 + clip_0.matrix_0.w * _S11 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[int(0)], clip_0.radii_0[1L]);
}

struct Varyings_0
{
    float4 position_0 : SV_Position;
    float4 color_1 : COLOR0;
    float2 uv_0 : TEXCOORD0;
    float2 point_1 : TEXCOORD1;
};

float4 main(Varyings_0 input_0) : SV_TARGET
{
    float2 _S12 = input_0.uv_0;
    ;
    float d_0 = atlas_texture_0.Sample(atlas_sampler_0, _S12).x;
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
    return float4(input_0.color_1.xyz, input_0.color_1.w * correct_0(coverage_0, input_0.color_1.xyz) * clip_coverage_0(input_0.point_1));
}

