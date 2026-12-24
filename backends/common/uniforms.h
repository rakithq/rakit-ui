/*
 * The uniform blocks of the reference shaders, made from a draw list. It is
 * internal to the backends. The blocks have the std140 layout, which is also
 * the layout of a C struct of floats.
 */
#ifndef RAKIT_UI_BACKEND_UNIFORMS_H
#define RAKIT_UI_BACKEND_UNIFORMS_H

#include "rakit_ui.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The material data of a command, as the fragment shaders read it: the
 * material uniform block of shapes.slang. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_material_uniform {
    float shape_rect[4];
    float shape_radii[8];
    float clip_rect[4];
    float clip_radii[8];
    float border_widths[4];
    float border_colors[16];
    float geometry[4];
    float slice[4];
    float slice_widths[4];
    /* The blur, the flags and the number of stops. */
    float params[4];
    float stop_colors[32];
    float stop_offsets[8];
} rkui_backend_material_uniform;

/* The clip of a command, as the fragment shaders read it: the clip uniform
 * block of shapes.slang. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_clip_uniform {
    float rect[4];
    float radii[8];
    /* The matrix to the space of the clip: a, b, c, d, then e, f, the kind
     * and 0. */
    float matrix[4];
    float offset_kind[4];
} rkui_backend_clip_uniform;

/* True for the materials whose shaders read the material data. */
int rkui_backend_uses_material_data(rkui_material material);

/* Fills the material block of a command from its material data and from the
 * `stop_count` gradient stops of the draw list. Colors go from bytes to the
 * range from 0 to 1. */
void rkui_backend_fill_material(const rkui_material_data* data, const rkui_gradient_stop* stops,
                                uint32_t stop_count, rkui_backend_material_uniform* out);

/* Fills the clip block of a command. */
void rkui_backend_fill_clip(const rkui_command_clip* clip, rkui_backend_clip_uniform* out);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_BACKEND_UNIFORMS_H */
