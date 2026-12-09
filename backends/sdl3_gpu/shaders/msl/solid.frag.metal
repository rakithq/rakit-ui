// Generated from slang/solid.slang by scripts/generate-reference-shaders.sh.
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

struct Clip_0
{
    float4 rect_2;
    array<float4, int(2)> radii_0;
    float4 matrix_0;
    float4 offset_kind_0;
};

struct KernelContext_0
{
    Clip_0 constant* clip_0;
};

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_0)
{
    if((kernelContext_0->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S10 = point_0.x;
    float _S11 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_0->clip_0->matrix_0.x * _S10 + kernelContext_0->clip_0->matrix_0.z * _S11 + kernelContext_0->clip_0->offset_kind_0.x, kernelContext_0->clip_0->matrix_0.y * _S10 + kernelContext_0->clip_0->matrix_0.w * _S11 + kernelContext_0->clip_0->offset_kind_0.y), kernelContext_0->clip_0->rect_2, kernelContext_0->clip_0->radii_0[int(0)], kernelContext_0->clip_0->radii_0[int(1)]);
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

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S12 [[stage_in]], float4 position_0 [[position]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_1;
    (&kernelContext_1)->clip_0 = clip_1;
    float3 _S13 = _S12.color_0.xyz;
    float _S14 = _S12.color_0.w;
    float _S15 = clip_coverage_0(_S12.point_1, &kernelContext_1);
    pixelOutput_0 _S16 = { float4(_S13, _S14 * _S15) };
    return _S16;
}

