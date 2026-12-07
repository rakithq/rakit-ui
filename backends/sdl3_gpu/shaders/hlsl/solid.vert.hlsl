// Reference vertex shader for all materials of the Rakit UI draw list, in
// HLSL. ../solid.vert has the same code in GLSL.
//
// Input: the vertex of rkui_vertex, with the position in pixels from the top
// left corner. The uniform gives the size of the color target in pixels.
#include "common.hlsli"

struct Vertex {
    [[vk::location(0)]] float2 position : TEXCOORD0;
    [[vk::location(1)]] float2 uv : TEXCOORD1;
    [[vk::location(2)]] float4 color : TEXCOORD2;
};

// SDL GPU puts the uniform buffers of a vertex shader in space 1.
cbuffer Target : register(b0, space1) {
    float2 target_size;
};

Varyings main(Vertex input) {
    Varyings output;
    output.color = input.color;
    output.uv = input.uv;
    // Pixels go down from the top. Normalized device coordinates go up from
    // the bottom, from -1 to 1.
    float2 position = input.position / target_size * 2.0 - 1.0;
    output.position = float4(position.x, -position.y, 0.0, 1.0);
    return output;
}
