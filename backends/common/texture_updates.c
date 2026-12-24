/* The queue of the texture updates. See texture_updates.h. */
#include "texture_updates.h"

#include <stdlib.h>
#include <string.h>

int rkui_backend_texture_updates_add(rkui_backend_texture_updates* updates,
                                     const rkui_backend_texture_update* update, const void* data,
                                     size_t row_pitch, uint32_t pixel_size) {
    const size_t row_size = (size_t)update->width * pixel_size;
    const size_t size = row_size * update->height;
    uint32_t row;
    if (updates->count == updates->capacity) {
        const uint32_t capacity = updates->capacity == 0 ? 64 : updates->capacity * 2;
        void* larger = realloc(updates->items, capacity * sizeof(*updates->items));
        if (larger == NULL) {
            return 0;
        }
        updates->items = (rkui_backend_texture_update*)larger;
        updates->capacity = capacity;
    }
    if (updates->byte_count + size > updates->byte_capacity) {
        size_t capacity = updates->byte_capacity == 0 ? 65536 : updates->byte_capacity;
        void* larger;
        while (capacity < updates->byte_count + size) {
            capacity *= 2;
        }
        larger = realloc(updates->bytes, capacity);
        if (larger == NULL) {
            return 0;
        }
        updates->bytes = (unsigned char*)larger;
        updates->byte_capacity = capacity;
    }
    for (row = 0; row < update->height; ++row) {
        unsigned char* target = updates->bytes + updates->byte_count + (row * row_size);
        if (data == NULL) {
            memset(target, 0, row_size);
        } else {
            memcpy(target, (const unsigned char*)data + (row * row_pitch), row_size);
        }
    }
    updates->items[updates->count] = *update;
    updates->items[updates->count].offset = updates->byte_count;
    ++updates->count;
    updates->byte_count += size;
    return 1;
}

void rkui_backend_texture_updates_forget(rkui_backend_texture_updates* updates,
                                         const void* texture) {
    uint32_t i;
    for (i = 0; i < updates->count; ++i) {
        if (updates->items[i].texture == texture) {
            updates->items[i].texture = NULL;
        }
    }
}

void rkui_backend_texture_updates_clear(rkui_backend_texture_updates* updates) {
    updates->count = 0;
    updates->byte_count = 0;
}

void rkui_backend_texture_updates_release(rkui_backend_texture_updates* updates) {
    free(updates->items);
    free(updates->bytes);
    memset(updates, 0, sizeof(*updates));
}
