// Generated from slang/solid_vert.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;
struct main_Result_0
{
    float4 position_0 [[position]];
    float4 color_0 [[user(COLOR)]];
    float2 uv_0 [[user(TEXCOORD)]];
    float2 point_0 [[user(TEXCOORD_1)]];
};

struct vertexInput_0
{
    float2 position_1 [[attribute(0)]];
    float2 uv_1 [[attribute(1)]];
    float4 color_1 [[attribute(2)]];
};

struct Target_0
{
    float2 size_0;
};

struct Varyings_0
{
    float4 position_2;
    float4 color_2;
    float2 uv_2;
    float2 point_1;
};

[[vertex]] main_Result_0 main_0(vertexInput_0 _S1 [[stage_in]], Target_0 constant* target_0 [[buffer(0)]])
{
    thread Varyings_0 output_0;
    (&output_0)->color_2 = _S1.color_1;
    (&output_0)->uv_2 = _S1.uv_1;
    (&output_0)->point_1 = _S1.position_1;
    float2 position_3 = _S1.position_1 / target_0->size_0 * float2(2.0f)  - float2(1.0f) ;
    (&output_0)->position_2 = float4(position_3.x, - position_3.y, 0.0f, 1.0f);
    thread main_Result_0 _S2;
    (&_S2)->position_0 = output_0.position_2;
    (&_S2)->color_0 = output_0.color_2;
    (&_S2)->uv_0 = output_0.uv_2;
    (&_S2)->point_0 = output_0.point_1;
    return _S2;
}

