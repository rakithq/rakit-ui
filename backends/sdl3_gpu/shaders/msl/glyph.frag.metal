// Generated from slang/glyph.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
float correct_0(float a_0, float3 color_0)
{
    float text_0 = pow(dot(pow(color_0, float3(1.2000000476837158f) ), float3(0.2125999927520752f, 0.71520000696182251f, 0.072200000286102295f)), 0.83333331346511841f);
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
    return max(0.5f * (length(dfdx(p_0)) + length(dfdy(p_0))), 9.99999997475242708e-07f);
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

float rounded_rect_distance_0(float2 p_1, float4 rect_0, float4 radii_top_1, float4 radii_bottom_1)
{
    float2 half_size_0 = rect_0.zw * float2(0.5f) ;
    float2 offset_1 = p_1 - (rect_0.xy + half_size_0);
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
        return (size_0 - 1.0f) / max(length(q_0 / (_S3 * _S3) / float2(max(size_0, 9.99999997475242708e-07f)) ), 9.99999997475242708e-07f);
    }
    return length(max(edge_0, float2(0.0f) )) + min(max(edge_0.x, edge_0.y), 0.0f);
}

float rounded_rect_coverage_0(float2 p_2, float4 rect_1, float4 radii_top_2, float4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_2);
    float _S5 = p_2.x;
    float _S6 = p_2.y;
    float2 _S7 = max(float2(length(float2(dfdx(_S5), dfdy(_S5))), length(float2(dfdx(_S6), dfdy(_S6)))), float2(9.99999997475242708e-07f) );
    float2 _S8 = float2(0.5f) ;
    float2 half_size_1 = rect_1.zw * _S8;
    float2 offset_2 = p_2 - (rect_1.xy + half_size_1);
    float2 _S9 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S10;
    if((_S9.x) <= 0.0f)
    {
        _S10 = true;
    }
    else
    {
        _S10 = (_S9.y) <= 0.0f;
    }
    if(_S10)
    {
        float2 inside_0 = saturate(_S8 - (abs(offset_2) - half_size_1) / _S7);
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
    texture2d<float, access::sample> atlas_texture_0;
    sampler atlas_sampler_0;
    Clip_0 constant* clip_0;
};

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_0)
{
    if((kernelContext_0->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S11 = point_0.x;
    float _S12 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_0->clip_0->matrix_0.x * _S11 + kernelContext_0->clip_0->matrix_0.z * _S12 + kernelContext_0->clip_0->offset_kind_0.x, kernelContext_0->clip_0->matrix_0.y * _S11 + kernelContext_0->clip_0->matrix_0.w * _S12 + kernelContext_0->clip_0->offset_kind_0.y), kernelContext_0->clip_0->rect_2, kernelContext_0->clip_0->radii_0[int(0)], kernelContext_0->clip_0->radii_0[int(1)]);
}

struct pixelOutput_0
{
    float4 output_0 [[color(0)]];
};

struct pixelInput_0
{
    float4 color_1 [[user(COLOR)]];
    float2 uv_0 [[user(TEXCOORD)]];
    float2 point_1 [[user(TEXCOORD_1)]];
};

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S13 [[stage_in]], float4 position_0 [[position]], texture2d<float, access::sample> atlas_texture_1 [[texture(0)]], sampler atlas_sampler_1 [[sampler(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_1;
    (&kernelContext_1)->atlas_texture_0 = atlas_texture_1;
    (&kernelContext_1)->atlas_sampler_0 = atlas_sampler_1;
    (&kernelContext_1)->clip_0 = clip_1;
    ;
    float d_0 = (((&kernelContext_1)->atlas_texture_0).sample(((&kernelContext_1)->atlas_sampler_0), (_S13.uv_0))).x;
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
    float3 _S14 = _S13.color_1.xyz;
    float _S15 = _S13.color_1.w * correct_0(coverage_0, _S14);
    float _S16 = clip_coverage_0(_S13.point_1, &kernelContext_1);
    pixelOutput_0 _S17 = { float4(_S14, _S15 * _S16) };
    return _S17;
}

