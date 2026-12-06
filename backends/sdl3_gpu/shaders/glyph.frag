// Reference fragment shader for RKUI_MATERIAL_GLYPH: a glyph from an atlas of
// signed distance fields. The red channel d is 0.5 at the edge of the glyph
// and higher inside. w is how much d changes over one pixel of the screen, so
// the edge is about one pixel soft at each size.
#version 450

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

// SDL GPU puts the samplers of a fragment shader in set 2.
layout(set = 2, binding = 0) uniform sampler2D atlas;

void main() {
    float d = texture(atlas, in_uv).r;
    float w = fwidth(d);
    float coverage = smoothstep(0.5 - w, 0.5 + w, d);
    out_color = vec4(in_color.rgb, in_color.a * coverage);
}
