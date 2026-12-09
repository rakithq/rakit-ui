// Generated from slang/nine_slice.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#version 450
layout(row_major) uniform;
layout(row_major) buffer;
struct Material_0
{
    vec4 shape_rect_0;
    vec4  shape_radii_0[2];
    vec4 clip_rect_0;
    vec4  clip_radii_0[2];
    vec4 border_widths_0;
    vec4  border_colors_0[4];
    vec4 geometry_0;
    vec4 slice_0;
    vec4 slice_widths_0;
    vec4 params_0;
    vec4  stop_colors_0[8];
    vec4  stop_offsets_0[2];
};

layout(binding = 0, set = 3)
layout(std140) uniform block_Material_0
{
    vec4 shape_rect_0;
    vec4  shape_radii_0[2];
    vec4 clip_rect_0;
    vec4  clip_radii_0[2];
    vec4 border_widths_0;
    vec4  border_colors_0[4];
    vec4 geometry_0;
    vec4 slice_0;
    vec4 slice_widths_0;
    vec4 params_0;
    vec4  stop_colors_0[8];
    vec4  stop_offsets_0[2];
}material_0;
layout(binding = 0, set = 2)
uniform sampler2D image_0;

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

float slice_axis_0(float place_0, float low_0, float high_0, float start_0, float end_0, float start_texture_0, float end_texture_0)
{
    float size_0 = high_0 - low_0;
    float _S1 = start_0 + end_0;
    float factor_0;
    if(_S1 > size_0)
    {
        factor_0 = size_0 / max(_S1, 9.99999997475242708e-07);
    }
    else
    {
        factor_0 = 1.0;
    }
    float _S2 = start_0 * factor_0;
    float _S3 = end_0 * factor_0;
    float local_0 = place_0 - low_0;
    if(local_0 < _S2)
    {
        return local_0 / max(_S2, 9.99999997475242708e-07) * start_texture_0;
    }
    if(local_0 > (size_0 - _S3))
    {
        return 1.0 - (size_0 - local_0) / max(_S3, 9.99999997475242708e-07) * end_texture_0;
    }
    return start_texture_0 + (local_0 - _S2) / max(size_0 - _S2 - _S3, 9.99999997475242708e-07) * (1.0 - start_texture_0 - end_texture_0);
}

float pixel_size_0(vec2 p_0)
{
    return max(0.5 * (length(dFdx(p_0)) + length(dFdy(p_0))), 9.99999997475242708e-07);
}

vec2 corner_radii_0(vec2 offset_0, vec4 radii_top_0, vec4 radii_bottom_0)
{
    vec2 _S4;
    if((offset_0.x) < 0.0)
    {
        if((offset_0.y) < 0.0)
        {
            _S4 = radii_top_0.xy;
        }
        else
        {
            _S4 = radii_bottom_0.zw;
        }
        return _S4;
    }
    if((offset_0.y) < 0.0)
    {
        _S4 = radii_top_0.zw;
    }
    else
    {
        _S4 = radii_bottom_0.xy;
    }
    return _S4;
}

float rounded_rect_distance_0(vec2 p_1, vec4 rect_1, vec4 radii_top_1, vec4 radii_bottom_1)
{
    vec2 half_size_0 = rect_1.zw * 0.5;
    vec2 offset_1 = p_1 - (rect_1.xy + half_size_0);
    vec2 _S5 = min(corner_radii_0(offset_1, radii_top_1, radii_bottom_1), half_size_0);
    vec2 edge_0 = abs(offset_1) - half_size_0;
    vec2 q_0 = edge_0 + _S5;
    bool _S6;
    if((q_0.x) > 0.0)
    {
        _S6 = (q_0.y) > 0.0;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        _S6 = (_S5.x) > 0.0;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        _S6 = (_S5.y) > 0.0;
    }
    else
    {
        _S6 = false;
    }
    if(_S6)
    {
        float size_1 = length(q_0 / _S5);
        return (size_1 - 1.0) / max(length(q_0 / (_S5 * _S5) / max(size_1, 9.99999997475242708e-07)), 9.99999997475242708e-07);
    }
    return length(max(edge_0, vec2(0.0))) + min(max(edge_0.x, edge_0.y), 0.0);
}

float rounded_rect_coverage_0(vec2 p_2, vec4 rect_2, vec4 radii_top_2, vec4 radii_bottom_2)
{
    float size_2 = pixel_size_0(p_2);
    float _S7 = p_2.x;
    float _S8 = p_2.y;
    vec2 _S9 = max(vec2(length(vec2(dFdx(_S7), dFdy(_S7))), length(vec2(dFdx(_S8), dFdy(_S8)))), vec2(9.99999997475242708e-07));
    vec2 half_size_1 = rect_2.zw * 0.5;
    vec2 offset_2 = p_2 - (rect_2.xy + half_size_1);
    vec2 _S10 = min(corner_radii_0(offset_2, radii_top_2, radii_bottom_2), half_size_1);
    bool _S11;
    if((_S10.x) <= 0.0)
    {
        _S11 = true;
    }
    else
    {
        _S11 = (_S10.y) <= 0.0;
    }
    if(_S11)
    {
        vec2 inside_0 = saturate_1(0.5 - (abs(offset_2) - half_size_1) / _S9);
        return inside_0.x * inside_0.y;
    }
    return saturate_0(0.5 - rounded_rect_distance_0(p_2, rect_2, radii_top_2, radii_bottom_2) / size_2);
}

float shape_coverage_0(vec2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[0], material_0.shape_radii_0[1]);
}

float clip_coverage_0(vec2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5)
    {
        return 1.0;
    }
    float _S12 = point_0.x;
    float _S13 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S12 + clip_0.matrix_0.z * _S13 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S12 + clip_0.matrix_0.w * _S13 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
}

vec4 straight_0(vec4 premultiplied_0)
{
    float _S14 = premultiplied_0.w;
    vec4 _S15;
    if(_S14 > 0.0)
    {
        _S15 = vec4(premultiplied_0.xyz / _S14, _S14);
    }
    else
    {
        _S15 = vec4(0.0, 0.0, 0.0, 0.0);
    }
    return _S15;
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
    float _S16 = material_0.shape_rect_0.x;
    float _S17 = material_0.shape_rect_0.y;
    entryPointParam_main_0 = straight_0((texture((image_0), (vec2(slice_axis_0(input_uv_0.x, _S16, _S16 + material_0.shape_rect_0.z, material_0.slice_widths_0.w, material_0.slice_widths_0.y, material_0.slice_0.w, material_0.slice_0.y), slice_axis_0(input_uv_0.y, _S17, _S17 + material_0.shape_rect_0.w, material_0.slice_widths_0.x, material_0.slice_widths_0.z, material_0.slice_0.x, material_0.slice_0.z))))) * vec4(input_color_0.xyz * input_color_0.w, input_color_0.w) * shape_coverage_0(input_uv_0) * clip_coverage_0(input_point_0));
    return;
}

