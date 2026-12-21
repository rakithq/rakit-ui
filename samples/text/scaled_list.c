/* A copy of a draw list, scaled up by the host. See scaled_list.h. */
#include "scaled_list.h"

#include <stdlib.h>
#include <string.h>

static int reserve(scaled_list* copy, const rkui_draw_list* list) {
    if (list->vertex_count > copy->vertex_capacity) {
        rkui_vertex* vertices = realloc(copy->vertices, list->vertex_count * sizeof(rkui_vertex));
        if (vertices == NULL) {
            return 0;
        }
        copy->vertices = vertices;
        copy->vertex_capacity = list->vertex_count;
    }
    if (list->command_count > copy->command_capacity) {
        rkui_command_clip* clips;
        rkui_draw_command* commands =
            realloc(copy->commands, list->command_count * sizeof(rkui_draw_command));
        if (commands == NULL) {
            return 0;
        }
        copy->commands = commands;
        clips = realloc(copy->clips, list->command_count * sizeof(rkui_command_clip));
        if (clips == NULL) {
            return 0;
        }
        copy->clips = clips;
        copy->command_capacity = list->command_count;
    }
    return 1;
}

int scaled_list_fill(scaled_list* copy, const rkui_draw_list* list, float scale,
                     rkui_draw_list* out) {
    uint32_t index;
    if (!reserve(copy, list)) {
        return 0;
    }
    for (index = 0; index < list->vertex_count; ++index) {
        copy->vertices[index] = list->vertices[index];
        copy->vertices[index].x *= scale;
        copy->vertices[index].y *= scale;
    }
    for (index = 0; index < list->command_count; ++index) {
        rkui_command_clip* clip = &copy->clips[index];
        int element;
        copy->commands[index] = list->commands[index];
        copy->commands[index].scissor.x *= scale;
        copy->commands[index].scissor.y *= scale;
        copy->commands[index].scissor.width *= scale;
        copy->commands[index].scissor.height *= scale;
        *clip = list->clips[index];
        /* The matrix starts from draw list px, which are larger now, so it
         * first divides them by the scale. Its offset and the shape are in
         * the space of the shape, which does not change. */
        for (element = 0; element < 4; ++element) {
            clip->to_shape[element] /= scale;
        }
    }
    *out = *list;
    out->vertices = copy->vertices;
    out->commands = copy->commands;
    out->clips = copy->clips;
    return 1;
}

void scaled_list_free(scaled_list* copy) {
    free(copy->vertices);
    free(copy->commands);
    free(copy->clips);
    memset(copy, 0, sizeof(*copy));
}
