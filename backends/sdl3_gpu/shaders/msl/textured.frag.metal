// Generated from slang/textured.slang by scripts/generate-reference-shaders.sh.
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
    texture2d<float, access::sample> image_texture_0;
    sampler image_sampler_0;
    Clip_0 constant* clip_0;
};

float shape_coverage_0(float2 p_3, KernelContext_0 thread* kernelContext_0)
{
    return rounded_rect_coverage_0(p_3, kernelContext_0->material_0->shape_rect_0, kernelContext_0->material_0->shape_radii_0[int(0)], kernelContext_0->material_0->shape_radii_0[int(1)]);
}

bool has_flag_0(uint flag_0, KernelContext_0 thread* kernelContext_1)
{
    return (uint(kernelContext_1->material_0->params_0.y) & flag_0) != 0U;
}

float axis_coverage_0(float place_0, float pixels_per_unit_0)
{
    return saturate(min(place_0, 1.0f - place_0) * pixels_per_unit_0 + 0.5f);
}

float clip_coverage_0(float2 point_0, KernelContext_0 thread* kernelContext_2)
{
    if((kernelContext_2->clip_0->offset_kind_0.z) < 0.5f)
    {
        return 1.0f;
    }
    float _S10 = point_0.x;
    float _S11 = point_0.y;
    return rounded_rect_coverage_0(float2(kernelContext_2->clip_0->matrix_0.x * _S10 + kernelContext_2->clip_0->matrix_0.z * _S11 + kernelContext_2->clip_0->offset_kind_0.x, kernelContext_2->clip_0->matrix_0.y * _S10 + kernelContext_2->clip_0->matrix_0.w * _S11 + kernelContext_2->clip_0->offset_kind_0.y), kernelContext_2->clip_0->rect_2, kernelContext_2->clip_0->radii_0[int(0)], kernelContext_2->clip_0->radii_0[int(1)]);
}

float4 straight_0(float4 premultiplied_0)
{
    float _S12 = premultiplied_0.w;
    float4 _S13;
    if(_S12 > 0.0f)
    {
        _S13 = float4(premultiplied_0.xyz / float3(_S12) , _S12);
    }
    else
    {
        _S13 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    return _S13;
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

[[fragment]] pixelOutput_0 main_0(pixelInput_0 _S14 [[stage_in]], float4 position_0 [[position]], Material_0 constant* material_1 [[buffer(0)]], texture2d<float, access::sample> image_texture_1 [[texture(0)]], sampler image_sampler_1 [[sampler(0)]], Clip_0 constant* clip_1 [[buffer(1)]])
{
    thread KernelContext_0 kernelContext_3;
    (&kernelContext_3)->material_0 = material_1;
    (&kernelContext_3)->image_texture_0 = image_texture_1;
    (&kernelContext_3)->image_sampler_0 = image_sampler_1;
    (&kernelContext_3)->clip_0 = clip_1;
    float2 _S15 = max(material_1->geometry_0.zw, float2(9.99999997475242708e-07f) );
    float2 place_1 = (_S14.uv_0 - material_1->geometry_0.xy) / _S15;
    thread uint texture_width_0;
    thread uint texture_height_0;
    (*((&texture_width_0)) = (image_texture_1).get_width(0)),(*((&texture_height_0)) = (image_texture_1).get_height(0));
    float2 pixels_0 = _S15 / float2(pixel_size_0(_S14.uv_0)) ;
    float _S16 = shape_coverage_0(_S14.uv_0, &kernelContext_3);
    thread float2 coordinates_0 = place_1;
    float2 half_texel_0 = float2(0.5f)  / float2(float(texture_width_0), float(texture_height_0));
    bool _S17 = has_flag_0(4U, &kernelContext_3);
    float coverage_0;
    if(!_S17)
    {
        float _S18 = place_1.x;
        float coverage_1 = _S16 * axis_coverage_0(_S18, pixels_0.x);
        float _S19 = half_texel_0.x;
        coordinates_0.x = clamp(_S18, _S19, 1.0f - _S19);
        coverage_0 = coverage_1;
    }
    else
    {
        coverage_0 = _S16;
    }
    bool _S20 = has_flag_0(8U, &kernelContext_3);
    if(!_S20)
    {
        float _S21 = place_1.y;
        float coverage_2 = coverage_0 * axis_coverage_0(_S21, pixels_0.y);
        float _S22 = half_texel_0.y;
        coordinates_0.y = clamp(_S21, _S22, 1.0f - _S22);
        coverage_0 = coverage_2;
    }
    float _S23 = _S14.color_0.w;
    float4 _S24 = (((&kernelContext_3)->image_texture_0).sample(((&kernelContext_3)->image_sampler_0), (coordinates_0), gradient2d((dfdx(place_1)), (dfdy(place_1))))) * float4(_S14.color_0.xyz * float3(_S23) , _S23) * float4(coverage_0) ;
    float _S25 = clip_coverage_0(_S14.point_1, &kernelContext_3);
    pixelOutput_0 _S26 = { straight_0(_S24 * float4(_S25) ) };
    return _S26;
}

