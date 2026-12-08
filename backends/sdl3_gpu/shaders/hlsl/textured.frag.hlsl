// Generated from slang/textured.slang by scripts/generate-reference-shaders.sh.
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
float pixel_size_0(float2 p_0)
{
    return max(0.5f * (length(ddx(p_0)) + length(ddy(p_0))), 9.99999997475242708e-07f);
}

float2 corner_radii_0(float2 offset_0, float4 radii_top_0, float4 radii_bottom_0)
{
    float2 _S1;
    if((offset_0.x) < 0.0f)
    {
        if((offset_0.y) < 0.0f)
        {
            _S1 = radii_top_0.xy;
        }
        else
        {
            _S1 = radii_bottom_0.zw;
        }
        return _S1;
    }
    if((offset_0.y) < 0.0f)
    {
        _S1 = radii_top_0.zw;
    }
    else
    {
        _S1 = radii_bottom_0.xy;
    }
    return _S1;
}

float rounded_rect_distance_0(float2 p_1, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_1.zw * 0.5f;
    float2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    float2 _S2 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    float2 edge_0 = abs(offset_1) - half_size_0;
    float2 q_0 = edge_0 + _S2;
    bool _S3;
    if((q_0.x) > 0.0f)
    {
        _S3 = (q_0.y) > 0.0f;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        _S3 = (_S2.x) > 0.0f;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        _S3 = (_S2.y) > 0.0f;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        float size_0 = length(q_0 / _S2);
        return (size_0 - 1.0f) / max(length(q_0 / (_S2 * _S2) / max(size_0, 9.99999997475242708e-07f)), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, (float2)0.0f)) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / pixel_size_0(p_2));
}

float shape_coverage_0(float2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[int(0)], material_0.shape_radii_0[1L]);
}

bool has_flag_0(uint flag_0)
{
    return (uint(material_0.params_0.y) & flag_0) != 0U;
}

float axis_coverage_0(float place_0, float pixels_per_unit_0)
{
    return saturate(min(place_0, 1.0f - place_0) * pixels_per_unit_0 + 0.5f);
}

float clip_coverage_0(float2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S4 = point_0.x;
    float _S5 = point_0.y;
    return rounded_rect_coverage_0(float2(clip_0.matrix_0.x * _S4 + clip_0.matrix_0.z * _S5 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S4 + clip_0.matrix_0.w * _S5 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[int(0)], clip_0.radii_0[1L]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S6 = premultiplied_0.w;
    float4 _S7;
    if(_S6 > 0.0f)
    {
        _S7 = float4(premultiplied_0.xyz / _S6, _S6);
    }
    else
    {
        _S7 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S7;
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
    float2 _S8 = max(material_0.geometry_0.zw, (float2)9.99999997475242708e-07f);
    float2 place_1 = (input_0.uv_0 - material_0.geometry_0.xy) / _S8;
    uint texture_width_0;
    uint texture_height_0;
    image_texture_0.GetDimensions(image_sampler_0, texture_width_0, texture_height_0);
    float2 pixels_0 = _S8 / pixel_size_0(input_0.uv_0);
    float coverage_0 = shape_coverage_0(input_0.uv_0);
    float2 coordinates_0 = place_1;
    float2 half_texel_0 = 0.5f / float2(float(texture_width_0), float(texture_height_0));
    float coverage_1;
    if(!has_flag_0(4U))
    {
        float _S9 = place_1.x;
        float coverage_2 = coverage_0 * axis_coverage_0(_S9, pixels_0.x);
        float _S10 = half_texel_0.x;
        coordinates_0[int(0)] = clamp(_S9, _S10, 1.0f - _S10);
        coverage_1 = coverage_2;
    }
    else
    {
        coverage_1 = coverage_0;
    }
    if(!has_flag_0(8U))
    {
        float _S11 = place_1.y;
        float coverage_3 = coverage_1 * axis_coverage_0(_S11, pixels_0.y);
        float _S12 = half_texel_0.y;
        coordinates_0[1L] = clamp(_S11, _S12, 1.0f - _S12);
        coverage_1 = coverage_3;
    }
    else
    {
    }
    return straight_0(image_texture_0.SampleGrad(image_sampler_0, coordinates_0, ddx(place_1), ddy(place_1)) * float4(input_0.color_0.xyz * input_0.color_0.w, input_0.color_0.w) * coverage_1 * clip_coverage_0(input_0.point_1));
}

