// Reference fragment shader for RKUI_MATERIAL_SOLID: the vertex color, with
// alpha that is not premultiplied.
import shapes;

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    return float4(input.color.rgb, input.color.a * clip_coverage(input.point));
}
