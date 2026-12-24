#version 330 core
// The vertex shader of all materials for OpenGL. It is written by hand: only
// OpenGL needs the direction of the y axis. The fragment shaders in this
// folder are generated from the Slang sources of the SDL3 GPU backend.

// The width and the height of the target in pixels, and the direction of the
// y axis: 1 when the top row of the picture is the highest row of the
// framebuffer, as on the screen, and -1 when it is the lowest row, as in a
// texture that another draw reads.
uniform vec3 target;

// The vertex of rkui_vertex, with the position in pixels from the top left
// corner.
layout(location = 0) in vec2 vertex_position;
layout(location = 1) in vec2 vertex_uv;
layout(location = 2) in vec4 vertex_color;

out vec4 varying_color;
out vec2 varying_uv;
// The position in draw list px, for the clip.
out vec2 varying_point;

void main() {
    varying_color = vertex_color;
    varying_uv = vertex_uv;
    varying_point = vertex_position;
    vec2 position = vertex_position / target.xy * 2.0 - 1.0;
    gl_Position = vec4(position.x, -position.y * target.z, 0.0, 1.0);
}
