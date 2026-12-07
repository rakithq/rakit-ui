// Generated from slang/glyph.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#version 450
layout(row_major) uniform;
layout(row_major) buffer;
layout(binding = 0, set = 2)
uniform sampler2D atlas_0;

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

layout(location = 0)
out vec4 entryPointParam_main_0;

layout(location = 0)
in vec4 input_color_0;

layout(location = 1)
in vec2 input_uv_0;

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
    entryPointParam_main_0 = vec4(input_color_0.xyz, input_color_0.w * correct_0(coverage_0, input_color_0.xyz));
    return;
}

