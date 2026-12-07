// Reference fragment shader for RKUI_MATERIAL_GRADIENT: a linear or radial
// gradient that fills the shape of the material data. The colors of the
// stops mix with premultiplied alpha, as in a browser.
#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

#include "material.glsl"

float stop_offset(int index) {
    return material.stop_offsets[index / 4][index % 4];
}

vec4 premultiplied_stop(int index) {
    vec4 color = material.stop_colors[index];
    return vec4(color.rgb * color.a, color.a);
}

// The place of p on the gradient line: 0 at the start, 1 at the end.
float gradient_place(vec2 p) {
    vec4 geometry = material.geometry;
    if (has_flag(flag_radial)) {
        vec2 radius = max(geometry.zw, vec2(1e-6));
        return length((p - geometry.xy) / radius);
    }
    vec2 line = geometry.zw - geometry.xy;
    float size = dot(line, line);
    return size > 0.0 ? dot(p - geometry.xy, line) / size : 0.0;
}

void main() {
    int count = int(material.params.z);
    float place = gradient_place(in_uv);
    vec4 color = premultiplied_stop(0);
    for (int index = 1; index < count; ++index) {
        float start = stop_offset(index - 1);
        float end = stop_offset(index);
        if (place >= end) {
            color = premultiplied_stop(index);
        } else if (place > start) {
            float part = (place - start) / max(end - start, 1e-6);
            color = mix(premultiplied_stop(index - 1), premultiplied_stop(index), part);
        }
    }
    out_color = straight(color * in_color.a * shape_coverage(in_uv));
}
