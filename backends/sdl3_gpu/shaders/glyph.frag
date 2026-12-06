// Reference fragment shader for RKUI_MATERIAL_GLYPH: a glyph from an atlas of
// signed distance fields. The red channel d is 0.5 at the edge of the glyph
// and higher inside. w is how much d changes over one pixel of the screen, so
// the edge is one pixel wide at each size.
#version 450

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

// SDL GPU puts the samplers of a fragment shader in set 2.
layout(set = 2, binding = 0) uniform sampler2D atlas;

// tests/support/draw_list_image.cpp has a C++ copy of this shader for the
// image test against Chrome: change both together.
//
// Corrects the coverage a for the luminance of the text color, as Chrome
// does on Linux (Skia, contrast 0.2 and gamma 1.2): dark text on a light
// background gets a little more contrast, and light text on a dark
// background gets a little bolder. glyph_coverage.frag has the same function.
float correct(float a, vec3 color) {
    const float gamma = 1.2;
    const float contrast = 0.2;
    vec3 linear_color = pow(color, vec3(gamma));
    float text = pow(dot(linear_color, vec3(0.2126, 0.7152, 0.0722)), 1.0 / gamma);
    float background = 1.0 - text;
    float linear_text = pow(text, gamma);
    float linear_background = pow(background, gamma);
    float boosted = a + (1.0 - a) * contrast * linear_background * a;
    if (abs(text - background) < 1.0 / 256.0) {
        return boosted;
    }
    float wanted = pow(linear_text * boosted + (1.0 - boosted) * linear_background, 1.0 / gamma);
    return clamp((wanted - background) / (text - background), 0.0, 1.0);
}

void main() {
    float d = texture(atlas, in_uv).r;
    float w = fwidth(d);
    float coverage = w > 0.0 ? clamp((d - 0.5) / w + 0.5, 0.0, 1.0) : step(0.5, d);
    out_color = vec4(in_color.rgb, in_color.a * correct(coverage, in_color.rgb));
}
