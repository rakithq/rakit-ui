// Generated from slang/solid_vert.slang by scripts/generate-reference-shaders.sh.
// Do not change this file: change the Slang source and run the script.
#pragma pack_matrix(column_major)
#ifdef SLANG_HLSL_ENABLE_NVAPI
#include "nvHLSLExtns.h"
#endif

#ifndef __DXC_VERSION_MAJOR
// warning X3557: loop doesn't seem to do anything, forcing loop to unroll
#pragma warning(disable : 3557)
#endif

struct Target_0
{
    float2 size_0;
};

cbuffer target_0 : register(b0)
{
    Target_0 target_0;
}
struct Varyings_0
{
    float4 position_0 : SV_Position;
    float4 color_0 : COLOR0;
    float2 uv_0 : TEXCOORD0;
    float2 point_0 : TEXCOORD1;
};

struct Vertex_0
{
    float2 position_1 : POSITION;
    float2 uv_1 : TEXCOORD0;
    float4 color_1 : COLOR0;
};

Varyings_0 main(Vertex_0 input_0)
{
    Varyings_0 output_0;
    output_0.color_0 = input_0.color_1;
    output_0.uv_0 = input_0.uv_1;
    output_0.point_0 = input_0.position_1;
    float2 position_2 = input_0.position_1 / target_0.size_0 * 2.0f - 1.0f;
    output_0.position_0 = float4(position_2.x, - position_2.y, 0.0f, 1.0f);
    return output_0;
}

