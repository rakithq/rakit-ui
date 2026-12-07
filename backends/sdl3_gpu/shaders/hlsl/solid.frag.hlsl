// Reference fragment shader for RKUI_MATERIAL_SOLID, in HLSL: the vertex
// color, with alpha that is not premultiplied.
#include "common.hlsli"

float4 main(Varyings input) : SV_Target0 {
    return input.color;
}
