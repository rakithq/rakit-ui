// Generated from slang/rounded_box.slang by scripts/generate-reference-shaders.sh.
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

float shape_coverage_0(vec2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[0], material_0.shape_radii_0[1]);
}

int border_side_0(vec2 p_4)
{
    float _S4 = p_4.y;
    float _S5 = material_0.shape_rect_0.y;
    float _S6 = material_0.shape_rect_0.x;
    float _S7 = p_4.x;
    vec4 parts_0 = vec4(_S4 - _S5, _S6 + material_0.shape_rect_0.z - _S7, _S5 + material_0.shape_rect_0.w - _S4, _S7 - _S6) / max(material_0.border_widths_0, vec4(9.99999997475242708e-07)) + mix(vec4(0.0), vec4(1.0e+09), lessThanEqual(material_0.border_widths_0,vec4(0.0)));
    float smallest_0 = parts_0.x;
    int side_0 = 0;
    int index_0 = 1;
    for(;;)
    {
        if(index_0 < 4)
        {
        }
        else
        {
            break;
        }
        int _S8 = index_0;
        if((parts_0[index_0]) < smallest_0)
        {
            smallest_0 = parts_0[_S8];
            side_0 = index_0;
        }
        index_0 = index_0 + 1;
    }
    return side_0;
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

vec4 straight_0(vec4 premultiplied_0)
{
    float _S11 = premultiplied_0.w;
    vec4 _S12;
    if(_S11 > 0.0)
    {
        _S12 = vec4(premultiplied_0.xyz / _S11, _S11);
    }
    else
    {
        _S12 = vec4(0.0, 0.0, 0.0, 0.0);
    }
    return _S12;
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
    float _S13 = material_0.border_widths_0.w;
    float _S14 = material_0.border_widths_0.x;
    float _S15 = material_0.border_widths_0.y;
    float _S16 = material_0.shape_rect_0.z - _S15 - _S13;
    float _S17 = material_0.border_widths_0.z;
    float _S18 = material_0.shape_rect_0.w - _S14 - _S17;
    vec4 inner_rect_0 = vec4(material_0.shape_rect_0.x + _S13, material_0.shape_rect_0.y + _S14, _S16, _S18);
    const vec4 _S19 = vec4(0.0);
    vec4 _S20 = max(material_0.shape_radii_0[0] - vec4(_S13, _S14, _S15, _S14), _S19);
    vec4 _S21 = max(material_0.shape_radii_0[1] - vec4(_S15, _S17, _S13, _S17), _S19);
    float outer_0 = shape_coverage_0(input_uv_0);
    bool _S22;
    if(_S16 > 0.0)
    {
        _S22 = _S18 > 0.0;
    }
    else
    {
        _S22 = false;
    }
    float inner_0;
    if(_S22)
    {
        inner_0 = rounded_rect_coverage_0(input_uv_0, inner_rect_0, _S20, _S21);
    }
    else
    {
        inner_0 = 0.0;
    }
    float border_alpha_0 = material_0.border_colors_0[border_side_0(input_uv_0)].w * max(outer_0 - inner_0, 0.0);
    float fill_alpha_0 = input_color_0.w * (outer_0 - border_alpha_0);
    entryPointParam_main_0 = straight_0(vec4(material_0.border_colors_0[border_side_0(input_uv_0)].xyz * border_alpha_0 + input_color_0.xyz * fill_alpha_0, border_alpha_0 + fill_alpha_0) * clip_coverage_0(input_point_0));
    return;
}

