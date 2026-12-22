/*
 * A copy of a draw list, scaled up by the host, with no SDL. The text sample
 * uses it for --scale, and a test of the C API uses it too, so the test runs
 * the code of the sample.
 */
#ifndef RAKIT_UI_SAMPLE_SCALED_LIST_H
#define RAKIT_UI_SAMPLE_SCALED_LIST_H

#include "rakit_ui.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The arrays of the copy. Set all fields to zero before the first use. */
typedef struct scaled_list {
    rkui_vertex* vertices;
    uint32_t vertex_capacity;
    rkui_draw_command* commands;
    rkui_command_clip* clips;
    uint32_t command_capacity;
} scaled_list;

/* Copies `list` into `copy` and scales what is in draw list px by `scale`,
 * which is above 0: the positions, the scissor rectangles and the clips. `out`
 * gets the draw list with the copied arrays; the other arrays are the ones of
 * `list`. Gives 0 when there is no memory. */
int scaled_list_fill(scaled_list* copy, const rkui_draw_list* list, float scale,
                     rkui_draw_list* out);

/* Frees the arrays and sets all fields to zero. */
void scaled_list_free(scaled_list* copy);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_SAMPLE_SCALED_LIST_H */
