// Reference fragment shader for RKUI_MATERIAL_ROUNDED_BOX: a box with round
// corners, filled with the vertex color, and a border on top of it. The
// border color of each side starts on the line from the outer corner to the
// inner corner, as in a browser.
import shapes;

// The border color at the point p, premultiplied. Each point is in the side
// with the smallest distance to its outer edge, measured in border widths.
// The colors of two sides meet on the line from the outer corner to the
// inner corner, and blend over one screen pixel there, as in a browser.
float4 border_color(float2 p) {
    // The derivatives come before the branches of the loops.
    float2 along_x = ddx(p);
    float2 along_y = ddy(p);
    float4 rect = material.shape_rect;
    float4 widths = max(material.border_widths, 1e-6);
    float4 distances = float4(p.y - rect.y, rect.x + rect.z - p.x, rect.y + rect.w - p.y,
                              p.x - rect.x);
    float4 parts = distances / widths;
    // A side with no width gets no pixels: step() is 1 for a width of 0 or
    // less. A select() of vectors becomes a ?: of vectors in the HLSL
    // reference, which HLSL 2021, the default of dxc, does not accept.
    parts += 1e9 * step(material.border_widths, 0.0);
    // The change of each part along the local x and y.
    float2 gradients[4] = { float2(0.0, 1.0 / widths.x), float2(-1.0 / widths.y, 0.0),
                            float2(0.0, -1.0 / widths.z), float2(1.0 / widths.w, 0.0) };
    int first = 0;
    for (int index = 1; index < 4; ++index) {
        if (parts[index] < parts[first]) {
            first = index;
        }
    }
    int second = first == 0 ? 1 : 0;
    for (int index = 0; index < 4; ++index) {
        if (index != first && parts[index] < parts[second]) {
            second = index;
        }
    }
    // The parts are linear in p, so the screen derivatives of their
    // difference come from the derivatives of p. ddx() of the difference
    // itself would mix two pairs of sides at the join.
    float2 gradient = gradients[second] - gradients[first];
    float2 screen = float2(dot(gradient, along_x), dot(gradient, along_y));
    float pixels = (parts[second] - parts[first]) / max(length(screen), 1e-6);
    float near_weight = saturate(0.5 + pixels);
    float4 near = material.border_colors[first];
    float4 far = material.border_colors[second];
    return float4(near.rgb * near.a, near.a) * near_weight +
           float4(far.rgb * far.a, far.a) * (1.0 - near_weight);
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
    float4 border = border_color(input.uv);
    // The border covers the part of the pixel in the shape and not in the
    // inner shape, so a side with no width gives no border. The fill covers
    // the rest of the shape: under an opaque border it does not show at the
    // outer edge, as a browser keeps the background from bleeding there.
    float ring = max(outer - inner, 0.0);
    float border_alpha = border.a * ring;
    float fill_alpha = input.color.a * (outer - border_alpha);
    float3 color = border.rgb * ring + input.color.rgb * fill_alpha;
    float alpha = border_alpha + fill_alpha;
    return straight(float4(color, alpha) * clip_coverage(input.point));
}
