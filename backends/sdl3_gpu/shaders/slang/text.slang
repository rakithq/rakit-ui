// The coverage correction of the glyph materials.
module text;

// tests/support/draw_list_image.cpp has a C++ copy of this function for the
// image test against Chrome: change both together.
//
// Corrects the coverage a for the luminance of the text color, as Chrome
// does on Linux (Skia, contrast 0.2 and gamma 1.2): dark text on a light
// background gets a little more contrast, and light text on a dark
// background gets a little bolder.
public float correct(float a, float3 color) {
    const float gamma = 1.2;
    const float contrast = 0.2;
    float3 linear_color = pow(color, float3(gamma));
    float text = pow(dot(linear_color, float3(0.2126, 0.7152, 0.0722)), 1.0 / gamma);
    float background = 1.0 - text;
    float linear_text = pow(text, gamma);
    float linear_background = pow(background, gamma);
    float boosted = a + (1.0 - a) * contrast * linear_background * a;
    if (abs(text - background) < 1.0 / 256.0) {
        return boosted;
    }
    float wanted = pow(linear_text * boosted + (1.0 - boosted) * linear_background, 1.0 / gamma);
    return clamp((wanted - background) / (text - background), 0.0, 1.0);
}
