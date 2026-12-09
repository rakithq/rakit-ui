// Generated from slang/solid_vert.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#version 450
layout(row_major) uniform;
layout(row_major) buffer;
struct Target_0
{
    vec2 size_0;
};

layout(binding = 0, set = 1)
layout(std140) uniform block_Target_0
{
    vec2 size_0;
}target_0;
layout(location = 0)
out vec4 entryPointParam_main_color_0;

layout(location = 1)
out vec2 entryPointParam_main_uv_0;

layout(location = 2)
out vec2 entryPointParam_main_point_0;

layout(location = 0)
in vec2 input_position_0;

layout(location = 1)
in vec2 input_uv_0;

layout(location = 2)
in vec4 input_color_0;

struct Varyings_0
{
    vec4 position_0;
    vec4 color_0;
    vec2 uv_0;
    vec2 point_0;
};

void main()
{
    Varyings_0 output_0;
    output_0.color_0 = input_color_0;
    output_0.uv_0 = input_uv_0;
    output_0.point_0 = input_position_0;
    vec2 position_1 = input_position_0 / target_0.size_0 * 2.0 - 1.0;
    output_0.position_0 = vec4(position_1.x, - position_1.y, 0.0, 1.0);
    Varyings_0 _S1 = output_0;
    gl_Position = output_0.position_0;
    entryPointParam_main_color_0 = _S1.color_0;
    entryPointParam_main_uv_0 = _S1.uv_0;
    entryPointParam_main_point_0 = _S1.point_0;
    return;
}

