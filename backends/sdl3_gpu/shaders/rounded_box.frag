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

float shape_coverage_0(vec2 p_3)
{
    return rounded_rect_coverage_0(p_3, material_0.shape_rect_0, material_0.shape_radii_0[0], material_0.shape_radii_0[1]);
}

vec4 border_color_0(vec2 p_4)
{
    vec2 along_x_0 = dFdx(p_4);
    vec2 along_y_0 = dFdy(p_4);
    vec4 _S9 = max(material_0.border_widths_0, vec4(9.99999997475242708e-07));
    float _S10 = p_4.y;
    float _S11 = material_0.shape_rect_0.y;
    float _S12 = material_0.shape_rect_0.x;
    float _S13 = p_4.x;
    vec4 parts_0 = vec4(_S10 - _S11, _S12 + material_0.shape_rect_0.z - _S13, _S11 + material_0.shape_rect_0.w - _S10, _S13 - _S12) / _S9 + mix(vec4(0.0), vec4(1.0e+09), lessThanEqual(material_0.border_widths_0,vec4(0.0)));
    vec2  gradients_0[4] = vec2[](vec2(0.0, 1.0 / _S9.x), vec2(-1.0 / _S9.y, 0.0), vec2(0.0, -1.0 / _S9.z), vec2(1.0 / _S9.w, 0.0));
    int first_0 = 0;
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
        if((parts_0[index_0]) < (parts_0[first_0]))
        {
            first_0 = index_0;
        }
        index_0 = index_0 + 1;
    }
    if(first_0 == 0)
    {
        index_0 = 1;
    }
    else
    {
        index_0 = 0;
    }
    int second_0 = index_0;
    index_0 = 0;
    for(;;)
    {
        if(index_0 < 4)
        {
        }
        else
        {
            break;
        }
        bool _S14;
        if(index_0 != first_0)
        {
            _S14 = (parts_0[index_0]) < (parts_0[second_0]);
        }
        else
        {
            _S14 = false;
        }
        if(_S14)
        {
            second_0 = index_0;
        }
        index_0 = index_0 + 1;
    }
    vec2 gradient_0 = gradients_0[second_0] - gradients_0[first_0];
    float near_weight_0 = saturate_0(0.5 + (parts_0[second_0] - parts_0[first_0]) / max(length(vec2(dot(gradient_0, along_x_0), dot(gradient_0, along_y_0))), 9.99999997475242708e-07));
    float _S15 = material_0.border_colors_0[first_0].w;
    float _S16 = material_0.border_colors_0[second_0].w;
    return vec4(material_0.border_colors_0[first_0].xyz * _S15, _S15) * near_weight_0 + vec4(material_0.border_colors_0[second_0].xyz * _S16, _S16) * (1.0 - near_weight_0);
}

float clip_coverage_0(vec2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5)
    {
        return 1.0;
    }
    float _S17 = point_0.x;
    float _S18 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S17 + clip_0.matrix_0.z * _S18 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S17 + clip_0.matrix_0.w * _S18 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
}

vec4 straight_0(vec4 premultiplied_0)
{
    float _S19 = premultiplied_0.w;
    vec4 _S20;
    if(_S19 > 0.0)
    {
        _S20 = vec4(premultiplied_0.xyz / _S19, _S19);
    }
    else
    {
        _S20 = vec4(0.0, 0.0, 0.0, 0.0);
    }
    return _S20;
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
    float _S21 = material_0.border_widths_0.w;
    float _S22 = material_0.border_widths_0.x;
    float _S23 = material_0.border_widths_0.y;
    float _S24 = material_0.shape_rect_0.z - _S23 - _S21;
    float _S25 = material_0.border_widths_0.z;
    float _S26 = material_0.shape_rect_0.w - _S22 - _S25;
    vec4 inner_rect_0 = vec4(material_0.shape_rect_0.x + _S21, material_0.shape_rect_0.y + _S22, _S24, _S26);
    const vec4 _S27 = vec4(0.0);
    vec4 _S28 = max(material_0.shape_radii_0[0] - vec4(_S21, _S22, _S23, _S22), _S27);
    vec4 _S29 = max(material_0.shape_radii_0[1] - vec4(_S23, _S25, _S21, _S25), _S27);
    float outer_0 = shape_coverage_0(input_uv_0);
    bool _S30;
    if(_S24 > 0.0)
    {
        _S30 = _S26 > 0.0;
    }
    else
    {
        _S30 = false;
    }
    float inner_0;
    if(_S30)
    {
        inner_0 = rounded_rect_coverage_0(input_uv_0, inner_rect_0, _S28, _S29);
    }
    else
    {
        inner_0 = 0.0;
    }
    vec4 border_0 = border_color_0(input_uv_0);
    float _S31 = max(outer_0 - inner_0, 0.0);
    float border_alpha_0 = border_0.w * _S31;
    float fill_alpha_0 = input_color_0.w * (outer_0 - border_alpha_0);
    entryPointParam_main_0 = straight_0(vec4(border_0.xyz * _S31 + input_color_0.xyz * fill_alpha_0, border_alpha_0 + fill_alpha_0) * clip_coverage_0(input_point_0));
    return;
}

