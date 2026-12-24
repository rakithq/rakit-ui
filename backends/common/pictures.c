/* The pictures of the opacity groups. See pictures.h. */
#include "pictures.h"

#include "scissor.h"

#include <stdlib.h>
#include <string.h>

/* Makes room for `count` pictures in both lists. */
static int reserve(rkui_backend_pictures* pictures, uint32_t count) {
    void* larger;
    if (count <= pictures->capacity) {
        return 1;
    }
    larger = realloc(pictures->items, count * sizeof(rkui_backend_picture));
    if (larger == NULL) {
        return 0;
    }
    pictures->items = (rkui_backend_picture*)larger;
    larger = realloc(pictures->old_items, count * sizeof(rkui_backend_picture));
    if (larger == NULL) {
        return 0;
    }
    pictures->old_items = (rkui_backend_picture*)larger;
    pictures->capacity = count;
    return 1;
}

int rkui_backend_pictures_match(rkui_backend_pictures* pictures, const rkui_backend_frame* frame) {
    rkui_backend_picture* swapped = NULL;
    uint32_t i;
    uint32_t old;
    if (!reserve(pictures, frame->group_count)) {
        return 0;
    }
    swapped = pictures->old_items;
    pictures->old_items = pictures->items;
    pictures->old_count = pictures->count;
    pictures->items = swapped;
    pictures->count = frame->group_count;
    for (i = 0; i < pictures->count; ++i) {
        rkui_backend_picture* picture = &pictures->items[i];
        picture->texture = 0;
        picture->width = rkui_backend_picture_size(frame->groups[i].bounds.width);
        picture->height = rkui_backend_picture_size(frame->groups[i].bounds.height);
        for (old = 0; old < pictures->old_count && picture->texture == 0; ++old) {
            rkui_backend_picture* candidate = &pictures->old_items[old];
            if (candidate->width == picture->width && candidate->height == picture->height) {
                picture->texture = candidate->texture;
                candidate->texture = 0;
            }
        }
    }
    return 1;
}

void rkui_backend_pictures_release(rkui_backend_pictures* pictures) {
    free(pictures->items);
    free(pictures->old_items);
    memset(pictures, 0, sizeof(*pictures));
}
