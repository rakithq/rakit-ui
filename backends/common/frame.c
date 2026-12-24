/* A copy of the commands of a draw list. See frame.h. */
#include "frame.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* True when the struct of the host has the field `name`. */
#define HAS_FIELD(list, name)                                                                      \
    ((list)->struct_size >= offsetof(rkui_draw_list, name) + sizeof((list)->name))

/* Makes room for `count` items of `size` bytes. Gives 0 when there is no
 * memory, and then the array stays. */
static int grow(void** array, uint32_t count, size_t size) {
    void* larger = realloc(*array, count * size);
    if (larger == NULL) {
        return 0;
    }
    *array = larger;
    return 1;
}

static int reserve(rkui_backend_frame* frame, uint32_t commands, uint32_t stops, uint32_t groups) {
    if (commands > frame->command_capacity) {
        if (!grow((void**)&frame->commands, commands, sizeof(rkui_draw_command)) ||
            !grow((void**)&frame->material_data, commands, sizeof(rkui_material_data)) ||
            !grow((void**)&frame->clips, commands, sizeof(rkui_command_clip))) {
            return 0;
        }
        frame->command_capacity = commands;
    }
    if (stops > frame->stop_capacity) {
        if (!grow((void**)&frame->stops, stops, sizeof(rkui_gradient_stop))) {
            return 0;
        }
        frame->stop_capacity = stops;
    }
    if (groups > frame->group_capacity) {
        if (!grow((void**)&frame->groups, groups, sizeof(rkui_draw_group))) {
            return 0;
        }
        frame->group_capacity = groups;
    }
    return 1;
}

int rkui_backend_frame_copy(rkui_backend_frame* frame, const rkui_draw_list* draw_list) {
    const int has_data =
        HAS_FIELD(draw_list, gradient_stop_count) && draw_list->material_data != NULL;
    const int has_clips = HAS_FIELD(draw_list, clips) && draw_list->clips != NULL;
    const int has_groups = HAS_FIELD(draw_list, group_count) && draw_list->groups != NULL;
    const uint32_t commands = draw_list->command_count;
    const uint32_t stops = has_data ? draw_list->gradient_stop_count : 0;
    const uint32_t groups = has_groups ? draw_list->group_count : 0;
    frame->command_count = 0;
    frame->stop_count = 0;
    frame->group_count = 0;
    if (!reserve(frame, commands, stops, groups)) {
        return 0;
    }
    if (commands > 0) {
        memcpy(frame->commands, draw_list->commands, commands * sizeof(rkui_draw_command));
        if (has_data) {
            memcpy(frame->material_data, draw_list->material_data,
                   commands * sizeof(rkui_material_data));
        } else {
            memset(frame->material_data, 0, commands * sizeof(rkui_material_data));
        }
        if (has_clips) {
            memcpy(frame->clips, draw_list->clips, commands * sizeof(rkui_command_clip));
        } else {
            memset(frame->clips, 0, commands * sizeof(rkui_command_clip));
        }
    }
    if (stops > 0) {
        memcpy(frame->stops, draw_list->gradient_stops, stops * sizeof(rkui_gradient_stop));
    }
    if (groups > 0) {
        memcpy(frame->groups, draw_list->groups, groups * sizeof(rkui_draw_group));
    }
    frame->command_count = commands;
    frame->stop_count = stops;
    frame->group_count = groups;
    frame->index_size = draw_list->index_size;
    return 1;
}

/* The nearest whole pixel to an edge, from 0 to a size that no texture has. The
 * library puts the bounds of a group on whole pixels, but a division by the
 * pixel ratio and the product with it can move them a little. */
static float whole_edge(float edge) {
    static const float largest = 16777216.0f;
    /* The compares come before the cast: a cast of a value that does not fit is
     * not defined. */
    if (!(edge > 0.0f)) {
        return 0.0f;
    }
    return edge < largest ? (float)(uint32_t)(edge + 0.5f) : largest;
}

static void scale_bounds(rkui_rect* bounds, float pixel_ratio) {
    const float right = whole_edge((bounds->x + bounds->width) * pixel_ratio);
    const float bottom = whole_edge((bounds->y + bounds->height) * pixel_ratio);
    bounds->x = whole_edge(bounds->x * pixel_ratio);
    bounds->y = whole_edge(bounds->y * pixel_ratio);
    bounds->width = right - bounds->x;
    bounds->height = bottom - bounds->y;
}

void rkui_backend_frame_scale(rkui_backend_frame* frame, float pixel_ratio) {
    uint32_t i;
    for (i = 0; i < frame->command_count; ++i) {
        rkui_rect* scissor = &frame->commands[i].scissor;
        scissor->x *= pixel_ratio;
        scissor->y *= pixel_ratio;
        scissor->width *= pixel_ratio;
        scissor->height *= pixel_ratio;
    }
    for (i = 0; i < frame->group_count; ++i) {
        scale_bounds(&frame->groups[i].bounds, pixel_ratio);
    }
}

void rkui_backend_frame_release(rkui_backend_frame* frame) {
    free(frame->commands);
    free(frame->material_data);
    free(frame->clips);
    free(frame->stops);
    free(frame->groups);
    memset(frame, 0, sizeof(*frame));
}

const rkui_draw_group* rkui_backend_frame_group(const rkui_backend_frame* frame,
                                                const rkui_draw_command* command) {
    if (command->material != RKUI_MATERIAL_GROUP || command->texture == 0 ||
        command->texture > frame->group_count) {
        return NULL;
    }
    return &frame->groups[command->texture - 1];
}
