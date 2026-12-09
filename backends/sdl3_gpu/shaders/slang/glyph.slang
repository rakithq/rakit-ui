// Reference fragment shader for RKUI_MATERIAL_GLYPH: a glyph from an atlas of
// signed distance fields. The red channel d is 0.5 at the edge of the glyph
// and higher inside. w is how much d changes over one pixel of the screen, so
// the edge is one pixel wide at each size.
import shapes;
import text;

// SDL GPU puts the samplers of a fragment shader in set 2.
[[vk::binding(0, 2)]]
Sampler2D atlas;

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float d = atlas.Sample(input.uv).r;
    float w = fwidth(d);
    float coverage = w > 0.0 ? clamp((d - 0.5) / w + 0.5, 0.0, 1.0) : step(0.5, d);
    return float4(input.color.rgb, input.color.a * correct(coverage, input.color.rgb) *
                                       clip_coverage(input.point));
}
