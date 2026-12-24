/* The scissor rules and the picture sizes of the backends. See scissor.h. */
#include "scissor.h"

int rkui_backend_scissor_edge(float edge, uint32_t size) {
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

int rkui_backend_scissor(const rkui_draw_command* command, const rkui_backend_area* area,
                         rkui_backend_area* out) {
    rkui_backend_area kept = *area;
    if (command->use_scissor != 0) {
        const rkui_rect* clip = &command->scissor;
        const uint32_t left = (uint32_t)rkui_backend_scissor_edge(clip->x, area->right);
        const uint32_t top = (uint32_t)rkui_backend_scissor_edge(clip->y, area->bottom);
        kept.left = left > area->left ? left : area->left;
        kept.top = top > area->top ? top : area->top;
        kept.right = (uint32_t)rkui_backend_scissor_edge(clip->x + clip->width, area->right);
        kept.bottom = (uint32_t)rkui_backend_scissor_edge(clip->y + clip->height, area->bottom);
    }
    if (kept.right <= kept.left || kept.bottom <= kept.top) {
        return 0;
    }
    out->left = kept.left - area->left;
    out->top = kept.top - area->top;
    out->right = kept.right - area->left;
    out->bottom = kept.bottom - area->top;
    return 1;
}

uint32_t rkui_backend_whole_size(float size) {
    const uint32_t down = (uint32_t)size;
    return (float)down < size ? down + 1 : down;
}

uint32_t rkui_backend_picture_size(float size) {
    const uint32_t whole = rkui_backend_whole_size(size);
    const uint32_t steps = (whole + RKUI_GROUP_SIZE_STEP - 1) / RKUI_GROUP_SIZE_STEP;
    return (steps > 0 ? steps : 1) * RKUI_GROUP_SIZE_STEP;
}
