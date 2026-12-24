// Generated from slang/shadow.slang by scripts/generate-reference-shaders.sh.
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

vec2 erf_approximation_0(vec2 x_2)
{
    vec2 _S2 = vec2((ivec2(sign((x_2)))));
    vec2 a_0 = abs(x_2);
    vec2 t_0 = 1.0 + (0.27839300036430359 + (0.23038899898529053 + (0.00097200000891461968 + 0.07810799777507782 * a_0) * a_0) * a_0) * a_0;
    vec2 t_1 = t_0 * t_0;
    return _S2 - _S2 / (t_1 * t_1);
}

float blurred_row_0(float x_3, float row_0, float sigma_0, vec2 radius_0, vec2 half_size_0)
{
    float _S3 = radius_0.y;
    float _S4 = max(abs(row_0) - (half_size_0.y - _S3), 0.0);
    float ratio_0;
    if(_S3 > 0.0)
    {
        ratio_0 = min(_S4 / _S3, 1.0);
    }
    else
    {
        ratio_0 = 0.0;
    }
    float _S5 = radius_0.x;
    float half_width_0 = half_size_0.x - _S5 + _S5 * sqrt(max(1.0 - ratio_0 * ratio_0, 0.0));
    vec2 ends_0 = 0.5 + 0.5 * erf_approximation_0((x_3 + vec2(- half_width_0, half_width_0)) * (sqrt(0.5) / sigma_0));
    return ends_0.y - ends_0.x;
}

float blurred_coverage_0(vec2 p_0, float sigma_1)
{
    vec2 half_size_1 = material_0.shape_rect_0.zw * 0.5;
    vec2 offset_1 = p_0 - (material_0.shape_rect_0.xy + half_size_1);
    vec2 _S6 = min(corner_radii_0(offset_1, material_0.shape_radii_0[0], material_0.shape_radii_0[1]), half_size_1);
    float _S7 = offset_1.y;
    float _S8 = 3.0 * sigma_1;
    float _S9 = half_size_1.y;
    float _S10 = - _S9;
    float low_0 = clamp(_S7 - _S8, _S10, _S9);
    float _S11 = (clamp(_S7 + _S8, _S10, _S9) - low_0) / 8.0;
    int index_0 = 0;
    float value_0 = 0.0;
    for(;;)
    {
        if(index_0 < 8)
        {
        }
        else
        {
            break;
        }
        float row_1 = low_0 + (float(index_0) + 0.5) * _S11;
        float distance_0 = _S7 - row_1;
        float value_1 = value_0 + blurred_row_0(offset_1.x, row_1, sigma_1, _S6, half_size_1) * (exp(- (distance_0 * distance_0) / (2.0 * sigma_1 * sigma_1)) / (sqrt(6.2831854820251465) * sigma_1)) * _S11;
        index_0 = index_0 + 1;
        value_0 = value_1;
    }
    bool _S12;
    if((half_size_1.x) <= 0.0)
    {
        _S12 = true;
    }
    else
    {
        _S12 = _S9 <= 0.0;
    }
    if(_S12)
    {
        value_0 = 0.0;
    }
    else
    {
        value_0 = saturate_0(value_0);
    }
    return value_0;
}

float pixel_size_0(vec2 p_1)
{
    return max(0.5 * (length(dFdx(p_1)) + length(dFdy(p_1))), 9.99999997475242708e-07);
}

float rounded_rect_distance_0(vec2 p_2, vec4 rect_1, vec4 radii_top_1, vec4 radii_bottom_1)
{
    vec2 half_size_2 = rect_1.zw * 0.5;
    vec2 offset_2 = p_2 - (rect_1.xy + half_size_2);
    vec2 _S13 = min(corner_radii_0(offset_2, radii_top_1, radii_bottom_1), half_size_2);
    vec2 edge_0 = abs(offset_2) - half_size_2;
    vec2 q_0 = edge_0 + _S13;
    bool _S14;
    if((q_0.x) > 0.0)
    {
        _S14 = (q_0.y) > 0.0;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        _S14 = (_S13.x) > 0.0;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        _S14 = (_S13.y) > 0.0;
    }
    else
    {
        _S14 = false;
    }
    if(_S14)
    {
        float size_0 = length(q_0 / _S13);
        return (size_0 - 1.0) / max(length(q_0 / (_S13 * _S13) / max(size_0, 9.99999997475242708e-07)), 9.99999997475242708e-07);
    }
    return length(max(edge_0, vec2(0.0))) + min(max(edge_0.x, edge_0.y), 0.0);
}

float rounded_rect_coverage_0(vec2 p_3, vec4 rect_2, vec4 radii_top_2, vec4 radii_bottom_2)
{
    float size_1 = pixel_size_0(p_3);
    float _S15 = p_3.x;
    float _S16 = p_3.y;
    vec2 _S17 = max(vec2(length(vec2(dFdx(_S15), dFdy(_S15))), length(vec2(dFdx(_S16), dFdy(_S16)))), vec2(9.99999997475242708e-07));
    vec2 half_size_3 = rect_2.zw * 0.5;
    vec2 offset_3 = p_3 - (rect_2.xy + half_size_3);
    vec2 _S18 = min(corner_radii_0(offset_3, radii_top_2, radii_bottom_2), half_size_3);
    bool _S19;
    if((_S18.x) <= 0.0)
    {
        _S19 = true;
    }
    else
    {
        _S19 = (_S18.y) <= 0.0;
    }
    if(_S19)
    {
        vec2 inside_0 = saturate_1(0.5 - (abs(offset_3) - half_size_3) / _S17);
        return inside_0.x * inside_0.y;
    }
    return saturate_0(0.5 - rounded_rect_distance_0(p_3, rect_2, radii_top_2, radii_bottom_2) / size_1);
}

float shape_coverage_0(vec2 p_4)
{
    return rounded_rect_coverage_0(p_4, material_0.shape_rect_0, material_0.shape_radii_0[0], material_0.shape_radii_0[1]);
}

bool has_flag_0(uint flag_0)
{
    return (uint(material_0.params_0.y) & flag_0) != 0U;
}

float clip_coverage_0(vec2 point_0)
{
    if((clip_0.offset_kind_0.z) < 0.5)
    {
        return 1.0;
    }
    float _S20 = point_0.x;
    float _S21 = point_0.y;
    return rounded_rect_coverage_0(vec2(clip_0.matrix_0.x * _S20 + clip_0.matrix_0.z * _S21 + clip_0.offset_kind_0.x, clip_0.matrix_0.y * _S20 + clip_0.matrix_0.w * _S21 + clip_0.offset_kind_0.y), clip_0.rect_0, clip_0.radii_0[0], clip_0.radii_0[1]);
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
    float sigma_2 = material_0.params_0.x;
    float shape_0;
    if(sigma_2 > 0.0)
    {
        shape_0 = blurred_coverage_0(input_uv_0, sigma_2);
    }
    else
    {
        shape_0 = shape_coverage_0(input_uv_0);
    }
    float clip_1 = rounded_rect_coverage_0(input_uv_0, material_0.clip_rect_0, material_0.clip_radii_0[0], material_0.clip_radii_0[1]);
    float coverage_0;
    if(has_flag_0(1U))
    {
        coverage_0 = clip_1 * (1.0 - shape_0);
    }
    else
    {
        coverage_0 = shape_0 * (1.0 - clip_1);
    }
    entryPointParam_main_0 = vec4(input_color_0.xyz, input_color_0.w * coverage_0 * clip_coverage_0(input_point_0));
    return;
}

