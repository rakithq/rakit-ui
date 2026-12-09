// Generated from slang/gradient.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
struct Material_0
{
    float4 shape_rect_0;
    array<float4, int(2)> shape_radii_0;
    float4 clip_rect_0;
    array<float4, int(2)> clip_radii_0;
    float4 border_widths_0;
    array<float4, int(4)> border_colors_0;
    float4 geometry_0;
    float4 slice_0;
    float4 slice_widths_0;
    float4 params_0;
    array<float4, int(8)> stop_colors_0;
    array<float4, int(2)> stop_offsets_0;
};

struct Clip_0
{
    float4 rect_0;
    array<float4, int(2)> radii_0;
    float4 matrix_0;
    float4 offset_kind_0;
};

struct KernelContext_0
{
    Material_0 constant* material_0;
    Clip_0 constant* clip_0;
};

bool has_flag_0(uint flag_0, KernelContext_0 thread* kernelContext_0)
{
    return (uint(kernelContext_0->material_0->params_0.y) & flag_0) != 0U;
}

float gradient_place_0(float2 p_0, KernelContext_0 thread* kernelContext_1)
{
    float4 geometry_1 = kernelContext_1->material_0->geometry_0;
    bool _S1 = has_flag_0(2U, kernelContext_1);
    if(_S1)
    {
        return length((p_0 - geometry_1.xy) / max(geometry_1.zw, float2(9.99999997475242708e-07f) ));
    }
    float2 _S2 = geometry_1.xy;
    float2 line_direction_0 = geometry_1.zw - _S2;
    float size_0 = dot(line_direction_0, line_direction_0);
    float _S3;
    if(size_0 > 0.0f)
    {
        _S3 = dot(p_0 - _S2, line_direction_0) / size_0;
    }
    else
    {
        _S3 = 0.0f;
    }
    return _S3;
}

float4 premultiplied_stop_0(int index_0, KernelContext_0 thread* kernelContext_2)
{
    float _S4 = kernelContext_2->material_0->stop_colors_0[index_0].w;
    return float4(kernelContext_2->material_0->stop_colors_0[index_0].xyz * float3(_S4) , _S4);
}

float stop_offset_0(int index_1, KernelContext_0 thread* kernelContext_3)
{
    return kernelContext_3->material_0->stop_offsets_0[index_1 / int(4)][index_1 % int(4)];
}

float pixel_size_0(float2 p_1)
{
    return max(0.5f * (length(dfdx(p_1)) + length(dfdy(p_1))), 9.99999997475242708e-07f);
}

float2 corner_radii_0(float2 offset_0, float4 radii_top_0, float4 radii_bottom_0)
{
    float2 _S5;
    if((offset_0.x) < 0.0f)
    {
        if((offset_0.y) < 0.0f)
        {
            _S5 = radii_top_0.xy;
        }
        else
        {
            _S5 = radii_bottom_0.zw;
        }
        return _S5;
    }
    if((offset_0.y) < 0.0f)
    {
        _S5 = radii_top_0.zw;
    }
    else
    {
        _S5 = radii_bottom_0.xy;
    }
    return _S5;
}

float rounded_rect_distance_0(float2 p_2, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_1.zw * float2(0.5f) ;
    float2 offset_1 = p_2 - (rect_1.xy + half_size_0);
    float2 _S6 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    float2 edge_0 = abs(offset_1) - half_size_0;
    float2 q_0 = edge_0 + _S6;
    bool _S7;
    if((q_0.x) > 0.0f)
    {
        _S7 = (q_0.y) > 0.0f;
    }
    else
    {
        _S7 = false;
    }
    if(_S7)
    {
        _S7 = (_S6.x) > 0.0f;
    }
    else
    {
        _S7 = false;
    }
    if(_S7)
    {
        _S7 = (_S6.y) > 0.0f;
    }
    else
    {
        _S7 = false;
    }
    if(_S7)
    {
        float size_1 = length(q_0 / _S6);
        return (size_1 - 1.0f) / max(length(q_0 / (_S6 * _S6) / float2(max(size_1, 9.99999997475242708e-07f)) ), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, float2(0.0f) )) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_3, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_2 = pixel_size_0(p_3);
    float _S8 = p_3.x;
    float _S9 = p_3.y;
    float2 _S10 = max(float2(length(float2(dfdx(_S8), dfdy(_S8))), length(float2(dfdx(_S9), dfdy(_S9)))), float2(9.99999997475242708e-07f) );
    float2 _S11 = float2(0.5f) ;
    float2 half_size_1 = rect_2.zw * _S11;
    float2 offset_2 = p_3 - (rect_2.xy + half_size_1);
    float2 _S12 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S13;
    if((_S12.x) <= 0.0f)
    {
        _S13 = true;
    }
    else
    {
        _S13 = (_S12.y) <= 0.0f;
    }
    if(_S13)
    {
        float2 inside_0 = saturate(_S11 - (abs(offset_2) - half_size_1) / _S10);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_3, rect_2, radii_top_2, radii_bottom_2) / size_2);
}

float shape_coverage_0(float2 p_4, KernelContext_0 thread* kernelContext_4)
{
    return rounded_rect_coverage_0(p_4, kernelContext_4->material_0->shape_rect_0, kernelContext_4->material_0->shape_radii_0[int(0)], kernelContext_4->material_0->shape_radii_0[int(1)]);
}

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_5)
{
    if((kernelContext_5->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S14 = point_0.x;
    float _S15 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_5->clip_0->matrix_0.x * _S14 + kernelContext_5->clip_0->matrix_0.z * _S15 + kernelContext_5->clip_0->offset_kind_0.x, kernelContext_5->clip_0->matrix_0.y * _S14 + kernelContext_5->clip_0->matrix_0.w * _S15 + kernelContext_5->clip_0->offset_kind_0.y), kernelContext_5->clip_0->rect_0, kernelContext_5->clip_0->radii_0[int(0)], kernelContext_5->clip_0->radii_0[int(1)]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S16 = premultiplied_0.w;
    float4 _S17;
    if(_S16 > 0.0f)
    {
        _S17 = float4(premultiplied_0.xyz / float3(_S16) , _S16);
    }
    else
    {
        _S17 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S17;
}

struct pixelOutput_0
{
    float4 output_0 [[color(0)]];
};

struct pixelInput_0
{
    float4 color_0 [[user(COLOR)]];
    float2 uv_0 [[user(TEXCOORD)]];
    float2 point_1 [[user(TEXCOORD_1)]];
};

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S18 [[stage_in]], float4 position_0 [[position]], Material_0 constant* material_1 [[buffer(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_6;
    (&kernelContext_6)->material_0 = material_1;
    (&kernelContext_6)->clip_0 = clip_1;
    int _S19 = int(material_1->params_0.z);
    float _S20 = gradient_place_0(_S18.uv_0, &kernelContext_6);
    float4 _S21 = premultiplied_stop_0(int(0), &kernelContext_6);
    float4 color_1 = _S21;
    int index_2 = int(1);
    for(;;)
    {
        if(index_2 < _S19)
        {
        }
        else
        {
            break;
        }
        int _S22 = index_2 - int(1);
        float _S23 = stop_offset_0(_S22, &kernelContext_6);
        float _S24 = stop_offset_0(index_2, &kernelContext_6);
        if(_S20 >= _S24)
        {
            float4 _S25 = premultiplied_stop_0(index_2, &kernelContext_6);
            color_1 = _S25;
        }
        else
        {
            float4 color_2;
            if(_S20 > _S23)
            {
                float part_0 = (_S20 - _S23) / max(_S24 - _S23, 9.99999997475242708e-07f);
                float4 _S26 = premultiplied_stop_0(_S22, &kernelContext_6);
                float4 _S27 = premultiplied_stop_0(index_2, &kernelContext_6);
                color_2 = mix(_S26, _S27, float4(part_0) );
            }
            else
            {
                color_2 = color_1;
            }
            color_1 = color_2;
        }
        index_2 = index_2 + int(1);
    }
    float4 _S28 = color_1 * float4(_S18.color_0.w) ;
    float _S29 = shape_coverage_0(_S18.uv_0, &kernelContext_6);
    float4 _S30 = _S28 * float4(_S29) ;
    float _S31 = clip_coverage_0(_S18.point_1, &kernelContext_6);
    pixelOutput_0 _S32 = { straight_0(_S30 * float4(_S31) ) };
    return _S32;
}

