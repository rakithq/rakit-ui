// Reference fragment shader for RKUI_MATERIAL_GRADIENT, in HLSL: a linear or
// radial gradient that fills the shape of the material data.
// ../gradient.frag has the same code in GLSL.
#include "material.hlsli"

float stop_offset(int index) {
    return stop_offsets[index / 4][index % 4];
}

float4 premultiplied_stop(int index) {
    float4 color = stop_colors[index];
    return float4(color.rgb * color.a, color.a);
}

// The place of p on the gradient line: 0 at the start, 1 at the end.
float gradient_place(float2 p) {
    if (has_flag(flag_radial)) {
        float2 radius = max(geometry.zw, 1e-6);
        return length((p - geometry.xy) / radius);
    }
    float2 line_direction = geometry.zw - geometry.xy;
    float size = dot(line_direction, line_direction);
    return size > 0.0 ? dot(p - geometry.xy, line_direction) / size : 0.0;
}

float4 main(Varyings input) : SV_Target0 {
    int count = int(params.z);
    float place = gradient_place(input.uv);
    float4 color = premultiplied_stop(0);
    for (int index = 1; index < count; ++index) {
        float start = stop_offset(index - 1);
        float end = stop_offset(index);
        if (place >= end) {
            color = premultiplied_stop(index);
        } else if (place > start) {
            float part = (place - start) / max(end - start, 1e-6);
            color = lerp(premultiplied_stop(index - 1), premultiplied_stop(index), part);
        }
    }
    return straight(color * input.color.a * shape_coverage(input.uv));
}
