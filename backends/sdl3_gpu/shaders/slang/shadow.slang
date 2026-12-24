// Reference fragment shader for RKUI_MATERIAL_SHADOW: the shape of the
// material data, blurred with a Gaussian blur of standard deviation `blur`.
// An outer shadow shows outside the clip (the border box); an inset shadow
// shows inside the clip (the padding box) and outside the shape.
import shapes;

static const float pi = 3.14159265;

// An approximation of the error function with a maximum error of 5e-4
// (Abramowitz and Stegun, 7.1.27).
float2 erf_approximation(float2 x) {
    float2 sign_of_x = sign(x);
    float2 a = abs(x);
    float2 t = 1.0 + (0.278393 + (0.230389 + (0.000972 + 0.078108 * a) * a) * a) * a;
    t *= t;
    return sign_of_x - sign_of_x / (t * t);
}

// The blurred coverage of one row of the shape: the integral over x of the
// Gaussian times the row.
float blurred_row(float x, float row, float sigma, float2 radius, float2 half_size) {
    // The half width of the row: smaller at the corners, on the ellipse.
    float into_corner = max(abs(row) - (half_size.y - radius.y), 0.0);
    float ratio = radius.y > 0.0 ? min(into_corner / radius.y, 1.0) : 0.0;
    float half_width = half_size.x - radius.x + radius.x * sqrt(max(1.0 - ratio * ratio, 0.0));
    float2 ends = 0.5 + 0.5 * erf_approximation((x + float2(-half_width, half_width)) *
                                                (sqrt(0.5) / sigma));
    return ends.y - ends.x;
}

// The coverage of the shape blurred with the Gaussian blur `sigma`. It
// integrates exactly over x and takes samples over y.
float blurred_coverage(float2 p, float sigma) {
    float4 rect = material.shape_rect;
    float2 half_size = rect.zw * 0.5;
    float2 offset = p - (rect.xy + half_size);
    float2 radius =
        min(corner_radii(offset, material.shape_radii[0], material.shape_radii[1]), half_size);
    // The rows within 3 sigma of the point give almost all of the value.
    float low = clamp(offset.y - 3.0 * sigma, -half_size.y, half_size.y);
    float high = clamp(offset.y + 3.0 * sigma, -half_size.y, half_size.y);
    const int samples = 8;
    float step_size = (high - low) / float(samples);
    float value = 0.0;
    for (int index = 0; index < samples; ++index) {
        float row = low + (float(index) + 0.5) * step_size;
        float distance = offset.y - row;
        float weight =
            exp(-(distance * distance) / (2.0 * sigma * sigma)) / (sqrt(2.0 * pi) * sigma);
        value += blurred_row(offset.x, row, sigma, radius, half_size) * weight * step_size;
    }
    // An empty shape has no shadow. The check is here and not before the loop,
    // because an OpenGL driver of Intel for Windows gives wrong values after an
    // early return.
    return half_size.x <= 0.0 || half_size.y <= 0.0 ? 0.0 : saturate(value);
}

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float sigma = material.params.x;
    float shape = sigma > 0.0 ? blurred_coverage(input.uv, sigma) : shape_coverage(input.uv);
    float clip = rounded_rect_coverage(input.uv, material.clip_rect, material.clip_radii[0],
                                       material.clip_radii[1]);
    float coverage = has_flag(flag_inset) ? clip * (1.0 - shape) : shape * (1.0 - clip);
    return float4(input.color.rgb, input.color.a * coverage * clip_coverage(input.point));
}
