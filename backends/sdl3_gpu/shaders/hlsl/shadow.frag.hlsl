// Generated from slang/shadow.slang by scripts/generate-reference-shaders.sh.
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

float2 erf_approximation_0(float2 x_0)
{
    float2 _S2 = float2(sign(x_0));
    float2 a_0 = abs(x_0);
    float2 t_0 = 1.0f + (0.27839300036430359f + (0.23038899898529053f + (0.00097200000891461968f + 0.07810799777507782f * a_0) * a_0) * a_0) * a_0;
    float2 t_1 = t_0 * t_0;
    return _S2 - _S2 / (t_1 * t_1);
}

float blurred_row_0(float x_1, float row_0, float sigma_0, float2 radius_0, float2 half_size_0)
{
    float _S3 = radius_0.y;
    float _S4 = max(abs(row_0) - (half_size_0.y - _S3), 0.0f);
    float ratio_0;
    if(_S3 > 0.0f)
    {
        ratio_0 = min(_S4 / _S3, 1.0f);
    }
    else
    {
        ratio_0 = 0.0f;
    }
    float _S5 = radius_0.x;
    float half_width_0 = half_size_0.x - _S5 + _S5 * sqrt(max(1.0f - ratio_0 * ratio_0, 0.0f));
    float2 ends_0 = 0.5f + 0.5f * erf_approximation_0((x_1 + float2(- half_width_0, half_width_0)) * (sqrt(0.5f) / sigma_0));
    return ends_0.y - ends_0.x;
}

float blurred_coverage_0(float2 p_0, float sigma_1)
{
    float2 half_size_1 = material_0.shape_rect_0.zw * 0.5f;
    float2 offset_1 = p_0 - (material_0.shape_rect_0.xy + half_size_1);
    float2 _S6 = min(corner_radii_0(offset_1, material_0.shape_radii_0[int(0)], material_0.shape_radii_0[1L]), half_size_1);
    float _S7 = offset_1.y;
    float _S8 = 3.0f * sigma_1;
    float _S9 = half_size_1.y;
    float _S10 = - _S9;
    float low_0 = clamp(_S7 - _S8, _S10, _S9);
    float _S11 = (clamp(_S7 + _S8, _S10, _S9) - low_0) / 8.0f;
    int index_0 = int(0);
    float value_0 = 0.0f;
    for(;;)
    {
        if(index_0 < 8L)
        {
        }
        else
        {
            break;
        }
        float row_1 = low_0 + (float(index_0) + 0.5f) * _S11;
        float distance_0 = _S7 - row_1;
        float value_1 = value_0 + blurred_row_0(offset_1.x, row_1, sigma_1, _S6, half_size_1) * (exp(- (distance_0 * distance_0) / (2.0f * sigma_1 * sigma_1)) / (sqrt(6.2831854820251465f) * sigma_1)) * _S11;
        index_0 = index_0 + 1L;
        value_0 = value_1;
    }
    bool _S12;
    if((half_size_1.x) <= 0.0f)
    {
        _S12 = true;
    }
    else
    {
        _S12 = _S9 <= 0.0f;
    }
    if(_S12)
    {
        value_0 = 0.0f;
    }
    else
    {
        value_0 = saturate(value_0);
    }
    return value_0;
}

float pixel_size_0(float2 p_1)
{
    return max(0.5f * (length(ddx(p_1)) + length(ddy(p_1))), 9.99999997475242708e-07f);
}

float rounded_rect_distance_0(float2 p_2, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_2 = rect_1.zw * 0.5f;
    float2 offset_2 = p_2 - (rect_1.xy + half_size_2);
    float2 _S13 = min(corner_radii_0(offset_2, radii_top_1, radii_bottom_1), half_size_2);
    float2 edge_0 = abs(offset_2) - half_size_2;
    float2 q_0 = edge_0 + _S13;
    bool _S14;
    if((q_0.x) > 0.0f)
    {
        _S14 = (q_0.y) > 0.0f;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        _S14 = (_S13.x) > 0.0f;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        _S14 = (_S13.y) > 0.0f;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        float size_0 = length(q_0 / _S13);
        return (size_0 - 1.0f) / max(length(q_0 / (_S13 * _S13) / max(size_0, 9.99999997475242708e-07f)), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, (float2)0.0f)) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_3, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_3);
    float _S15 = p_3.x;
    float _S16 = p_3.y;
    float2 _S17 = max(float2(length(float2(ddx(_S15), ddy(_S15))), length(float2(ddx(_S16), ddy(_S16)))), (float2)9.99999997475242708e-07f);
    float2 half_size_3 = rect_2.zw * 0.5f;
    float2 offset_3 = p_3 - (rect_2.xy + half_size_3);
    float2 _S18 = min(corner_radii_0(offset_3, radii_top_2, radii_bottom_2), half_size_3);
    bool _S19;
    if((_S18.x) <= 0.0f)
    {
        _S19 = true;
    }
    else
    {
        _S19 = (_S18.y) <= 0.0f;
    }
    if(_S19)
    {
        float2 inside_0 = saturate(0.5f - (abs(offset_3) - half_size_3) / _S17);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_3, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float shape_coverage_0(float2 p_4)
{
    return rounded_rect_coverage_0(p_4, material_0.shape_rect_0, material_0.shape_radii_0[int(0)], material_0.shape_radii_0[1L]);
}

bool has_flag_0(uint flag_0)
{
    return (uint(material_0.params_0.y) & flag_0) != 0U;
}

float clip_coverage_0(float2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S20 = point_0.x;
    float _S21 = point_0.y;
    return rounded_rect_coverage_0(float2(clip_0.matrix_0.x * _S20 + clip_0.matrix_0.z * _S21 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S20 + clip_0.matrix_0.w * _S21 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[int(0)], clip_0.radii_0[1L]);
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
    float sigma_2 = material_0.params_0.x;
    float shape_0;
    if(sigma_2 > 0.0f)
    {
        shape_0 = blurred_coverage_0(input_0.uv_0, sigma_2);
    }
    else
    {
        shape_0 = shape_coverage_0(input_0.uv_0);
    }
    float clip_1 = rounded_rect_coverage_0(input_0.uv_0, material_0.clip_rect_0, material_0.clip_radii_0[int(0)], material_0.clip_radii_0[1L]);
    float coverage_0;
    if(has_flag_0(1U))
    {
        coverage_0 = clip_1 * (1.0f - shape_0);
    }
    else
    {
        coverage_0 = shape_0 * (1.0f - clip_1);
    }
    return float4(input_0.color_0.xyz, input_0.color_0.w * coverage_0 * clip_coverage_0(input_0.point_1));
}

