/*
 * The scissor rule of the SDL3 GPU backend. It is internal: renderer.c uses
 * it, and the unit tests check it without SDL and without a GPU.
 */
#ifndef RAKIT_UI_SDL3_GPU_SCISSOR_H
#define RAKIT_UI_SDL3_GPU_SCISSOR_H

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
int rkui_sdl3_gpu_scissor_edge(float edge, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_SDL3_GPU_SCISSOR_H */
