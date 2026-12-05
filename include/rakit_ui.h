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

/** @brief The major version of this header. */
#define RKUI_VERSION_MAJOR 0
/** @brief The minor version of this header. */
#define RKUI_VERSION_MINOR 1
/** @brief The patch version of this header. */
#define RKUI_VERSION_PATCH 0

/** @brief Casts a value to uint32_t, with a C++ cast in C++ and a C cast in C. */
#ifdef __cplusplus
#define RKUI_U32(value) static_cast<uint32_t>(value)
#else
#define RKUI_U32(value) ((uint32_t)(value))
#endif

/**
 * @brief Packs a version into 32 bits: 10 bits major, 10 bits minor, 12 bits
 * patch.
 */
#define RKUI_MAKE_VERSION(major, minor, patch)                                                     \
    ((RKUI_U32(major) << 22u) | (RKUI_U32(minor) << 12u) | RKUI_U32(patch))
/** @brief Gives the major version from a packed version. */
#define RKUI_VERSION_GET_MAJOR(version) (RKUI_U32(version) >> 22u)
/** @brief Gives the minor version from a packed version. */
#define RKUI_VERSION_GET_MINOR(version) ((RKUI_U32(version) >> 12u) & 0x3FFu)
/** @brief Gives the patch version from a packed version. */
#define RKUI_VERSION_GET_PATCH(version) (RKUI_U32(version) & 0xFFFu)

/** @brief The packed version of this header. */
#define RKUI_VERSION RKUI_MAKE_VERSION(RKUI_VERSION_MAJOR, RKUI_VERSION_MINOR, RKUI_VERSION_PATCH)

/**
 * @brief Gives the version of the compiled library.
 *
 * This is the only function that does not return a result code, because it
 * cannot fail. A host can compare the result with RKUI_VERSION.
 *
 * @return The version of the library, packed with RKUI_MAKE_VERSION.
 */
RKUI_API uint32_t rkui_get_version(void);

/* ------------------------------------------------------------------------
 * Results
 * ------------------------------------------------------------------------ */

/** @brief The result of a function that can fail. RKUI_OK is zero. */
typedef int32_t rkui_result;
enum {
    /** @brief The function did its work. */
    RKUI_OK = 0,
    /** @brief An argument is null or has a value that the function cannot use. */
    RKUI_ERROR_INVALID_ARGUMENT = 1,
    /**
     * @brief The struct_size field of a struct is outside the range that the
     * library knows.
     */
    RKUI_ERROR_INVALID_STRUCT_SIZE = 2,
    /** @brief The version in a description cannot work with this library. */
    RKUI_ERROR_VERSION_MISMATCH = 3,
    /** @brief The host allocator returned null. */
    RKUI_ERROR_OUT_OF_MEMORY = 4,
    /**
     * @brief A file has an error, so the library cannot use it. The
     * diagnostic callback gets the error with its file, line and column.
     */
    RKUI_ERROR_PARSE = 5,
    /** @brief A handle is not valid, or its object does not exist any more. */
    RKUI_ERROR_INVALID_HANDLE = 6,
    /**
     * @brief The file interface could not give a file. The diagnostic
     * callback gets an error with the path.
     */
    RKUI_ERROR_FILE_READ = 7
};

/* ------------------------------------------------------------------------
 * Memory
 * ------------------------------------------------------------------------ */

/** @brief Tells the host what an allocation is for. */
typedef uint32_t rkui_memory_tag;
enum {
    /** @brief The context object. */
    RKUI_MEMORY_TAG_CONTEXT = 0,
    /** @brief The data of a loaded document: its tree, names and text. */
    RKUI_MEMORY_TAG_DOCUMENT = 1
};

/**
 * @brief The host allocator. The library gets all of its memory from it.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_allocator {
    /** @brief A value that the library gives back to each callback. */
    void* user_data;
    /**
     * @brief Gives a block of at least `size` bytes, aligned to `alignment`
     * (a power of two), or null when there is no memory.
     */
    void* (*allocate)(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag);
    /**
     * @brief Releases a block from `allocate`. The library gives the same
     * size, alignment and tag as for `allocate`.
     */
    void (*deallocate)(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag);
} rkui_allocator;

/* ------------------------------------------------------------------------
 * Files
 * ------------------------------------------------------------------------ */

/**
 * @brief The host file interface. The library reads all files through it, so
 * that the files can come from the package system of the host.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_file_interface {
    /** @brief A value that the library gives back to each callback. */
    void* user_data;
    /**
     * @brief Gives all bytes of the file at `path` (UTF-8, `path_length`
     * bytes, with no terminating zero). The host owns the bytes. They must
     * stay valid until the library calls `release` for them.
     *
     * Returns RKUI_OK, or another result when the host cannot give the file.
     */
    rkui_result (*load)(void* user_data, const char* path, size_t path_length,
                        const void** out_data, size_t* out_size);
    /**
     * @brief Tells the host that the library does not use the bytes from a
     * successful `load` any more. The library gives the same data and size.
     */
    void (*release)(void* user_data, const void* data, size_t size);
} rkui_file_interface;

/* ------------------------------------------------------------------------
 * Diagnostics
 * ------------------------------------------------------------------------ */

/** @brief How serious a diagnostic is. */
typedef uint32_t rkui_severity;
enum {
    /**
     * @brief The library continues, but the result can be different from
     * what the author wants. For example, an unknown element.
     */
    RKUI_SEVERITY_WARNING = 0,
    /** @brief The library cannot use the file. For example, a missing end tag. */
    RKUI_SEVERITY_ERROR = 1
};

/**
 * @brief A warning or an error about a file, for the author of the file.
 *
 * The library makes this struct and sets struct_size. A host reads only the
 * fields that struct_size covers. The text is valid only during the call to
 * the callback.
 */
typedef struct rkui_diagnostic {
    /** @brief The size of this struct in the library. */
    uint32_t struct_size;
    /** @brief RKUI_SEVERITY_WARNING or RKUI_SEVERITY_ERROR. */
    rkui_severity severity;
    /** @brief The path of the file as the host gave it (UTF-8, no zero). */
    const char* file;
    /** @brief The length of `file` in bytes. */
    size_t file_length;
    /**
     * @brief The line in the file, from 1, or 0 when the diagnostic is about
     * the full file.
     */
    uint32_t line;
    /**
     * @brief The column in the line, from 1, in Unicode code points, or 0
     * when the diagnostic is about the full file.
     */
    uint32_t column;
    /** @brief The message (UTF-8, no zero), in English. */
    const char* message;
    /** @brief The length of `message` in bytes. */
    size_t message_length;
} rkui_diagnostic;

/**
 * @brief The host callback for warnings and errors in files.
 *
 * This struct is frozen: it never changes, so it has no struct_size.
 */
typedef struct rkui_diagnostic_callback {
    /** @brief A value that the library gives back to the callback. */
    void* user_data;
    /** @brief Gets one diagnostic. Null: the library gives no diagnostics. */
    void (*report)(void* user_data, const rkui_diagnostic* diagnostic);
} rkui_diagnostic_callback;

/* ------------------------------------------------------------------------
 * Context
 * ------------------------------------------------------------------------ */

/**
 * @brief Holds all state of the library.
 *
 * There is no global state, so a host can make more than one context. One
 * thread uses a context at a time.
 */
typedef struct rkui_context rkui_context;

/**
 * @brief The settings for a new context.
 *
 * Set all fields to zero first, then set struct_size to
 * sizeof(rkui_context_desc) and version to RKUI_VERSION.
 */
typedef struct rkui_context_desc {
    /** @brief The size of this struct in the header of the host. */
    uint32_t struct_size;
    /** @brief The header version of the host: RKUI_VERSION. */
    uint32_t version;
    /** @brief The allocator for all memory of the context. */
    rkui_allocator allocator;
    /**
     * @brief The file interface for documents. All zero: the context cannot
     * load files.
     */
    rkui_file_interface files;
    /**
     * @brief The callback for warnings and errors in files. All zero: no
     * diagnostics.
     */
    rkui_diagnostic_callback diagnostics;
} rkui_context_desc;

/**
 * @brief Makes a context.
 *
 * @param desc The settings of the context.
 * @param out_context Gets the new context on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT,
 * RKUI_ERROR_INVALID_STRUCT_SIZE, RKUI_ERROR_VERSION_MISMATCH or
 * RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_context_create(const rkui_context_desc* desc, rkui_context** out_context);

/**
 * @brief Destroys a context and its documents, and releases all of its memory
 * through the host allocator.
 *
 * @param context The context, or null. A null context does nothing.
 * @return RKUI_OK.
 */
RKUI_API rkui_result rkui_context_destroy(rkui_context* context);

/* ------------------------------------------------------------------------
 * Documents
 * ------------------------------------------------------------------------ */

/**
 * @brief A document of a context: one HTML file and its styles.
 *
 * A handle with a generation count. Zero is never a valid handle. After
 * rkui_document_unload, the handle gives RKUI_ERROR_INVALID_HANDLE.
 */
typedef uint64_t rkui_document;

/**
 * @brief Loads an HTML document through the file interface of the context.
 *
 * The diagnostic callback gets each warning and error. A document with an
 * error is not loaded.
 *
 * @param context The context.
 * @param path The path of the file for the file interface (UTF-8).
 * @param path_length The length of `path` in bytes.
 * @param out_document Gets the new document on success, and zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, RKUI_ERROR_FILE_READ,
 * RKUI_ERROR_PARSE or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_API rkui_result rkui_document_load(rkui_context* context, const char* path, size_t path_length,
                                        rkui_document* out_document);

/**
 * @brief Unloads a document and releases its memory.
 *
 * @param context The context of the document.
 * @param document The document, or zero. Zero does nothing.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_INVALID_HANDLE.
 */
RKUI_API rkui_result rkui_document_unload(rkui_context* context, rkui_document document);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_H */
