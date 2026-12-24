/* The uniform blocks of the reference shaders. See uniforms.h. */
#include "uniforms.h"

#include <string.h>

/* The most stops of a gradient that the shader reads. */
#define MAX_SHADER_STOPS 8

int rkui_backend_uses_material_data(rkui_material material) {
    return material == RKUI_MATERIAL_TEXTURED || material == RKUI_MATERIAL_ROUNDED_BOX ||
           material == RKUI_MATERIAL_SHADOW || material == RKUI_MATERIAL_GRADIENT ||
           material == RKUI_MATERIAL_NINE_SLICE || material == RKUI_MATERIAL_GROUP;
}

static void copy_floats(float* target, const float* source, int count) {
    int i;
    for (i = 0; i < count; ++i) {
        target[i] = source[i];
    }
}

static void copy_rounded_rect(float* rect, float* radii, const rkui_rounded_rect* source) {
    rect[0] = source->rect.x;
    rect[1] = source->rect.y;
    rect[2] = source->rect.width;
    rect[3] = source->rect.height;
    copy_floats(radii, source->radii, 8);
}

void rkui_backend_fill_material(const rkui_material_data* data, const rkui_gradient_stop* stops,
                                uint32_t stop_count, rkui_backend_material_uniform* out) {
    int side;
    uint32_t stop;
    memset(out, 0, sizeof(*out));
    copy_rounded_rect(out->shape_rect, out->shape_radii, &data->shape);
    copy_rounded_rect(out->clip_rect, out->clip_radii, &data->clip);
    copy_floats(out->border_widths, data->border_widths, 4);
    for (side = 0; side < 4; ++side) {
        int channel;
        for (channel = 0; channel < 4; ++channel) {
            out->border_colors[(side * 4) + channel] =
                (float)data->border_colors[side][channel] / 255.0F;
        }
    }
    copy_floats(out->geometry, data->geometry, 4);
    copy_floats(out->slice, data->slice, 4);
    copy_floats(out->slice_widths, data->slice_widths, 4);
    out->params[0] = data->blur;
    out->params[1] = (float)data->flags;
    for (stop = 0; stop < data->stop_count && stop < MAX_SHADER_STOPS; ++stop) {
        const uint32_t index = data->first_stop + stop;
        uint32_t channel;
        if (index >= stop_count) {
            break;
        }
        for (channel = 0; channel < 4; ++channel) {
            out->stop_colors[(stop * 4) + channel] = (float)stops[index].color[channel] / 255.0F;
        }
        out->stop_offsets[stop] = stops[index].offset;
        out->params[2] = (float)(stop + 1);
    }
}

void rkui_backend_fill_clip(const rkui_command_clip* clip, rkui_backend_clip_uniform* out) {
    memset(out, 0, sizeof(*out));
    copy_rounded_rect(out->rect, out->radii, &clip->shape);
    copy_floats(out->matrix, clip->to_shape, 4);
    out->offset_kind[0] = clip->to_shape[4];
    out->offset_kind[1] = clip->to_shape[5];
    out->offset_kind[2] = (float)clip->kind;
}
