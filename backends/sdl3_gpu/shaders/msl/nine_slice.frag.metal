// Generated from slang/nine_slice.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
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
    return max(0.5f * (length(dfdx(p_0)) + length(dfdy(p_0))), 9.99999997475242708e-07f);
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

float rounded_rect_distance_0(float2 p_1, float4 rect_0, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_0.zw * float2(0.5f) ;
    float2 offset_1 = p_1 - (rect_0.xy + half_size_0);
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
        return (size_1 - 1.0f) / max(length(q_0 / (_S5 * _S5) / float2(max(size_1, 9.99999997475242708e-07f)) ), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, float2(0.0f) )) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_1, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_2 = pixel_size_0(p_2);
    float _S7 = p_2.x;
    float _S8 = p_2.y;
    float2 _S9 = max(float2(length(float2(dfdx(_S7), dfdy(_S7))), length(float2(dfdx(_S8), dfdy(_S8)))), float2(9.99999997475242708e-07f) );
    float2 _S10 = float2(0.5f) ;
    float2 half_size_1 = rect_1.zw * _S10;
    float2 offset_2 = p_2 - (rect_1.xy + half_size_1);
    float2 _S11 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S12;
    if((_S11.x) <= 0.0f)
    {
        _S12 = true;
    }
    else
    {
        _S12 = (_S11.y) <= 0.0f;
    }
    if(_S12)
    {
        float2 inside_0 = saturate(_S10 - (abs(offset_2) - half_size_1) / _S9);
        return inside_0.x * inside_0.y;
    }
    return saturate(0.5f - rounded_rect_distance_0(p_2, rect_1, radii_top_2, radii_bottom_2) / size_2);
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
    texture2d<float, access::sample> image_texture_0;
    sampler image_sampler_0;
    Clip_0 constant* clip_0;
};

float shape_coverage_0(float2 p_3, KernelContext_0 thread* kernelContext_0)
{
    return rounded_rect_coverage_0(p_3, kernelContext_0->material_0->shape_rect_0, kernelContext_0->material_0->shape_radii_0[int(0)], kernelContext_0->material_0->shape_radii_0[int(1)]);
}

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_1)
{
    if((kernelContext_1->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S13 = point_0.x;
    float _S14 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_1->clip_0->matrix_0.x * _S13 + kernelContext_1->clip_0->matrix_0.z * _S14 + kernelContext_1->clip_0->offset_kind_0.x, kernelContext_1->clip_0->matrix_0.y * _S13 + kernelContext_1->clip_0->matrix_0.w * _S14 + kernelContext_1->clip_0->offset_kind_0.y), kernelContext_1->clip_0->rect_2, kernelContext_1->clip_0->radii_0[int(0)], kernelContext_1->clip_0->radii_0[int(1)]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S15 = premultiplied_0.w;
    float4 _S16;
    if(_S15 > 0.0f)
    {
        _S16 = float4(premultiplied_0.xyz / float3(_S15) , _S15);
    }
    else
    {
        _S16 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S16;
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

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S17 [[stage_in]], float4 position_0 [[position]], Material_0 constant* material_1 [[buffer(0)]], texture2d<float, access::sample> image_texture_1 [[texture(0)]], sampler image_sampler_1 [[sampler(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_2;
    (&kernelContext_2)->material_0 = material_1;
    (&kernelContext_2)->image_texture_0 = image_texture_1;
    (&kernelContext_2)->image_sampler_0 = image_sampler_1;
    (&kernelContext_2)->clip_0 = clip_1;
    float _S18 = material_1->shape_rect_0.x;
    float _S19 = material_1->shape_rect_0.y;
    float2 coordinates_0 = float2(slice_axis_0(_S17.uv_0.x, _S18, _S18 + material_1->shape_rect_0.z, material_1->slice_widths_0.w, material_1->slice_widths_0.y, material_1->slice_0.w, material_1->slice_0.y), slice_axis_0(_S17.uv_0.y, _S19, _S19 + material_1->shape_rect_0.w, material_1->slice_widths_0.x, material_1->slice_widths_0.z, material_1->slice_0.x, material_1->slice_0.z));
    ;
    float _S20 = _S17.color_0.w;
    float4 _S21 = (((&kernelContext_2)->image_texture_0).sample(((&kernelContext_2)->image_sampler_0), (coordinates_0))) * float4(_S17.color_0.xyz * float3(_S20) , _S20);
    float _S22 = shape_coverage_0(_S17.uv_0, &kernelContext_2);
    float4 _S23 = _S21 * float4(_S22) ;
    float _S24 = clip_coverage_0(_S17.point_1, &kernelContext_2);
    pixelOutput_0 _S25 = { straight_0(_S23 * float4(_S24) ) };
    return _S25;
}

