// The material data of a draw command (rkui_material_data) and the shape
// functions of the reference shaders, in HLSL. ../material.glsl has the same
// code in GLSL: change both together.

#include "common.hlsli"

// SDL GPU puts the uniform buffers of a fragment shader in space 3.
cbuffer Material : register(b0, space3) {
    // x, y, width and height.
    float4 shape_rect;
    // The radii of the corners: top left x and y, top right x and y, then
    // bottom right x and y, bottom left x and y.
    float4 shape_radii[2];
    float4 clip_rect;
    float4 clip_radii[2];
    // Top, right, bottom and left.
    float4 border_widths;
    // Top, right, bottom and left, from 0 to 1, not premultiplied.
    float4 border_colors[4];
    float4 geometry;
    float4 slice;
    float4 slice_widths;
    // x: the standard deviation of the blur. y: the flags. z: the number of
    // gradient stops.
    float4 params;
    // The gradient stops, from 0 to 1, not premultiplied.
    float4 stop_colors[8];
    float4 stop_offsets[2];
};

static const uint flag_inset = 1u;
static const uint flag_radial = 2u;
static const uint flag_repeat_x = 4u;
static const uint flag_repeat_y = 8u;

bool has_flag(uint flag) {
    return (uint(params.y) & flag) != 0u;
}

// The radii of the corner of the rounded rectangle that is nearest to the
// point `offset` from its center.
float2 corner_radii(float2 offset, float4 radii_top, float4 radii_bottom) {
    if (offset.x < 0.0) {
        return offset.y < 0.0 ? radii_top.xy : radii_bottom.zw;
    }
    return offset.y < 0.0 ? radii_top.zw : radii_bottom.xy;
}

// The signed distance from p to the edge of a rounded rectangle, in px:
// below 0 inside. The distance to an elliptical corner is the first-order
// approximation f / |grad f|, which is exact at the edge.
float rounded_rect_distance(float2 p, float4 rect, float4 radii_top, float4 radii_bottom) {
    float2 half_size = rect.zw * 0.5;
    float2 offset = p - (rect.xy + half_size);
    float2 radius = min(corner_radii(offset, radii_top, radii_bottom), half_size);
    float2 edge = abs(offset) - half_size;
    float2 q = edge + radius;
    if (q.x > 0.0 && q.y > 0.0 && radius.x > 0.0 && radius.y > 0.0) {
        float2 scaled = q / radius;
        float size = length(scaled);
        float2 gradient = q / (radius * radius) / max(size, 1e-6);
        return (size - 1.0) / max(length(gradient), 1e-6);
    }
    return length(max(edge, 0.0)) + min(max(edge.x, edge.y), 0.0);
}

// The size of one screen pixel in local px.
float pixel_size(float2 p) {
    return max(0.5 * (length(ddx(p)) + length(ddy(p))), 1e-6);
}

// The part of the pixel at p that is inside a rounded rectangle, from 0 to 1.
float rounded_rect_coverage(float2 p, float4 rect, float4 radii_top, float4 radii_bottom) {
    return saturate(0.5 - rounded_rect_distance(p, rect, radii_top, radii_bottom) / pixel_size(p));
}

// The coverage of the shape of the material data.
float shape_coverage(float2 p) {
    return rounded_rect_coverage(p, shape_rect, shape_radii[0], shape_radii[1]);
}

// Changes a premultiplied color to the straight alpha that the blending of
// the color target needs.
float4 straight(float4 premultiplied) {
    return premultiplied.a > 0.0 ? float4(premultiplied.rgb / premultiplied.a, premultiplied.a)
                                 : float4(0.0, 0.0, 0.0, 0.0);
}
