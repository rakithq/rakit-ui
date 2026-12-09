// Generated from slang/glyph.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#version 450
layout(row_major) uniform;
layout(row_major) buffer;
layout(binding = 0, set = 2)
uniform sampler2D atlas_0;

struct Clip_0
{
    vec4 rect_0;
    vec4  radii_0[2];
    vec4 matrix_0;
    vec4 offset_kind_0;
};

layout(binding = 1, set = 3)
layout(std140) uniform block_Clip_0
{
    vec4 rect_0;
    vec4  radii_0[2];
    vec4 matrix_0;
    vec4 offset_kind_0;
}clip_0;
float saturate_0(float x_0)
{
    return clamp(x_0, 0.0, 1.0);
}

vec2 saturate_1(vec2 x_1)
{
    return clamp(x_1, vec2(0.0), vec2(1.0));
}

float correct_0(float a_0, vec3 color_0)
{
    float text_0 = pow(dot(pow(color_0, vec3(1.2000000476837158)), vec3(0.2125999927520752, 0.71520000696182251, 0.072200000286102295)), 0.83333331346511841);
    float background_0 = 1.0 - text_0;
    float linear_text_0 = pow(text_0, 1.2000000476837158);
    float linear_background_0 = pow(background_0, 1.2000000476837158);
    float boosted_0 = a_0 + (1.0 - a_0) * 0.20000000298023224 * linear_background_0 * a_0;
    float _S1 = text_0 - background_0;
    if((abs(_S1)) < 0.00390625)
    {
        return boosted_0;
    }
    return clamp((pow(linear_text_0 * boosted_0 + (1.0 - boosted_0) * linear_background_0, 0.83333331346511841) - background_0) / _S1, 0.0, 1.0);
}

float pixel_size_0(vec2 p_0)
{
    return max(0.5 * (length(dFdx(p_0)) + length(dFdy(p_0))), 9.99999997475242708e-07);
}

vec2 corner_radii_0(vec2 offset_0, vec4 radii_top_0, vec4 radii_bottom_0)
{
    vec2 _S2;
    if((offset_0.x) < 0.0)
    {
        if((offset_0.y) < 0.0)
        {
            _S2 = radii_top_0.xy;
        }
        else
        {
            _S2 = radii_bottom_0.zw;
        }
        return _S2;
    }
    if((offset_0.y) < 0.0)
    {
        _S2 = radii_top_0.zw;
    }
    else
    {
        _S2 = radii_bottom_0.xy;
    }
    return _S2;
}

float rounded_rect_distance_0(vec2 p_1, vec4 rect_1, vec4 radii_top_1, vec4 radii_bottom_1)
{
    vec2 half_size_0 = rect_1.zw * 0.5;
    vec2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    vec2 _S3 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    vec2 edge_0 = abs(offset_1) - half_size_0;
    vec2 q_0 = edge_0 + _S3;
    bool _S4;
    if((q_0.x) > 0.0)
    {
        _S4 = (q_0.y) > 0.0;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        _S4 = (_S3.x) > 0.0;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        _S4 = (_S3.y) > 0.0;
    }
    else
    {
        _S4 = false;
    }
    if(_S4)
    {
        float size_0 = length(q_0 / _S3);
        return (size_0 - 1.0) / max(length(q_0 / (_S3 * _S3) / max(size_0, 9.99999997475242708e-07)), 9.99999997475242708e-07);
    }
    return length(max(edge_0, vec2(0.0))) + min(max(edge_0.x, edge_0.y), 0.0);
}

float rounded_rect_coverage_0(vec2 p_2, vec4 rect_2, vec4 radii_top_2, vec4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_2);
    float _S5 = p_2.x;
    float _S6 = p_2.y;
    vec2 _S7 = max(vec2(length(vec2(dFdx(_S5), dFdy(_S5))), length(vec2(dFdx(_S6), dFdy(_S6)))), vec2(9.99999997475242708e-07));
    vec2 half_size_1 = rect_2.zw * 0.5;
    vec2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    vec2 _S8 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S9;
    if((_S8.x) <= 0.0)
    {
        _S9 = true;
    }
    else
    {
        _S9 = (_S8.y) <= 0.0;
    }
    if(_S9)
    {
        vec2 inside_0 = saturate_1(0.5 - (abs(offset_2) - half_size_1) / _S7);
        return inside_0.x * inside_0.y;
    }
    return saturate_0(0.5 - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float clip_coverage_0(vec2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5)
    {
        return 1.0;
    }
    float _S10 = point_0.x;
    float _S11 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S10 + clip_0.matrix_0.z * _S11 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S10 + clip_0.matrix_0.w * _S11 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
}

layout(location = 0)
out vec4 entryPointParam_main_0;

layout(location = 0)
in vec4 input_color_0;

layout(location = 1)
in vec2 input_uv_0;

layout(location = 2)
in vec2 input_point_0;

void main()
{
    float d_0 = (texture((atlas_0), (input_uv_0))).x;
    float w_0 = (fwidth((d_0)));
    float coverage_0;
    if(w_0 > 0.0)
    {
        coverage_0 = clamp((d_0 - 0.5) / w_0 + 0.5, 0.0, 1.0);
    }
    else
    {
        coverage_0 = step(0.5, d_0);
    }
    entryPointParam_main_0 = vec4(input_color_0.xyz, input_color_0.w * correct_0(coverage_0, input_color_0.xyz) * clip_coverage_0(input_point_0));
    return;
}

