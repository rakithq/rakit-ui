// Reference fragment shader for RKUI_MATERIAL_ROUNDED_BOX: a box with round
// corners, filled with the vertex color, and a border on top of it. The
// border color of each side starts on the line from the outer corner to the
// inner corner, as in a browser.
import shapes;

// The side of the border that the point p is in: 0 top, 1 right, 2 bottom,
// 3 left. It is the side with the smallest distance to its outer edge,
// measured in border widths.
int border_side(float2 p) {
    float4 rect = material.shape_rect;
    float4 widths = max(material.border_widths, 1e-6);
    float4 distances = float4(p.y - rect.y, rect.x + rect.z - p.x, rect.y + rect.w - p.y,
                              p.x - rect.x);
    float4 parts = distances / widths;
    // A side with no width gets no pixels.
    parts += select(material.border_widths <= 0.0, float4(1e9), float4(0.0));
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

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float4 rect = material.shape_rect;
    float4 widths = material.border_widths;
    // The inner shape: the padding box, with each radius made smaller by the
    // border width on its axis.
    float4 inner_rect = float4(rect.x + widths.w, rect.y + widths.x, rect.z - widths.y - widths.w,
                               rect.w - widths.x - widths.z);
    float4 inner_top =
        max(material.shape_radii[0] - float4(widths.w, widths.x, widths.y, widths.x), 0.0);
    float4 inner_bottom =
        max(material.shape_radii[1] - float4(widths.y, widths.z, widths.w, widths.z), 0.0);

    float outer = shape_coverage(input.uv);
    float inner = 0.0;
    if (inner_rect.z > 0.0 && inner_rect.w > 0.0) {
        inner = rounded_rect_coverage(input.uv, inner_rect, inner_top, inner_bottom);
    }
    float4 border = material.border_colors[border_side(input.uv)];
    // The border covers the part of the pixel in the shape and not in the
    // inner shape, so a side with no width gives no border. The fill covers
    // the rest of the shape: under an opaque border it does not show at the
    // outer edge, as a browser keeps the background from bleeding there.
    float border_alpha = border.a * max(outer - inner, 0.0);
    float fill_alpha = input.color.a * (outer - border_alpha);
    float3 color = border.rgb * border_alpha + input.color.rgb * fill_alpha;
    float alpha = border_alpha + fill_alpha;
    return straight(float4(color, alpha) * clip_coverage(input.point));
}
