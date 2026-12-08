/*
 * Rakit UI debug tools: public C API.
 *
 * Optional calls that help a developer look into a context: the memory
 * report. They are part of the Rakit UI library, as the calls of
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
