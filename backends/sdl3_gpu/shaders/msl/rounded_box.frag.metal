// Generated from slang/rounded_box.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
float pixel_size_0(float2 p_0)
{
    return max(0.5f * (length(dfdx(p_0)) + length(dfdy(p_0))), 9.99999997475242708e-07f);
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

float rounded_rect_distance_0(float2 p_1, float4 rect_0, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_0.zw * float2(0.5f) ;
    float2 offset_1 = p_1 - (rect_0.xy + half_size_0);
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
        return (size_0 - 1.0f) / max(length(q_0 / (_S2 * _S2) / float2(max(size_0, 9.99999997475242708e-07f)) ), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, float2(0.0f) )) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_1, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_2);
    float _S4 = p_2.x;
    float _S5 = p_2.y;
    float2 _S6 = max(float2(length(float2(dfdx(_S4), dfdy(_S4))), length(float2(dfdx(_S5), dfdy(_S5)))), float2(9.99999997475242708e-07f) );
    float2 _S7 = float2(0.5f) ;
    float2 half_size_1 = rect_1.zw * _S7;
    float2 offset_2 = p_2 - (rect_1.xy + half_size_1);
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
        float2 inside_0 = saturate(_S7 - (abs(offset_2) - half_size_1) / _S6);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_1, radii_top_2, radii_bottom_2) / size_1);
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
    float4 rect_2;
    array<float4, int(2)> radii_0;
    float4 matrix_0;
    float4 offset_kind_0;
};

struct KernelContext_0
{
    Material_0 constant* material_0;
    Clip_0 constant* clip_0;
};

float shape_coverage_0(float2 p_3, KernelContext_0 thread* kernelContext_0)
{
    return rounded_rect_coverage_0(p_3, kernelContext_0->material_0->shape_rect_0, kernelContext_0->material_0->shape_radii_0[int(0)], kernelContext_0->material_0->shape_radii_0[int(1)]);
}

float4 border_color_0(float2 p_4, KernelContext_0 thread* kernelContext_1)
{
    float2 along_x_0 = dfdx(p_4);
    float2 along_y_0 = dfdy(p_4);
    float4 _S10 = max(kernelContext_1->material_0->border_widths_0, float4(9.99999997475242708e-07f) );
    float _S11 = p_4.y;
    float _S12 = kernelContext_1->material_0->shape_rect_0.y;
    float _S13 = kernelContext_1->material_0->shape_rect_0.x;
    float _S14 = p_4.x;
    float4 parts_0 = float4(_S11 - _S12, _S13 + kernelContext_1->material_0->shape_rect_0.z - _S14, _S12 + kernelContext_1->material_0->shape_rect_0.w - _S11, _S14 - _S13) / _S10 + select(float4(0.0f) , float4(1.0e+09f) , (kernelContext_1->material_0->border_widths_0) <= (float4(0.0f) ));
    array<float2, int(4)> gradients_0 = { { float2(0.0f, 1.0f / _S10.x), float2(-1.0f / _S10.y, 0.0f), float2(0.0f, -1.0f / _S10.z), float2(1.0f / _S10.w, 0.0f) } };
    int first_0 = int(0);
    int index_0 = int(1);
    for(;;)
    {
        if(index_0 < int(4))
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
        index_0 = index_0 + int(1);
    }
    if(first_0 == int(0))
    {
        index_0 = int(1);
    }
    else
    {
        index_0 = int(0);
    }
    int second_0 = index_0;
    index_0 = int(0);
    for(;;)
    {
        if(index_0 < int(4))
        {
        }
        else
        {
            break;
        }
        bool _S15;
        if(index_0 != first_0)
        {
            _S15 = (parts_0[index_0]) < (parts_0[second_0]);
        }
        else
        {
            _S15 = false;
        }
        if(_S15)
        {
            second_0 = index_0;
        }
        index_0 = index_0 + int(1);
    }
    float2 gradient_0 = gradients_0[second_0] - gradients_0[first_0];
    float near_weight_0 = saturate(0.5f + (parts_0[second_0] - parts_0[first_0]) / max(length(float2(dot(gradient_0, along_x_0), dot(gradient_0, along_y_0))), 9.99999997475242708e-07f));
    float _S16 = kernelContext_1->material_0->border_colors_0[first_0].w;
    float _S17 = kernelContext_1->material_0->border_colors_0[second_0].w;
    return float4(kernelContext_1->material_0->border_colors_0[first_0].xyz * float3(_S16) , _S16) * float4(near_weight_0)  + float4(kernelContext_1->material_0->border_colors_0[second_0].xyz * float3(_S17) , _S17) * float4((1.0f - near_weight_0)) ;
}

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_2)
{
    if((kernelContext_2->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S18 = point_0.x;
    float _S19 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_2->clip_0->matrix_0.x * _S18 + kernelContext_2->clip_0->matrix_0.z * _S19 + kernelContext_2->clip_0->offset_kind_0.x, kernelContext_2->clip_0->matrix_0.y * _S18 + kernelContext_2->clip_0->matrix_0.w * _S19 + kernelContext_2->clip_0->offset_kind_0.y), kernelContext_2->clip_0->rect_2, kernelContext_2->clip_0->radii_0[int(0)], kernelContext_2->clip_0->radii_0[int(1)]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S20 = premultiplied_0.w;
    float4 _S21;
    if(_S20 > 0.0f)
    {
        _S21 = float4(premultiplied_0.xyz / float3(_S20) , _S20);
    }
    else
    {
        _S21 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S21;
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

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S22 [[stage_in]], float4 position_0 [[position]], Material_0 constant* material_1 [[buffer(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_3;
    (&kernelContext_3)->material_0 = material_1;
    (&kernelContext_3)->clip_0 = clip_1;
    float _S23 = material_1->border_widths_0.w;
    float _S24 = material_1->border_widths_0.x;
    float _S25 = material_1->border_widths_0.y;
    float _S26 = material_1->shape_rect_0.z - _S25 - _S23;
    float _S27 = material_1->border_widths_0.z;
    float _S28 = material_1->shape_rect_0.w - _S24 - _S27;
    float4 inner_rect_0 = float4(material_1->shape_rect_0.x + _S23, material_1->shape_rect_0.y + _S24, _S26, _S28);
    float4 _S29 = float4(0.0f) ;
    float4 _S30 = max(material_1->shape_radii_0[int(0)] - float4(_S23, _S24, _S25, _S24), _S29);
    float4 _S31 = max(material_1->shape_radii_0[int(1)] - float4(_S25, _S27, _S23, _S27), _S29);
    float _S32 = shape_coverage_0(_S22.uv_0, &kernelContext_3);
    bool _S33;
    if(_S26 > 0.0f)
    {
        _S33 = _S28 > 0.0f;
    }
    else
    {
        _S33 = false;
    }
    float inner_0;
    if(_S33)
    {
        inner_0 = rounded_rect_coverage_0(_S22.uv_0, inner_rect_0, _S30, _S31);
    }
    else
    {
        inner_0 = 0.0f;
    }
    float4 _S34 = border_color_0(_S22.uv_0, &kernelContext_3);
    float _S35 = max(_S32 - inner_0, 0.0f);
    float border_alpha_0 = _S34.w * _S35;
    float fill_alpha_0 = _S22.color_0.w * (_S32 - border_alpha_0);
    float4 _S36 = float4(_S34.xyz * float3(_S35)  + _S22.color_0.xyz * float3(fill_alpha_0) , border_alpha_0 + fill_alpha_0);
    float _S37 = clip_coverage_0(_S22.point_1, &kernelContext_3);
    pixelOutput_0 _S38 = { straight_0(_S36 * float4(_S37) ) };
    return _S38;
}

