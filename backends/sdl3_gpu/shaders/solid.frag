// Reference fragment shader for RKUI_MATERIAL_SOLID: the vertex color, with
// alpha that is not premultiplied.
#version 450

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = in_color;
}
