/*
 * Rakit UI desktop helpers: public C API.
 *
 * Optional helpers for desktop hosts (Windows, Linux, macOS). This is the only
 * module of Rakit UI that calls the operating system. It follows the rules in
 * docs/c-api-rules.md. It must compile as C11 and as C++.
 */
#ifndef RAKIT_UI_DESKTOP_H
#define RAKIT_UI_DESKTOP_H

#include "rakit_ui.h"

#if defined(RKUI_DESKTOP_SHARED)
#if defined(_WIN32)
#if defined(RKUI_DESKTOP_BUILD)
#define RKUI_DESKTOP_API __declspec(dllexport)
#else
#define RKUI_DESKTOP_API __declspec(dllimport)
#endif
#else
#define RKUI_DESKTOP_API __attribute__((visibility("default")))
#endif
#else
#define RKUI_DESKTOP_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Gives the default desktop file interface.
 *
 * It reads files from the file system of the operating system. A path is
 * UTF-8, absolute or relative to the working directory of the program. The
 * file interface gets the memory of each file from the C heap, and releases
 * it in `release`.
 *
 * @param out_files Gets the file interface.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT when out_files is null.
 */
RKUI_DESKTOP_API rkui_result rkui_desktop_get_file_interface(rkui_file_interface* out_files);

/**
 * @brief A watch of files for hot reload.
 *
 * Its file interface reads files as the default desktop file interface does,
 * and records the time and size of each file that it gives. A poll finds the
 * recorded files that changed and tells the context with rkui_file_changed.
 * Use one watch for each context. One thread uses a watch at a time.
 */
typedef struct rkui_desktop_watch rkui_desktop_watch;

/**
 * @brief Makes a watch with no recorded files. The watch gets its memory
 * from the C heap.
 *
 * @param out_watch Gets the new watch on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or RKUI_ERROR_OUT_OF_MEMORY.
 */
RKUI_DESKTOP_API rkui_result rkui_desktop_watch_create(rkui_desktop_watch** out_watch);

/**
 * @brief Destroys a watch. Destroy the contexts that use its file interface
 * first.
 *
 * @param watch The watch, or null. A null watch does nothing.
 */
RKUI_DESKTOP_API void rkui_desktop_watch_destroy(rkui_desktop_watch* watch);

/**
 * @brief Gives the file interface of a watch, for rkui_context_desc.
 *
 * It reads files as rkui_desktop_get_file_interface does. For each file that
 * it reads, it records the path, and the time of the last change and the
 * size of the file before the read.
 *
 * @param watch The watch.
 * @param out_files Gets the file interface.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
RKUI_DESKTOP_API rkui_result rkui_desktop_watch_get_file_interface(rkui_desktop_watch* watch,
                                                                   rkui_file_interface* out_files);

/**
 * @brief Finds the recorded files that changed, and calls rkui_file_changed
 * with `context` for each one.
 *
 * Call it once in each frame, before rkui_update. A file counts as changed
 * when its time of change or its size is not the recorded one, or when it
 * is gone, and it stays the same for 100 ms after that: an editor can write
 * a file in more than one step. Then the watch records the new time and
 * size.
 *
 * @param watch The watch.
 * @param context The context that uses the file interface of the watch.
 * @param out_changed Gets the number of changed files, or null. On failure,
 * it gets zero, but a file changed.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT, or the first result that
 * is not RKUI_OK from rkui_file_changed.
 */
RKUI_DESKTOP_API rkui_result rkui_desktop_watch_poll(rkui_desktop_watch* watch,
                                                     rkui_context* context, uint32_t* out_changed);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_DESKTOP_H */
