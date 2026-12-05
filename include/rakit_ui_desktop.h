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

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_DESKTOP_H */
