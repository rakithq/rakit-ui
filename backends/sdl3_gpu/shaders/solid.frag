// Generated from slang/solid.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#version 450
layout(row_major) uniform;
layout(row_major) buffer;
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

float pixel_size_0(vec2 p_0)
{
    return max(0.5 * (length(dFdx(p_0)) + length(dFdy(p_0))), 9.99999997475242708e-07);
}

vec2 corner_radii_0(vec2 offset_0, vec4 radii_top_0, vec4 radii_bottom_0)
{
    vec2 _S1;
    if((offset_0.x) < 0.0)
    {
        if((offset_0.y) < 0.0)
        {
            _S1 = radii_top_0.xy;
        }
        else
        {
            _S1 = radii_bottom_0.zw;
        }
        return _S1;
    }
    if((offset_0.y) < 0.0)
    {
        _S1 = radii_top_0.zw;
    }
    else
    {
        _S1 = radii_bottom_0.xy;
    }
    return _S1;
}

float rounded_rect_distance_0(vec2 p_1, vec4 rect_1, vec4 radii_top_1, vec4 radii_bottom_1)
{
    vec2 half_size_0 = rect_1.zw * 0.5;
    vec2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    vec2 _S2 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    vec2 edge_0 = abs(offset_1) - half_size_0;
    vec2 q_0 = edge_0 + _S2;
    bool _S3;
    if((q_0.x) > 0.0)
    {
        _S3 = (q_0.y) > 0.0;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        _S3 = (_S2.x) > 0.0;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        _S3 = (_S2.y) > 0.0;
    }
    else
    {
        _S3 = false;
    }
    if(_S3)
    {
        float size_0 = length(q_0 / _S2);
        return (size_0 - 1.0) / max(length(q_0 / (_S2 * _S2) / max(size_0, 9.99999997475242708e-07)), 9.99999997475242708e-07);
    }
    return length(max(edge_0, vec2(0.0))) + min(max(edge_0.x, edge_0.y), 0.0);
}

float rounded_rect_coverage_0(vec2 p_2, vec4 rect_2, vec4 radii_top_2, vec4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_2);
    float _S4 = p_2.x;
    float _S5 = p_2.y;
    vec2 _S6 = max(vec2(length(vec2(dFdx(_S4), dFdy(_S4))), length(vec2(dFdx(_S5), dFdy(_S5)))), vec2(9.99999997475242708e-07));
    vec2 half_size_1 = rect_2.zw * 0.5;
    vec2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    vec2 _S7 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S8;
    if((_S7.x) <= 0.0)
    {
        _S8 = true;
    }
    else
    {
        _S8 = (_S7.y) <= 0.0;
    }
    if(_S8)
    {
        vec2 inside_0 = saturate_1(0.5 - (abs(offset_2) - half_size_1) / _S6);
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
    float _S9 = point_0.x;
    float _S10 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S9 + clip_0.matrix_0.z * _S10 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S9 + clip_0.matrix_0.w * _S10 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
}

layout(location = 0)
out vec4 entryPointParam_main_0;

layout(location = 0)
in vec4 input_color_0;

layout(location = 2)
in vec2 input_point_0;

void main()
{
    entryPointParam_main_0 = vec4(input_color_0.xyz, input_color_0.w * clip_coverage_0(input_point_0));
    return;
}

