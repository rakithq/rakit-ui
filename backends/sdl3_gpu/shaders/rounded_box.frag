// Reference fragment shader for RKUI_MATERIAL_ROUNDED_BOX: a box with round
// corners, filled with the vertex color, and a border on top of it. The
// border color of each side starts on the line from the outer corner to the
// inner corner, as in a browser.
#version 450
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;

layout(location = 0) out vec4 out_color;

#include "material.glsl"

// The side of the border that the point p is in: 0 top, 1 right, 2 bottom,
// 3 left. It is the side with the smallest distance to its outer edge,
// measured in border widths.
int border_side(vec2 p) {
    vec4 rect = material.shape_rect;
    vec4 widths = max(material.border_widths, vec4(1e-6));
    vec4 distances = vec4(p.y - rect.y, rect.x + rect.z - p.x, rect.y + rect.w - p.y, p.x - rect.x);
    vec4 parts = distances / widths;
    // A side with no width gets no pixels.
    parts += vec4(lessThanEqual(material.border_widths, vec4(0.0))) * 1e9;
    int side = 0;
    float smallest = parts.x;
    for (int index = 1; index < 4; ++index) {
        if (parts[index] < smallest) {
            smallest = parts[index];
            side = index;
        }
    }
    return side;
}

void main() {
    vec4 rect = material.shape_rect;
    vec4 widths = material.border_widths;
    // The inner shape: the padding box, with each radius made smaller by the
    // border width on its axis.
    vec4 inner_rect = vec4(rect.x + widths.w, rect.y + widths.x, rect.z - widths.y - widths.w,
                           rect.w - widths.x - widths.z);
    vec4 shrink_top = vec4(widths.w, widths.x, widths.y, widths.x);
    vec4 shrink_bottom = vec4(widths.y, widths.z, widths.w, widths.z);
    vec4 inner_radii[2];
    inner_radii[0] = max(material.shape_radii[0] - shrink_top, vec4(0.0));
    inner_radii[1] = max(material.shape_radii[1] - shrink_bottom, vec4(0.0));

    float outer = shape_coverage(in_uv);
    float inner = 0.0;
    if (inner_rect.z > 0.0 && inner_rect.w > 0.0) {
        inner = rounded_rect_coverage(in_uv, inner_rect, inner_radii);
    }
    vec4 border = material.border_colors[border_side(in_uv)];
    float border_alpha = border.a * (1.0 - inner);
    // The border goes over the fill, with premultiplied colors.
    vec3 color = border.rgb * border_alpha + in_color.rgb * in_color.a * (1.0 - border_alpha);
    float alpha = border_alpha + in_color.a * (1.0 - border_alpha);
    out_color = straight(vec4(color, alpha) * outer);
}
