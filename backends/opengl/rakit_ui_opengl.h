/*
 * Rakit UI OpenGL backend.
 *
 * Draws a Rakit UI draw list in the OpenGL context of the host: desktop
 * OpenGL 3.3 core or later, or OpenGL ES 3.0 or later. It needs no OpenGL
 * header and no loader library: the host gives a function that finds the
 * OpenGL functions, for example SDL_GL_GetProcAddress or glfwGetProcAddress.
 *
 * It must compile as C11 and as C++.
 *
 * Make the renderer before the context of the library: give its texture
 * interface in rkui_context_desc.textures, so that the glyph atlas uses its
 * textures. Destroy the context of the library before the renderer.
 *
 * Each frame:
 *   1. rkui_update and rkui_render give the draw list.
 *   2. rkui_opengl_renderer_upload copies the new texture pixels and the draw
 *      list to OpenGL. With `changed` 0, it copies only the textures.
 *   3. rkui_opengl_renderer_draw draws it in the framebuffer of the host.
 *
 * The OpenGL context: the same one must be current in each call of
 * rkui_opengl_renderer_create, _destroy, _upload and _draw. The library can
 * call the texture interface with no current context, so rkui_update can run
 * on another thread, but not at the same time as a call of the renderer.
 *
 * The OpenGL state: _create, _upload and _draw set each state that they need,
 * and put back each state that they change. With viewport arrays (OpenGL 4.1),
 * all viewports, scissor rectangles and scissor tests get the values of the
 * first one, in whole pixels. A compatibility profile has more states: turn
 * its alpha test and its polygon stipple off, and use one polygon mode for
 * both sides.
 */
#ifndef RAKIT_UI_OPENGL_H
#define RAKIT_UI_OPENGL_H

#include "rakit_ui.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief An OpenGL function, before the cast to its type. */
/* NOLINTNEXTLINE(modernize-redundant-void-arg): C needs the void. */
typedef void (*rkui_opengl_function)(void);

/**
 * @brief Gives the OpenGL function with this name for the current context, or
 * null.
 *
 * It must also find the functions of OpenGL 1.1. On Windows, wglGetProcAddress
 * does not, but SDL_GL_GetProcAddress and glfwGetProcAddress do.
 */
typedef rkui_opengl_function (*rkui_opengl_get_function)(const char* name);

/** @brief The OpenGL objects that draw draw lists in one OpenGL context. */
typedef struct rkui_opengl_renderer rkui_opengl_renderer;

/**
 * @brief Makes a renderer for the current OpenGL context.
 *
 * @param get_function The function that finds the OpenGL functions. The
 * renderer calls it only during this call.
 * @param out_renderer Gets the new renderer on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also when no context is
 * current or `get_function` does not find a function),
 * RKUI_ERROR_VERSION_MISMATCH for a context below OpenGL 3.3 or OpenGL ES
 * 3.0, or RKUI_ERROR_OUT_OF_MEMORY (also when the driver does not accept a
 * shader).
 */
rkui_result rkui_opengl_renderer_create(rkui_opengl_get_function get_function,
                                        rkui_opengl_renderer** out_renderer);

/**
 * @brief Destroys a renderer and its OpenGL objects.
 *
 * @param renderer The renderer, or null. A null renderer does nothing.
 * @return RKUI_OK.
 */
rkui_result rkui_opengl_renderer_destroy(rkui_opengl_renderer* renderer);

/**
 * @brief Gives a texture interface whose textures the renderer makes and
 * draws.
 *
 * Give it in rkui_context_desc.textures. The library calls it during
 * rkui_update. It calls no OpenGL function: the renderer keeps the changes
 * until the next rkui_opengl_renderer_upload. An image that is larger than
 * GL_MAX_TEXTURE_SIZE gets no texture, so the library does not draw it.
 *
 * @param renderer The renderer.
 * @param out_textures Gets the texture interface, or all zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
rkui_result rkui_opengl_renderer_get_texture_interface(rkui_opengl_renderer* renderer,
                                                       rkui_texture_interface* out_textures);

/**
 * @brief Copies a draw list to the OpenGL buffers of the renderer.
 *
 * It makes, changes and deletes the textures of the library first. With
 * `changed` 0 and a draw list uploaded before, it copies no draw list.
 *
 * It also draws the pictures of the opacity groups (see rkui_draw_group) in a
 * framebuffer object of the renderer. The renderer keeps one texture for each
 * group of the last draw list, with 4 bytes for each pixel, so set
 * rkui_context_desc.group_memory_limit to the memory that the textures can
 * use.
 *
 * @param renderer The renderer.
 * @param draw_list The draw list from rkui_render.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_OUT_OF_MEMORY (also when the renderer could not keep a texture
 * update from the library). OpenGL reports its own lack of memory only with
 * glGetError, which the renderer does not call.
 */
rkui_result rkui_opengl_renderer_upload(rkui_opengl_renderer* renderer,
                                        const rkui_draw_list* draw_list);

/**
 * @brief Draws the last uploaded draw list in the framebuffer that is bound
 * to GL_DRAW_FRAMEBUFFER.
 *
 * The UI fills the `width` x `height` pixels from the lower left corner of the
 * framebuffer, with the top of the UI at the highest row, as on the screen.
 * The framebuffer has one color buffer. The colors go to it with no sRGB
 * conversion. OpenGL ES cannot turn the conversion off, so bind a framebuffer
 * that is not sRGB there.
 *
 * It draws the commands of each material of this header version with the
 * shaders in shaders/, and skips commands of an unknown material.
 *
 * @param renderer The renderer.
 * @param width The width of the UI in pixels.
 * @param height The height of the UI in pixels.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
rkui_result rkui_opengl_renderer_draw(rkui_opengl_renderer* renderer, uint32_t width,
                                      uint32_t height);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_OPENGL_H */
