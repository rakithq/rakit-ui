/*
 * The pixels that the library gives for textures, until the next upload. It
 * is internal to the backends. The library calls the texture interface during
 * rkui_update, when the renderer has no command buffer or no current context.
 */
#ifndef RAKIT_UI_BACKEND_TEXTURE_UPDATES_H
#define RAKIT_UI_BACKEND_TEXTURE_UPDATES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The pixels of one rectangle of a texture, with no space between the rows. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_texture_update {
    /* The texture of the renderer, or null when it is destroyed. */
    void* texture;
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    /* The place of the pixels in the bytes of the queue. */
    size_t offset;
} rkui_backend_texture_update;

/* The updates that wait, in their order. All zero is an empty queue. */
/* NOLINTNEXTLINE(readability-identifier-naming): C names have a prefix. */
typedef struct rkui_backend_texture_updates {
    rkui_backend_texture_update* items;
    uint32_t count;
    uint32_t capacity;
    unsigned char* bytes;
    size_t byte_count;
    size_t byte_capacity;
} rkui_backend_texture_updates;

/* Adds a copy of the pixels of `update`, whose offset it sets. `data` null
 * gives zero pixels. Gives 0 when there is no memory. */
int rkui_backend_texture_updates_add(rkui_backend_texture_updates* updates,
                                     const rkui_backend_texture_update* update, const void* data,
                                     size_t row_pitch, uint32_t pixel_size);

/* Makes the updates of a texture that goes away do nothing. */
void rkui_backend_texture_updates_forget(rkui_backend_texture_updates* updates,
                                         const void* texture);

/* Removes all updates, after the upload of them. The memory stays. */
void rkui_backend_texture_updates_clear(rkui_backend_texture_updates* updates);

/* Releases the memory of the queue, which is then empty. */
void rkui_backend_texture_updates_release(rkui_backend_texture_updates* updates);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_BACKEND_TEXTURE_UPDATES_H */
