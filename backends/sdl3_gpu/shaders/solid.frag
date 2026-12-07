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

float rounded_rect_distance_0(vec2 p_0, vec4 rect_1, vec4 radii_top_1, vec4 radii_bottom_1)
{
    vec2 half_size_0 = rect_1.zw * 0.5;
    vec2 offset_1 = p_0 - (rect_1.xy + half_size_0);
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

float pixel_size_0(vec2 p_1)
{
    return max(0.5 * (length(dFdx(p_1)) + length(dFdy(p_1))), 9.99999997475242708e-07);
}

float rounded_rect_coverage_0(vec2 p_2, vec4 rect_2, vec4 radii_top_2, vec4 radii_bottom_2)
{
    return saturate_0(0.5 - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / pixel_size_0(p_2));
}

float clip_coverage_0(vec2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5)
    {
        return 1.0;
    }
    float _S4 = point_0.x;
    float _S5 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S4 + clip_0.matrix_0.z * _S5 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S4 + clip_0.matrix_0.w * _S5 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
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

