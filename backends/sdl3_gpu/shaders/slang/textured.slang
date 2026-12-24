// Reference fragment shader for RKUI_MATERIAL_TEXTURED: an image that fills
// the shape of the material data. The geometry is the rectangle of one copy
// of the image, and the copies repeat on the axes of the repeat flags.
import shapes;

// SDL GPU puts the samplers of a fragment shader in set 2. The renderer gives
// a sampler with repeat on both axes.
[[vk::binding(0, 2)]]
Sampler2D image;

// The size of the image in texels.
float2 image_size() {
    __target_switch {
    case hlsl: {
        // HLSL has a texture and a sampler in place of a Sampler2D. The pinned
        // slangc gives both to GetDimensions, which takes no sampler, so the
        // call uses only the texture. The GLSL target does not know
        // __getTexture().
        uint width;
        uint height;
        image.__getTexture().GetDimensions(width, height);
        return float2(width, height);
    }
    default: {
        // The numbers are int, because the GLSL of OpenGL 3.3 does not change
        // the int of textureSize() to uint.
        int width;
        int height;
        image.GetDimensions(width, height);
        return float2(width, height);
    }
    }
}

// The coverage of the copies on one axis: on an axis with no repeat, only the
// part from 0 to 1 has the image, with a soft edge of one pixel.
float axis_coverage(float place, float pixels_per_unit) {
    float inside = min(place, 1.0 - place) * pixels_per_unit;
    return saturate(inside + 0.5);
}

[shader("fragment")]
float4 main(Varyings input) : SV_Target0 {
    float4 geometry = material.geometry;
    float2 size = max(geometry.zw, 1e-6);
    float2 place = (input.uv - geometry.xy) / size;
    float2 pixels = size / pixel_size(input.uv);
    float coverage = shape_coverage(input.uv);
    float2 coordinates = place;
    // With no repeat, the sample stays half a texel inside the image, so that
    // linear filtering does not take the other side of the image.
    float2 half_texel = 0.5 / image_size();
    if (!has_flag(flag_repeat_x)) {
        coverage *= axis_coverage(place.x, pixels.x);
        coordinates.x = clamp(place.x, half_texel.x, 1.0 - half_texel.x);
    }
    if (!has_flag(flag_repeat_y)) {
        coverage *= axis_coverage(place.y, pixels.y);
        coordinates.y = clamp(place.y, half_texel.y, 1.0 - half_texel.y);
    }
    // SampleGrad with the derivatives of the place keeps the derivatives
    // smooth where a repeat starts again.
    float4 texel = image.SampleGrad(coordinates, ddx(place), ddy(place));
    return straight(texel * float4(input.color.rgb * input.color.a, input.color.a) * coverage *
                    clip_coverage(input.point));
}
