/*
 * Rakit UI debug tools: public C API.
 *
 * Optional calls that help a developer look into a context: the debug
 * overlay and the memory report. They are part of the Rakit UI library, as the calls of
 * rakit_ui.h. This header follows the rules in docs/c-api-rules.md. It must
 * compile as C11 and as C++.
 */
#ifndef RAKIT_UI_DEBUG_H
#define RAKIT_UI_DEBUG_H

#include "rakit_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------
 * Debug overlay
 * ------------------------------------------------------------------------ */

/** @brief The parts of the debug overlay, for rkui_set_debug_overlay. */
typedef uint32_t rkui_debug_overlay_flags;
enum {
    /** @brief A thin outline on the border box of each element with a box. */
    RKUI_DEBUG_OVERLAY_OUTLINES = 1,
    /**
     * @brief The margin, the border, the padding and the content of the target
     * element, each in its own color: the element under the pointer, else
     * the focused element.
     */
    RKUI_DEBUG_OVERLAY_TARGET = 2,
    /** @brief An outline around the focused element. */
    RKUI_DEBUG_OVERLAY_FOCUS = 4,
    /** @brief All parts. */
    RKUI_DEBUG_OVERLAY_ALL = 7
};

/**
 * @brief Turns the parts of the debug overlay on and off.
 *
 * The overlay shows the boxes of the elements, from the same data as
 * rkui_element_get_layout. Its draw commands come after the commands of all
 * documents in the draw list, so they draw on top. They are
 * RKUI_MATERIAL_SOLID quads with no scissor rectangle, and they follow the
 * CSS transform of each element. The change shows at the next rkui_update.
 *
 * @param context The context.
 * @param flags A combination of RKUI_DEBUG_OVERLAY_ values, or 0 to turn the
 * overlay off.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a bit that is not
 * an RKUI_DEBUG_OVERLAY_ value) or RKUI_ERROR_BUSY.
 */
RKUI_API rkui_result rkui_set_debug_overlay(rkui_context* context, rkui_debug_overlay_flags flags);

/* ------------------------------------------------------------------------
 * Memory report
 * ------------------------------------------------------------------------ */

/**
 * @brief The memory of a context with one memory tag.
 *
 * Set all fields to zero first, then set struct_size to
 * sizeof(rkui_memory_stats).
 */
typedef struct rkui_memory_stats {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /**
     * @brief The bytes that the context got from the host allocator with the
     * tag and did not give back yet: the sum of the sizes of these blocks.
     */
    uint64_t current_bytes;
    /**
     * @brief The largest value of current_bytes since rkui_context_create.
     */
    uint64_t peak_bytes;
} rkui_memory_stats;

/**
 * @brief Gives the memory of a context with one memory tag.
 *
 * The values count all memory of the context with the tag, also the memory
 * of the context object and of the text libraries. They are the sizes that
 * the library gives to the allocate and deallocate functions of the host
 * allocator, so a host that counts in its allocator gets the same values.
 *
 * @param context The context.
 * @param tag A memory tag, for example RKUI_MEMORY_TAG_DOCUMENT.
 * @param out_stats Gets the values. The host sets its struct_size first. On
 * failure, all fields after struct_size are zero.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a tag that is not
 * an RKUI_MEMORY_TAG_ value) or RKUI_ERROR_INVALID_STRUCT_SIZE.
 */
RKUI_API rkui_result rkui_get_memory_stats(const rkui_context* context, rkui_memory_tag tag,
                                           rkui_memory_stats* out_stats);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_DEBUG_H */
