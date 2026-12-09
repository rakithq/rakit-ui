// Generated from slang/nine_slice.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#pragma pack_matrix(column_major)
#ifdef SLANG_HLSL_ENABLE_NVAPI
#include "nvHLSLExtns.h"
#endif

#ifndef __DXC_VERSION_MAJOR
// warning X3557: loop doesn't seem to do anything, forcing loop to unroll
#pragma warning(disable : 3557)
#endif

struct Material_0
{
    float4 shape_rect_0;
    float4  shape_radii_0[2L];
    float4 clip_rect_0;
    float4  clip_radii_0[2L];
    float4 border_widths_0;
    float4  border_colors_0[4L];
    float4 geometry_0;
    float4 slice_0;
    float4 slice_widths_0;
    float4 params_0;
    float4  stop_colors_0[8L];
    float4  stop_offsets_0[2L];
};

cbuffer material_0 : register(b0)
{
    Material_0 material_0;
}
Texture2D<float4 > image_texture_0 : register(t0);

SamplerState image_sampler_0 : register(s0);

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
float slice_axis_0(float place_0, float low_0, float high_0, float start_0, float end_0, float start_texture_0, float end_texture_0)
{
    float size_0 = high_0 - low_0;
    float _S1 = start_0 + end_0;
    float factor_0;
    if(_S1 > size_0)
    {
        factor_0 = size_0 / max(_S1, 9.99999997475242708e-07f);
    }
    else
    {
        factor_0 = 1.0f;
    }
    float _S2 = start_0 * factor_0;
    float _S3 = end_0 * factor_0;
    float local_0 = place_0 - low_0;
    if(local_0 < _S2)
    {
        return local_0 / max(_S2, 9.99999997475242708e-07f) * start_texture_0;
    }
    if(local_0 > (size_0 - _S3))
    {
        return 1.0f - (size_0 - local_0) / max(_S3, 9.99999997475242708e-07f) * end_texture_0;
    }
    return start_texture_0 + (local_0 - _S2) / max(size_0 - _S2 - _S3, 9.99999997475242708e-07f) * (1.0f - start_texture_0 - end_texture_0);
}

float pixel_size_0(float2 p_0)
{
    return max(0.5f * (length(ddx(p_0)) + length(ddy(p_0))), 9.99999997475242708e-07f);
}

float2 corner_radii_0(float2 offset_0, float4 radii_top_0, float4 radii_bottom_0)
{
    float2 _S4;
    if((offset_0.x) < 0.0f)
    {
        if((offset_0.y) < 0.0f)
        {
            _S4 = radii_top_0.xy;
        }
        else
        {
            _S4 = radii_bottom_0.zw;
        }
        return _S4;
    }
    if((offset_0.y) < 0.0f)
    {
        _S4 = radii_top_0.zw;
    }
    else
    {
        _S4 = radii_bottom_0.xy;
    }
    return _S4;
}

float rounded_rect_distance_0(float2 p_1, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_1.zw * 0.5f;
    float2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    float2 _S5 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    float2 edge_0 = abs(offset_1) - half_size_0;
    float2 q_0 = edge_0 + _S5;
    bool _S6;
    if((q_0.x) > 0.0f)
    {
        _S6 = (q_0.y) > 0.0f;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        _S6 = (_S5.x) > 0.0f;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        _S6 = (_S5.y) > 0.0f;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        float size_1 = length(q_0 / _S5);
        return (size_1 - 1.0f) / max(length(q_0 / (_S5 * _S5) / max(size_1, 9.99999997475242708e-07f)), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, (float2)0.0f)) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_2 = pixel_size_0(p_2);
    float _S7 = p_2.x;
    float _S8 = p_2.y;
    float2 _S9 = max(float2(length(float2(ddx(_S7), ddy(_S7))), length(float2(ddx(_S8), ddy(_S8)))), (float2)9.99999997475242708e-07f);
    float2 half_size_1 = rect_2.zw * 0.5f;
    float2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    float2 _S10 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S11;
    if((_S10.x) <= 0.0f)
    {
        _S11 = true;
    }
    else
    {
        _S11 = (_S10.y) <= 0.0f;
    }
    if(_S11)
    {
        float2 inside_0 = saturate(0.5f - (abs(offset_2) - half_size_1) / _S9);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / size_2);
}

float shape_coverage_0(float2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[int(0)], material_0.shape_radii_0[1L]);
}

float clip_coverage_0(float2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S12 = point_0.x;
    float _S13 = point_0.y;
    return rounded_rect_coverage_0(float2(clip_0.matrix_0.x * _S12 + clip_0.matrix_0.z * _S13 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S12 + clip_0.matrix_0.w * _S13 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[int(0)], clip_0.radii_0[1L]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S14 = premultiplied_0.w;
    float4 _S15;
    if(_S14 > 0.0f)
    {
        _S15 = float4(premultiplied_0.xyz / _S14, _S14);
    }
    else
    {
        _S15 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S15;
}

struct Varyings_0
{
    float4 position_0 : SV_Position;
    float4 color_0 : COLOR0;
    float2 uv_0 : TEXCOORD0;
    float2 point_1 : TEXCOORD1;
};

float4 main(Varyings_0 input_0) : SV_TARGET
{
    float _S16 = material_0.shape_rect_0.x;
    float _S17 = material_0.shape_rect_0.y;
    float2 coordinates_0 = float2(slice_axis_0(input_0.uv_0.x, _S16, _S16 + material_0.shape_rect_0.z, material_0.slice_widths_0.w, material_0.slice_widths_0.y, material_0.slice_0.w, material_0.slice_0.y), slice_axis_0(input_0.uv_0.y, _S17, _S17 + material_0.shape_rect_0.w, material_0.slice_widths_0.x, material_0.slice_widths_0.z, material_0.slice_0.x, material_0.slice_0.z));
    ;
    return straight_0(image_texture_0.Sample(image_sampler_0, coordinates_0) * float4(input_0.color_0.xyz * input_0.color_0.w, input_0.color_0.w) * shape_coverage_0(input_0.uv_0) * clip_coverage_0(input_0.point_1));
}

