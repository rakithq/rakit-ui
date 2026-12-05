// Reference vertex shader for all materials of the Rakit UI draw list.
//
// Input: the vertex of rkui_vertex, with the position in pixels from the top
// left corner. The uniform gives the size of the color target in pixels.
#version 450

layout(location = 0) in vec2 in_position;
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_color;

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;

// SDL GPU puts the uniform buffers of a vertex shader in set 1.
layout(set = 1, binding = 0) uniform Target {
    vec2 size;
} target;

void main() {
    out_color = in_color;
    out_uv = in_uv;
    // Pixels go down from the top. Normalized device coordinates go up from
    // the bottom, from -1 to 1.
    vec2 position = in_position / target.size * 2.0 - 1.0;
    gl_Position = vec4(position.x, -position.y, 0.0, 1.0);
}
