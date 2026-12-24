/*
 * The pictures of the opacity groups of a draw list: which group gets which
 * texture. It is internal to the backends, and it makes and deletes no
 * textures.
 */
#ifndef RAKIT_UI_BACKEND_PICTURES_H
#define RAKIT_UI_BACKEND_PICTURES_H

#include "frame.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The texture of the picture of a group. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_picture {
    /* The name or the address of the texture, or 0 for none. */
    uint64_t texture;
    uint32_t width;
    uint32_t height;
} rkui_backend_picture;

/* All zero is an empty list. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_pictures {
    /* The picture of each group of the last frame. */
    rkui_backend_picture* items;
    uint32_t count;
    /* The pictures of the frame before. The ones with a texture are the ones
     * that no group uses now. */
    rkui_backend_picture* old_items;
    uint32_t old_count;
    uint32_t capacity;
} rkui_backend_pictures;

/* Finds a picture of the last frame with the same size for each group. The
 * others have no texture. The backend then deletes the textures of the old
 * pictures before it makes new ones, so that they never need more memory than
 * the library counted. Gives 0 when there is no memory, and then all is as
 * before. */
int rkui_backend_pictures_match(rkui_backend_pictures* pictures, const rkui_backend_frame* frame);

/* Releases the memory of the list, which is then empty. */
void rkui_backend_pictures_release(rkui_backend_pictures* pictures);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_BACKEND_PICTURES_H */
