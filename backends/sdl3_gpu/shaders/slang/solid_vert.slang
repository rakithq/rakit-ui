// Reference vertex shader for all materials of the Rakit UI draw list.
//
// Input: the vertex of rkui_vertex, with the position in pixels from the top
// left corner. The uniform gives the size of the color target in pixels.
import shapes;

struct Vertex {
    [[vk::location(0)]] float2 position : POSITION;
    [[vk::location(1)]] float2 uv : TEXCOORD0;
    [[vk::location(2)]] float4 color : COLOR0;
};

struct Target {
    float2 size;
};

// SDL GPU puts the uniform buffers of a vertex shader in set 1.
[[vk::binding(0, 1)]]
ConstantBuffer<Target> target;

[shader("vertex")]
Varyings main(Vertex input) {
    Varyings output;
    output.color = input.color;
    output.uv = input.uv;
    output.point = input.position;
    // Pixels go down from the top. Normalized device coordinates go up from
    // the bottom, from -1 to 1.
    float2 position = input.position / target.size * 2.0 - 1.0;
    output.position = float4(position.x, -position.y, 0.0, 1.0);
    return output;
}
