/*
 * The scissor rules and the picture sizes of the backends. It is internal:
 * the renderers use them, and the unit tests check them without a GPU.
 */
#ifndef RAKIT_UI_BACKEND_SCISSOR_H
#define RAKIT_UI_BACKEND_SCISSOR_H

#include "rakit_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Gives the device pixel of one edge of a scissor rectangle: the nearest
 * pixel to `edge`, from 0 to `size`, the size of the color target on the same
 * axis. An edge that is not a number gives 0.
 *
 * The draw list can have a scissor that goes out of the target, for example
 * for a scroll panel that is partly off the screen. Vulkan and Metal do not
 * accept it, and a debug device of SDL ignores it, so that the scissor of the
 * last command stays. */
int rkui_backend_scissor_edge(float edge, uint32_t size);

/* A rectangle on whole pixels. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_area {
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
} rkui_backend_area;

/* Gives in `out` the scissor rectangle of a command in a color target that
 * shows the part `area` of the draw list, from the top left corner of the
 * target. Gives 0, and does not change `out`, when the command draws
 * nothing. */
int rkui_backend_scissor(const rkui_draw_command* command, const rkui_backend_area* area,
                         rkui_backend_area* out);

/* Gives the width or the height of a group in whole pixels: `size` rounded
 * up. */
uint32_t rkui_backend_whole_size(float size);

/* Gives the width or the height of the texture for the picture of a group:
 * `size` pixels, made larger to a multiple of RKUI_GROUP_SIZE_STEP. */
uint32_t rkui_backend_picture_size(float size);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_BACKEND_SCISSOR_H */
