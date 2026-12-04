/*
 * Rakit UI: public C API.
 *
 * This header is the stable contract of the library. It follows the rules in
 * docs/c-api-rules.md. It must compile as C11 and as C++.
 */
#ifndef RAKIT_UI_H
#define RAKIT_UI_H

#include <stddef.h>
#include <stdint.h>

#if defined(RKUI_SHARED)
#if defined(_WIN32)
#if defined(RKUI_BUILD)
#define RKUI_API __declspec(dllexport)
#else
#define RKUI_API __declspec(dllimport)
#endif
#else
#define RKUI_API __attribute__((visibility("default")))
#endif
#else
#define RKUI_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------
 * Version
 * ------------------------------------------------------------------------ */

#define RKUI_VERSION_MAJOR 0
#define RKUI_VERSION_MINOR 1
#define RKUI_VERSION_PATCH 0

#ifdef __cplusplus
#define RKUI_U32(value) static_cast<uint32_t>(value)
#else
#define RKUI_U32(value) ((uint32_t)(value))
#endif

/* Packs a version into 32 bits: 10 bits major, 10 bits minor, 12 bits patch. */
#define RKUI_MAKE_VERSION(major, minor, patch)                                                     \
    ((RKUI_U32(major) << 22u) | (RKUI_U32(minor) << 12u) | RKUI_U32(patch))
#define RKUI_VERSION_GET_MAJOR(version) (RKUI_U32(version) >> 22u)
#define RKUI_VERSION_GET_MINOR(version) ((RKUI_U32(version) >> 12u) & 0x3FFu)
#define RKUI_VERSION_GET_PATCH(version) (RKUI_U32(version) & 0xFFFu)

/* The version of this header. */
#define RKUI_VERSION RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR, RKUI_VERSION_MINOR, RKUI_VERSION_PATCH)

/* Returns the version of the compiled library. This is the only function that
 * does not return a result code, because it cannot fail. */
RKUI_API uint32_t rkui_get_version(void);

/* ------------------------------------------------------------------------
 * Results
 * ------------------------------------------------------------------------ */

/* Each function that can fail returns a result. RKUI_OK is zero. */
typedef int32_t rkui_result;
enum {
    RKUI_OK = 0,
    /* An argument is null or has a value that the function cannot use. */
    RKUI_ERROR_INVALID_ARGUMENT = 1,
    /* The struct_size field of a struct is outside the range that the
     * library knows. */
    RKUI_ERROR_INVALID_STRUCT_SIZE = 2,
    /* The version in a description cannot work with this library. */
    RKUI_ERROR_VERSION_MISMATCH = 3,
    /* The host allocator returned null. */
    RKUI_ERROR_OUT_OF_MEMORY = 4
};

/* ------------------------------------------------------------------------
 * Memory
 * ------------------------------------------------------------------------ */

/* Tells the host what an allocation is for. */
typedef uint32_t rkui_memory_tag;
enum {
    /* The context object. */
    RKUI_MEMORY_TAG_CONTEXT = 0
};

/* The host allocator. The library gets all of its memory from it.
 *
 * allocate: returns a block of at least `size` bytes, aligned to `alignment`
 *     (a power of two), or null when there is no memory.
 * deallocate: releases a block from `allocate`. The library gives the same
 *     size, alignment and tag as for `allocate`.
 *
 * This struct is frozen: it never changes, so it has no struct_size. */
typedef struct rkui_allocator {
    void* user_data;
    void* (*allocate)(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag);
    void (*deallocate)(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag);
} rkui_allocator;

/* ------------------------------------------------------------------------
 * Context
 * ------------------------------------------------------------------------ */

/* A context holds all state of the library. There is no global state, so a
 * host can make more than one context. One thread uses a context at a time. */
typedef struct rkui_context rkui_context;

/* The settings for a new context. Set all fields to zero first, then set
 * struct_size to sizeof(rkui_context_desc) and version to RKUI_VERSION. */
typedef struct rkui_context_desc {
    uint32_t struct_size;
    uint32_t version;
    rkui_allocator allocator;
} rkui_context_desc;

/* Makes a context. On success, writes the context to *out_context. On
 * failure, writes null to *out_context.
 *
 * Errors: RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_INVALID_STRUCT_SIZE,
 * RKUI_ERROR_VERSION_MISMATCH, RKUI_ERROR_OUT_OF_MEMORY. */
RKUI_API rkui_result rkui_context_create(const rkui_context_desc* desc, rkui_context** out_context);

/* Destroys a context and releases all of its memory through the host
 * allocator. A null context does nothing. */
RKUI_API rkui_result rkui_context_destroy(rkui_context* context);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_H */
