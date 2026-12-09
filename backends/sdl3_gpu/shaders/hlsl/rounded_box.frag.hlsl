// Generated from slang/rounded_box.slang by scripts/generate-reference-shaders.sh.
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
    float size_1 = pixel_size_0(p_2);
    float _S4 = p_2.x;
    float _S5 = p_2.y;
    float2 _S6 = max(float2(length(float2(ddx(_S4), ddy(_S4))), length(float2(ddx(_S5), ddy(_S5)))), (float2)9.99999997475242708e-07f);
    float2 half_size_1 = rect_2.zw * 0.5f;
    float2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    float2 _S7 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S8;
    if((_S7.x) <= 0.0f)
    {
        _S8 = true;
    }
    else
    {
        _S8 = (_S7.y) <= 0.0f;
    }
    if(_S8)
    {
        float2 inside_0 = saturate(0.5f - (abs(offset_2) - half_size_1) / _S6);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float shape_coverage_0(float2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[int(0)], material_0.shape_radii_0[1L]);
}

float4 border_color_0(float2 p_4)
{
    float2 along_x_0 = ddx(p_4);
    float2 along_y_0 = ddy(p_4);
    float4 _S9 = max(material_0.border_widths_0, (float4)9.99999997475242708e-07f);
    float _S10 = p_4.y;
    float _S11 = material_0.shape_rect_0.y;
    float _S12 = material_0.shape_rect_0.x;
    float _S13 = p_4.x;
    float4 parts_0 = float4(_S10 - _S11, _S12 + material_0.shape_rect_0.z - _S13, _S11 + material_0.shape_rect_0.w - _S10, _S13 - _S12) / _S9 + ((material_0.border_widths_0) <= 0.0f ? (float4)1.0e+09f : (float4)0.0f);
    float2  gradients_0[4L] = { float2(0.0f, 1.0f / _S9.x), float2(-1.0f / _S9.y, 0.0f), float2(0.0f, -1.0f / _S9.z), float2(1.0f / _S9.w, 0.0f) };
    int first_0 = int(0);
    int index_0 = 1L;
    for(;;)
    {
        if(index_0 < 4L)
        {
        }
        else
        {
            break;
        }
        if((parts_0[index_0]) < (parts_0[first_0]))
        {
            first_0 = index_0;
        }
        index_0 = index_0 + 1L;
    }
    if(first_0 == int(0))
    {
        index_0 = 1L;
    }
    else
    {
        index_0 = int(0);
    }
    int second_0 = index_0;
    index_0 = int(0);
    for(;;)
    {
        if(index_0 < 4L)
        {
        }
        else
        {
            break;
        }
        bool _S14;
        if(index_0 != first_0)
        {
            _S14 = (parts_0[index_0]) < (parts_0[second_0]);
        }
        else
        {
            _S14 = false;
        }
        if(_S14)
        {
            second_0 = index_0;
        }
        index_0 = index_0 + 1L;
    }
    float2 gradient_0 = gradients_0[second_0] - gradients_0[first_0];
    float near_weight_0 = saturate(0.5f + (parts_0[second_0] - parts_0[first_0]) / max(length(float2(dot(gradient_0, along_x_0), dot(gradient_0, along_y_0))), 9.99999997475242708e-07f));
    float _S15 = material_0.border_colors_0[first_0].w;
    float _S16 = material_0.border_colors_0[second_0].w;
    return float4(material_0.border_colors_0[first_0].xyz * _S15, _S15) * near_weight_0 + float4(material_0.border_colors_0[second_0].xyz * _S16, _S16) * (1.0f - near_weight_0);
}

float clip_coverage_0(float2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S17 = point_0.x;
    float _S18 = point_0.y;
    return rounded_rect_coverage_0(float2(clip_0.matrix_0.x * _S17 + clip_0.matrix_0.z * _S18 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S17 + clip_0.matrix_0.w * _S18 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[int(0)], clip_0.radii_0[1L]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S19 = premultiplied_0.w;
    float4 _S20;
    if(_S19 > 0.0f)
    {
        _S20 = float4(premultiplied_0.xyz / _S19, _S19);
    }
    else
    {
        _S20 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S20;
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
    float _S21 = material_0.border_widths_0.w;
    float _S22 = material_0.border_widths_0.x;
    float _S23 = material_0.border_widths_0.y;
    float _S24 = material_0.shape_rect_0.z - _S23 - _S21;
    float _S25 = material_0.border_widths_0.z;
    float _S26 = material_0.shape_rect_0.w - _S22 - _S25;
    float4 inner_rect_0 = float4(material_0.shape_rect_0.x + _S21, material_0.shape_rect_0.y + _S22, _S24, _S26);
    float4 _S27 = (float4)0.0f;
    float4 _S28 = max(material_0.shape_radii_0[int(0)] - float4(_S21, _S22, _S23, _S22), _S27);
    float4 _S29 = max(material_0.shape_radii_0[1L] - float4(_S23, _S25, _S21, _S25), _S27);
    float outer_0 = shape_coverage_0(input_0.uv_0);
    bool _S30;
    if(_S24 > 0.0f)
    {
        _S30 = _S26 > 0.0f;
    }
    else
    {
        _S30 = false;
    }
    float inner_0;
    if(_S30)
    {
        inner_0 = rounded_rect_coverage_0(input_0.uv_0, inner_rect_0, _S28, _S29);
    }
    else
    {
        inner_0 = 0.0f;
    }
    float4 border_0 = border_color_0(input_0.uv_0);
    float _S31 = max(outer_0 - inner_0, 0.0f);
    float border_alpha_0 = border_0.w * _S31;
    float fill_alpha_0 = input_0.color_0.w * (outer_0 - border_alpha_0);
    return straight_0(float4(border_0.xyz * _S31 + input_0.color_0.xyz * fill_alpha_0, border_alpha_0 + fill_alpha_0) * clip_coverage_0(input_0.point_1));
}

