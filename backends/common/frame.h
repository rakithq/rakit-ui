/*
 * A copy of the commands of a draw list, for the draws after the upload. It
 * is internal to the backends. The draw list of the host can change before
 * the draw, and an unchanged frame uploads nothing.
 */
#ifndef RAKIT_UI_BACKEND_FRAME_H
#define RAKIT_UI_BACKEND_FRAME_H

#include "rakit_ui.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The copy. All zero is an empty one. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_frame {
    rkui_draw_command* commands;
    /* The material data and the clip of each command. They are zero when the
     * draw list has none. */
    rkui_material_data* material_data;
    rkui_command_clip* clips;
    uint32_t command_count;
    uint32_t command_capacity;
    rkui_gradient_stop* stops;
    uint32_t stop_count;
    uint32_t stop_capacity;
    rkui_draw_group* groups;
    uint32_t group_count;
    uint32_t group_capacity;
    /* The size of each index in bytes: 2 or 4. */
    uint32_t index_size;
} rkui_backend_frame;

/* Copies the commands of a draw list and what belongs to them. A draw list
 * of a host with an older header can have fewer arrays. Gives 0 when there is
 * no memory, and then the frame has no commands and no groups. */
int rkui_backend_frame_copy(rkui_backend_frame* frame, const rkui_draw_list* draw_list);

/* Changes the scissors of the commands and the bounds of the groups from draw
 * list px to device pixels, with `pixel_ratio` device pixels in each px. The
 * bounds become whole pixels. The vertices, the material data and the clips
 * stay in draw list px. */
void rkui_backend_frame_scale(rkui_backend_frame* frame, float pixel_ratio);

/* Releases the memory of the frame, which is then empty. */
void rkui_backend_frame_release(rkui_backend_frame* frame);

/* The group that a command of RKUI_MATERIAL_GROUP draws, or null for another
 * command and for a group that the draw list does not have. */
const rkui_draw_group* rkui_backend_frame_group(const rkui_backend_frame* frame,
                                                const rkui_draw_command* command);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_BACKEND_FRAME_H */
