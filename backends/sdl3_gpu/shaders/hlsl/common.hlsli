// The output of the vertex shader of all materials, which is the input of
// each fragment shader.
struct Varyings {
    float4 position : SV_Position;
    [[vk::location(0)]] float4 color : TEXCOORD0;
    [[vk::location(1)]] float2 uv : TEXCOORD1;
};
