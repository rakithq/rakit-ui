// The material data of a draw command (rkui_material_data), the input of the
// fragment shaders, and the shape functions of the reference shaders.
module shapes;

// The output of the vertex shader of all materials.
public struct Varyings {
    public float4 position : SV_Position;
    [[vk::location(0)]] public float4 color : COLOR0;
    [[vk::location(1)]] public float2 uv : TEXCOORD0;
    // The position in draw list px, for the clip.
    [[vk::location(2)]] public float2 point : TEXCOORD1;
};

// The renderer copies the material data of each command into this block.
public struct Material {
    // x, y, width and height.
    public float4 shape_rect;
    // The radii of the corners: top left x and y, top right x and y, then
    // bottom right x and y, bottom left x and y.
    public float4 shape_radii[2];
    public float4 clip_rect;
    public float4 clip_radii[2];
    // Top, right, bottom and left.
    public float4 border_widths;
    // Top, right, bottom and left, from 0 to 1, not premultiplied.
    public float4 border_colors[4];
    public float4 geometry;
    public float4 slice;
    public float4 slice_widths;
    // x: the standard deviation of the blur. y: the flags. z: the number of
    // gradient stops.
    public float4 params;
    // The gradient stops, from 0 to 1, not premultiplied.
    public float4 stop_colors[8];
    public float4 stop_offsets[2];
};

// SDL GPU puts the uniform buffers of a fragment shader in set 3.
[[vk::binding(0, 3)]]
public ConstantBuffer<Material> material;

// The clip of the command (rkui_command_clip).
public struct Clip {
    public float4 rect;
    public float4 radii[2];
    // The matrix from draw list px to the space of the clip: a, b, c and d.
    public float4 matrix;
    // e and f of the matrix, and the kind: 0 for no clip.
    public float4 offset_kind;
};

[[vk::binding(1, 3)]]
public ConstantBuffer<Clip> clip;

public static const uint flag_inset = 1u;
public static const uint flag_radial = 2u;
public static const uint flag_repeat_x = 4u;
public static const uint flag_repeat_y = 8u;

public bool has_flag(uint flag) {
    return (uint(material.params.y) & flag) != 0u;
}

// The radii of the corner of the rounded rectangle that is nearest to the
// point `offset` from its center.
public float2 corner_radii(float2 offset, float4 radii_top, float4 radii_bottom) {
    if (offset.x < 0.0) {
        return offset.y < 0.0 ? radii_top.xy : radii_bottom.zw;
    }
    return offset.y < 0.0 ? radii_top.zw : radii_bottom.xy;
}

// The signed distance from p to the edge of a rounded rectangle, in px:
// below 0 inside. The distance to an elliptical corner is the first-order
// approximation f / |grad f|, which is exact at the edge.
public float rounded_rect_distance(float2 p, float4 rect, float4 radii_top, float4 radii_bottom) {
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
public float pixel_size(float2 p) {
    return max(0.5 * (length(ddx(p)) + length(ddy(p))), 1e-6);
}

// The part of the pixel at p that is inside a rounded rectangle, from 0 to 1.
// Near a square corner, it is the part inside each of the two edges
// multiplied, as the area of a pixel at a corner is: the distance to the
// corner would give that pixel too much coverage.
public float rounded_rect_coverage(float2 p, float4 rect, float4 radii_top, float4 radii_bottom) {
    // The derivatives come before the branch: the pixels of a 2 x 2 block
    // can take different branches.
    float size = pixel_size(p);
    // The size of one screen pixel across each axis of the local space.
    float2 axis_size = max(float2(length(float2(ddx(p.x), ddy(p.x))),
                                  length(float2(ddx(p.y), ddy(p.y)))),
                           1e-6);
    float2 half_size = rect.zw * 0.5;
    float2 offset = p - (rect.xy + half_size);
    float2 radius = min(corner_radii(offset, radii_top, radii_bottom), half_size);
    if (radius.x <= 0.0 || radius.y <= 0.0) {
        float2 inside = saturate(0.5 - (abs(offset) - half_size) / axis_size);
        return inside.x * inside.y;
    }
    return saturate(0.5 - rounded_rect_distance(p, rect, radii_top, radii_bottom) / size);
}

// The coverage of the shape of the material data.
public float shape_coverage(float2 p) {
    return rounded_rect_coverage(p, material.shape_rect, material.shape_radii[0],
                                 material.shape_radii[1]);
}

// The part of the pixel at the draw list position `point` that is inside
// the clip of the command, from 0 to 1.
public float clip_coverage(float2 point) {
    if (clip.offset_kind.z < 0.5) {
        return 1.0;
    }
    float2 p = float2(clip.matrix.x * point.x + clip.matrix.z * point.y + clip.offset_kind.x,
                      clip.matrix.y * point.x + clip.matrix.w * point.y + clip.offset_kind.y);
    return rounded_rect_coverage(p, clip.rect, clip.radii[0], clip.radii[1]);
}

// Changes a premultiplied color to the straight alpha that the blending of
// the color target needs.
public float4 straight(float4 premultiplied) {
    return premultiplied.a > 0.0 ? float4(premultiplied.rgb / premultiplied.a, premultiplied.a)
                                 : float4(0.0, 0.0, 0.0, 0.0);
}
