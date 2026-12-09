// Reference fragment shader for RKUI_MATERIAL_NINE_SLICE: an image in nine
// parts that fills the shape of the material data. The corners keep their
// size, the sides stretch on one axis, and the center stretches on both.
import shapes;

// SDL GPU puts the samplers of a fragment shader in set 2.
[[vk::binding(0, 2)]]
Sampler2D image;

// Changes a place on one axis of the box (from `low` to `high`) to a texture
// coordinate. `start` and `end` are the sizes of the two sides on the screen;
// `start_texture` and `end_texture` are the insets in texture coordinates.
float slice_axis(float place, float low, float high, float start, float end, float start_texture,
                 float end_texture) {
    float size = high - low;
    // When the sides do not fit, they get smaller by the same factor.
    float factor = start + end > size ? size / max(start + end, 1e-6) : 1.0;
    start *= factor;
    end *= factor;
    float local = place - low;
    if (local < start) {
        return local / max(start, 1e-6) * start_texture;
    }
    if (local > size - end) {
        return 1.0 - (size - local) / max(end, 1e-6) * end_texture;
    }
    float middle = max(size - start - end, 1e-6);
    return start_texture + (local - start) / middle * (1.0 - start_texture - end_texture);
}

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float4 rect = material.shape_rect;
    float4 slice = material.slice;
    float4 widths = material.slice_widths;
    float2 coordinates = float2(
        slice_axis(input.uv.x, rect.x, rect.x + rect.z, widths.w, widths.y, slice.w, slice.y),
        slice_axis(input.uv.y, rect.y, rect.y + rect.w, widths.x, widths.z, slice.x, slice.z));
    float4 texel = image.Sample(coordinates);
    return straight(texel * float4(input.color.rgb * input.color.a, input.color.a) *
                    shape_coverage(input.uv) * clip_coverage(input.point));
}
