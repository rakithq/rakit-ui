/* A minimal host written in C. It makes and destroys a context, so that the
 * program links the context code of the library. */
#include "rakit_ui.h"
#include "rakit_ui_debug.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A host allocator on malloc. Each block keeps the pointer from malloc just
 * in front of it. */
static void* host_allocate(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag) {
    size_t* live_allocations = user_data;
    unsigned char* base;
    uintptr_t aligned;
    (void)tag;
    if (alignment < sizeof(void*)) {
        alignment = sizeof(void*);
    }
    base = malloc(size + alignment + sizeof(void*));
    if (base == NULL) {
        return NULL;
    }
    aligned = ((uintptr_t)(base + sizeof(void*)) + (alignment - 1)) & ~(uintptr_t)(alignment - 1);
    memcpy((unsigned char*)aligned - sizeof(void*), &base, sizeof(void*));
    ++*live_allocations;
    return (void*)aligned;
}

static void host_deallocate(void* user_data, void* memory, size_t size, size_t alignment,
                            rkui_memory_tag tag) {
    size_t* live_allocations = user_data;
    void* base;
    (void)size;
    (void)alignment;
    (void)tag;
    memcpy(&base, (unsigned char*)memory - sizeof(void*), sizeof(void*));
    free(base);
    --*live_allocations;
}

/* A listener that counts its events. */
static void count_event(void* user_data, const rkui_event* event) {
    uint32_t* events = user_data;
    (void)event;
    ++*events;
}

int main(void) {
    size_t live_allocations = 0;
    rkui_context_desc desc;
    rkui_context* context = NULL;
    rkui_viewport viewport;

    if (rkui_get_version() != RKUI_VERSION) {
        fprintf(stderr, "library version does not match header version\n");
        return 1;
    }

    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(rkui_context_desc);
    desc.version = RKUI_VERSION;
    desc.allocator.user_data = &live_allocations;
    desc.allocator.allocate = host_allocate;
    desc.allocator.deallocate = host_deallocate;

    if (rkui_context_create(&desc, &context) != RKUI_OK || context == NULL) {
        fprintf(stderr, "rkui_context_create failed\n");
        return 1;
    }
    memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(rkui_viewport);
    viewport.width = 1280.0f;
    viewport.height = 720.0f;
    if (rkui_set_viewport(context, &viewport) != RKUI_OK) {
        fprintf(stderr, "rkui_set_viewport failed\n");
        return 1;
    }
    /* With no document, no element gets the focus, and the game gets the
     * key. */
    {
        uint32_t used = 1;
        rkui_element focus = 1;
        if (rkui_navigate(context, RKUI_NAV_DOWN, &used) != RKUI_OK || used != 0 ||
            rkui_get_focus(context, &focus) != RKUI_OK || focus != 0) {
            fprintf(stderr, "rkui_navigate or rkui_get_focus failed\n");
            return 1;
        }
    }
    /* The DOM functions check their handles in C too. */
    {
        uint32_t events = 0;
        rkui_element found = 1;
        rkui_listener listener = 1;
        if (rkui_document_query_selector(context, 1, "p", 1, &found) != RKUI_ERROR_INVALID_HANDLE ||
            found != 0 ||
            rkui_element_add_listener(context, 1, RKUI_EVENT_FOCUS, count_event, &events,
                                      &listener) != RKUI_ERROR_INVALID_HANDLE ||
            listener != 0 || rkui_listener_remove(context, 0) != RKUI_OK ||
            rkui_element_set_text(context, 1, "x", 1) != RKUI_ERROR_INVALID_HANDLE || events != 0) {
            fprintf(stderr, "the DOM functions failed\n");
            return 1;
        }
    }
    /* The memory report counts the context object, which the host
     * allocator gave. */
    {
        rkui_memory_stats stats;
        memset(&stats, 0, sizeof(stats));
        stats.struct_size = sizeof(stats);
        if (rkui_get_memory_stats(context, RKUI_MEMORY_TAG_CONTEXT, &stats) != RKUI_OK ||
            stats.current_bytes == 0 || stats.peak_bytes < stats.current_bytes) {
            fprintf(stderr, "rkui_get_memory_stats failed\n");
            return 1;
        }
    }
    if (rkui_set_debug_overlay(context, RKUI_DEBUG_OVERLAY_ALL) != RKUI_OK ||
        rkui_update(context, 0.0f) != RKUI_OK ||
        rkui_set_debug_overlay(context, RKUI_DEBUG_OVERLAY_ALL + 1) !=
            RKUI_ERROR_INVALID_ARGUMENT) {
        fprintf(stderr, "rkui_set_debug_overlay failed\n");
        return 1;
    }
    if (rkui_context_destroy(context) != RKUI_OK) {
        fprintf(stderr, "rkui_context_destroy failed\n");
        return 1;
    }
    if (live_allocations != 0) {
        fprintf(stderr, "%zu allocations not released\n", live_allocations);
        return 1;
    }
    /* The C linkage of the build options function. */
    (void)rkui_get_build_options();
    return 0;
}
