// The material data of a draw command (rkui_material_data) and the shape
// functions of the reference shaders. The renderer copies the material data of
// each command into this uniform block. material.hlsli has the same code in
// HLSL: change both together.

// SDL GPU puts the uniform buffers of a fragment shader in set 3.
layout(set = 3, binding = 0, std140) uniform Material {
    // x, y, width and height.
    vec4 shape_rect;
    // The radii of the corners: top left x and y, top right x and y, then
    // bottom right x and y, bottom left x and y.
    vec4 shape_radii[2];
    vec4 clip_rect;
    vec4 clip_radii[2];
    // Top, right, bottom and left.
    vec4 border_widths;
    // Top, right, bottom and left, from 0 to 1, not premultiplied.
    vec4 border_colors[4];
    vec4 geometry;
    vec4 slice;
    vec4 slice_widths;
    // x: the standard deviation of the blur. y: the flags. z: the number of
    // gradient stops.
    vec4 params;
    // The gradient stops, from 0 to 1, not premultiplied.
    vec4 stop_colors[8];
    vec4 stop_offsets[2];
} material;

const uint flag_inset = 1u;
const uint flag_radial = 2u;
const uint flag_repeat_x = 4u;
const uint flag_repeat_y = 8u;

bool has_flag(uint flag) {
    return (uint(material.params.y) & flag) != 0u;
}

// The radii of the corner of the rounded rectangle that is nearest to the
// point `offset` from its center.
vec2 corner_radii(vec2 offset, vec4 radii[2]) {
    if (offset.x < 0.0) {
        return offset.y < 0.0 ? radii[0].xy : radii[1].zw;
    }
    return offset.y < 0.0 ? radii[0].zw : radii[1].xy;
}

// The signed distance from p to the edge of a rounded rectangle, in px:
// below 0 inside. The distance to an elliptical corner is the first-order
// approximation f / |grad f|, which is exact at the edge.
float rounded_rect_distance(vec2 p, vec4 rect, vec4 radii[2]) {
    vec2 half_size = rect.zw * 0.5;
    vec2 offset = p - (rect.xy + half_size);
    vec2 radius = min(corner_radii(offset, radii), half_size);
    vec2 edge = abs(offset) - half_size;
    vec2 q = edge + radius;
    if (q.x > 0.0 && q.y > 0.0 && radius.x > 0.0 && radius.y > 0.0) {
        vec2 scaled = q / radius;
        float size = length(scaled);
        vec2 gradient = q / (radius * radius) / max(size, 1e-6);
        return (size - 1.0) / max(length(gradient), 1e-6);
    }
    return length(max(edge, 0.0)) + min(max(edge.x, edge.y), 0.0);
}

// The size of one screen pixel in local px.
float pixel_size(vec2 p) {
    return max(0.5 * (length(dFdx(p)) + length(dFdy(p))), 1e-6);
}

// The part of the pixel at p that is inside a rounded rectangle, from 0 to 1.
float rounded_rect_coverage(vec2 p, vec4 rect, vec4 radii[2]) {
    return clamp(0.5 - rounded_rect_distance(p, rect, radii) / pixel_size(p), 0.0, 1.0);
}

// The coverage of the shape of the material data.
float shape_coverage(vec2 p) {
    return rounded_rect_coverage(p, material.shape_rect, material.shape_radii);
}

// Changes a premultiplied color to the straight alpha that the blending of
// the color target needs.
vec4 straight(vec4 premultiplied) {
    return premultiplied.a > 0.0 ? vec4(premultiplied.rgb / premultiplied.a, premultiplied.a)
                                 : vec4(0.0);
}
