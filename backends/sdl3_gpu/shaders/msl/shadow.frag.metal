// Generated from slang/shadow.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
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
    float2 _S2 = float2((vec<int,2>(sign((x_0)))));
    float2 a_0 = abs(x_0);
    float2 t_0 = float2(1.0f)  + (float2(0.27839300036430359f)  + (float2(0.23038899898529053f)  + (float2(0.00097200000891461968f)  + float2(0.07810799777507782f)  * a_0) * a_0) * a_0) * a_0;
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
    float2 _S6 = float2(0.5f) ;
    float2 ends_0 = _S6 + _S6 * erf_approximation_0((float2(x_1)  + float2(- half_width_0, half_width_0)) * float2((sqrt(0.5f) / sigma_0)) );
    return ends_0.y - ends_0.x;
}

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

float blurred_coverage_0(float2 p_0, float sigma_1, KernelContext_0 thread* kernelContext_0)
{
    float2 half_size_1 = kernelContext_0->material_0->shape_rect_0.zw * float2(0.5f) ;
    float2 offset_1 = p_0 - (kernelContext_0->material_0->shape_rect_0.xy + half_size_1);
    float2 _S7 = min(corner_radii_0(offset_1, kernelContext_0->material_0->shape_radii_0[int(0)], kernelContext_0->material_0->shape_radii_0[int(1)]), half_size_1);
    float _S8 = offset_1.y;
    float _S9 = 3.0f * sigma_1;
    float _S10 = half_size_1.y;
    float _S11 = - _S10;
    float low_0 = clamp(_S8 - _S9, _S11, _S10);
    float _S12 = (clamp(_S8 + _S9, _S11, _S10) - low_0) / 8.0f;
    int index_0 = int(0);
    float value_0 = 0.0f;
    for(;;)
    {
        if(index_0 < int(8))
        {
        }
        else
        {
            break;
        }
        float row_1 = low_0 + (float(index_0) + 0.5f) * _S12;
        float distance_0 = _S8 - row_1;
        float value_1 = value_0 + blurred_row_0(offset_1.x, row_1, sigma_1, _S7, half_size_1) * (exp(- (distance_0 * distance_0) / (2.0f * sigma_1 * sigma_1)) / (sqrt(6.2831854820251465f) * sigma_1)) * _S12;
        index_0 = index_0 + int(1);
        value_0 = value_1;
    }
    bool _S13;
    if((half_size_1.x) <= 0.0f)
    {
        _S13 = true;
    }
    else
    {
        _S13 = _S10 <= 0.0f;
    }
    if(_S13)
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
    return max(0.5f * (length(dfdx(p_1)) + length(dfdy(p_1))), 9.99999997475242708e-07f);
}

float rounded_rect_distance_0(float2 p_2, float4 rect_1, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_2 = rect_1.zw * float2(0.5f) ;
    float2 offset_2 = p_2 - (rect_1.xy + half_size_2);
    float2 _S14 = min(corner_radii_0(offset_2, radii_top_1, radii_bottom_1), half_size_2);
    float2 edge_0 = abs(offset_2) - half_size_2;
    float2 q_0 = edge_0 + _S14;
    bool _S15;
    if((q_0.x) > 0.0f)
    {
        _S15 = (q_0.y) > 0.0f;
    }
    else
    {
        _S15 = false;
    }
    if(_S15)
    {
        _S15 = (_S14.x) > 0.0f;
    }
    else
    {
        _S15 = false;
    }
    if(_S15)
    {
        _S15 = (_S14.y) > 0.0f;
    }
    else
    {
        _S15 = false;
    }
    if(_S15)
    {
        float size_0 = length(q_0 / _S14);
        return (size_0 - 1.0f) / max(length(q_0 / (_S14 * _S14) / float2(max(size_0, 9.99999997475242708e-07f)) ), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, float2(0.0f) )) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_3, float4 rect_2, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_3);
    float _S16 = p_3.x;
    float _S17 = p_3.y;
    float2 _S18 = max(float2(length(float2(dfdx(_S16), dfdy(_S16))), length(float2(dfdx(_S17), dfdy(_S17)))), float2(9.99999997475242708e-07f) );
    float2 _S19 = float2(0.5f) ;
    float2 half_size_3 = rect_2.zw * _S19;
    float2 offset_3 = p_3 - (rect_2.xy + half_size_3);
    float2 _S20 = min(corner_radii_0(offset_3, radii_top_2, radii_bottom_2), half_size_3);
    bool _S21;
    if((_S20.x) <= 0.0f)
    {
        _S21 = true;
    }
    else
    {
        _S21 = (_S20.y) <= 0.0f;
    }
    if(_S21)
    {
        float2 inside_0 = saturate(_S19 - (abs(offset_3) - half_size_3) / _S18);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_3, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float shape_coverage_0(float2 p_4, KernelContext_0 thread* kernelContext_1)
{
    return rounded_rect_coverage_0(p_4, kernelContext_1->material_0->shape_rect_0, kernelContext_1->material_0->shape_radii_0[int(0)], kernelContext_1->material_0->shape_radii_0[int(1)]);
}

bool has_flag_0(uint flag_0, KernelContext_0 thread* kernelContext_2)
{
    return (uint(kernelContext_2->material_0->params_0.y) & flag_0) != 0U;
}

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_3)
{
    if((kernelContext_3->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S22 = point_0.x;
    float _S23 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_3->clip_0->matrix_0.x * _S22 + kernelContext_3->clip_0->matrix_0.z * _S23 + kernelContext_3->clip_0->offset_kind_0.x, kernelContext_3->clip_0->matrix_0.y * _S22 + kernelContext_3->clip_0->matrix_0.w * _S23 + kernelContext_3->clip_0->offset_kind_0.y), kernelContext_3->clip_0->rect_0, kernelContext_3->clip_0->radii_0[int(0)], kernelContext_3->clip_0->radii_0[int(1)]);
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

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S24 [[stage_in]], float4 position_0 [[position]], Material_0 constant* material_1 [[buffer(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_4;
    (&kernelContext_4)->material_0 = material_1;
    (&kernelContext_4)->clip_0 = clip_1;
    float sigma_2 = material_1->params_0.x;
    float shape_0;
    if(sigma_2 > 0.0f)
    {
        float _S25 = blurred_coverage_0(_S24.uv_0, sigma_2, &kernelContext_4);
        shape_0 = _S25;
    }
    else
    {
        float _S26 = shape_coverage_0(_S24.uv_0, &kernelContext_4);
        shape_0 = _S26;
    }
    float clip_2 = rounded_rect_coverage_0(_S24.uv_0, (&kernelContext_4)->material_0->clip_rect_0, (&kernelContext_4)->material_0->clip_radii_0[int(0)], (&kernelContext_4)->material_0->clip_radii_0[int(1)]);
    bool _S27 = has_flag_0(1U, &kernelContext_4);
    float coverage_0;
    if(_S27)
    {
        coverage_0 = clip_2 * (1.0f - shape_0);
    }
    else
    {
        coverage_0 = shape_0 * (1.0f - clip_2);
    }
    float3 _S28 = _S24.color_0.xyz;
    float _S29 = _S24.color_0.w * coverage_0;
    float _S30 = clip_coverage_0(_S24.point_1, &kernelContext_4);
    pixelOutput_0 _S31 = { float4(_S28, _S29 * _S30) };
    return _S31;
}

