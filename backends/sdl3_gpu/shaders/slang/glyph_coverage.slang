// Reference fragment shader for RKUI_MATERIAL_GLYPH_COVERAGE: a glyph of
// small text from an atlas of coverage images at the size of device pixels.
// The red channel is the part of the pixel inside the glyph.
import shapes;
import text;

// SDL GPU puts the samplers of a fragment shader in set 2.
[[vk::binding(0, 2)]]
Sampler2D atlas;

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float coverage = atlas.Sample(input.uv).r;
    return float4(input.color.rgb, input.color.a * correct(coverage, input.color.rgb) *
                                       clip_coverage(input.point));
}
