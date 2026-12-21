/* The scissor rule of the SDL3 GPU backend. See scissor.h. */
#include "scissor.h"

int rkui_sdl3_gpu_scissor_edge(float edge, uint32_t size) {
    const float moved = edge + 0.5f;
    /* The compare comes before the cast: a cast of a value that does not fit
     * in an int is not defined, and an axis that does not clip has edges at
     * 1e9 px. The compare is also false for an edge that is not a number. */
    if (!(moved >= 1.0f)) {
        return 0;
    }
    if (moved >= (float)size) {
        return (int)size;
    }
    return (int)moved;
}
