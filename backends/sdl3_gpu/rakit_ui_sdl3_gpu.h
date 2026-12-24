/*
 * Rakit UI SDL3 GPU backend.
 *
 * Draws a Rakit UI draw list with the SDL3 GPU API. The backend has its
 * shaders in SPIR-V (Vulkan on Linux and Windows) and in MSL (Metal on
 * macOS). It uses SPIR-V when the device accepts it, else MSL. Make the device
 * with both formats:
 *
 *   SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL,
 *                       debug_mode, NULL);
 *
 * It must compile as C11 and as C++.
 *
 * Make the renderer before the context: give its texture interface in
 * rkui_context_desc.textures, so that the glyph atlas uses its textures.
 * Destroy the context before the renderer.
 *
 * Each frame:
 *   1. rkui_update and rkui_render give the draw list.
 *   2. rkui_sdl3_gpu_renderer_upload copies the new texture pixels and the
 *      draw list to the GPU, before the render pass. With `changed` 0, it
 *      copies only the textures.
 *   3. rkui_sdl3_gpu_renderer_draw draws it in the render pass.
 */
#ifndef RAKIT_UI_SDL3_GPU_H
#define RAKIT_UI_SDL3_GPU_H

#include "rakit_ui.h"

#include <SDL3/SDL_gpu.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief The GPU objects that draw draw lists for one color target format. */
typedef struct rkui_sdl3_gpu_renderer rkui_sdl3_gpu_renderer;

/**
 * @brief Makes a renderer.
 *
 * @param device The GPU device. It must accept SPIR-V or MSL shaders.
 * @param color_format The format of the color target of the render pass, for
 * example from SDL_GetGPUSwapchainTextureFormat.
 * @param out_renderer Gets the new renderer on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a device that
 * accepts neither SPIR-V nor MSL) or RKUI_ERROR_OUT_OF_MEMORY. SDL_GetError
 * tells more.
 */
rkui_result rkui_sdl3_gpu_renderer_create(SDL_GPUDevice* device, SDL_GPUTextureFormat color_format,
                                          rkui_sdl3_gpu_renderer** out_renderer);

/**
 * @brief Destroys a renderer and its GPU objects.
 *
 * @param renderer The renderer, or null. A null renderer does nothing.
 * @return RKUI_OK.
 */
rkui_result rkui_sdl3_gpu_renderer_destroy(rkui_sdl3_gpu_renderer* renderer);

/**
 * @brief Gives a texture interface whose textures the renderer makes and
 * draws.
 *
 * Give it in rkui_context_desc.textures. The library calls it during
 * rkui_update; the renderer keeps the new pixels until the next
 * rkui_sdl3_gpu_renderer_upload.
 *
 * @param renderer The renderer.
 * @param out_textures Gets the texture interface, or all zero on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
rkui_result rkui_sdl3_gpu_renderer_get_texture_interface(rkui_sdl3_gpu_renderer* renderer,
                                                         rkui_texture_interface* out_textures);

/**
 * @brief Copies a draw list to the GPU buffers of the renderer.
 *
 * Call it before the render pass. It copies the texture pixels from the
 * library first. With `changed` 0 and a draw list uploaded before, it copies
 * no draw list.
 *
 * It also draws the pictures of the opacity groups (see rkui_draw_group), each
 * in a render pass of its own. The renderer keeps one texture for each group
 * of the last draw list, with 4 bytes for each pixel, so set
 * rkui_context_desc.group_memory_limit to the memory that the textures can
 * use.
 *
 * @param renderer The renderer.
 * @param command_buffer The command buffer of the frame.
 * @param draw_list The draw list from rkui_render.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_OUT_OF_MEMORY (also when the renderer could not keep a texture
 * update from the library).
 */
rkui_result rkui_sdl3_gpu_renderer_upload(rkui_sdl3_gpu_renderer* renderer,
                                          SDL_GPUCommandBuffer* command_buffer,
                                          const rkui_draw_list* draw_list);

/**
 * @brief Draws the last uploaded draw list.
 *
 * It draws the commands of each material of this header version with the
 * reference shaders in shaders/ (GLSL), shaders/hlsl/ (HLSL) or shaders/msl/
 * (MSL), and skips commands of an unknown material. A command with material
 * data gets it as a uniform block of its fragment shader.
 *
 * @param renderer The renderer.
 * @param command_buffer The command buffer of the render pass.
 * @param render_pass The render pass, with a color target in the format of
 * the renderer.
 * @param width The width of the color target in pixels.
 * @param height The height of the color target in pixels.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT.
 */
rkui_result rkui_sdl3_gpu_renderer_draw(rkui_sdl3_gpu_renderer* renderer,
                                        SDL_GPUCommandBuffer* command_buffer,
                                        SDL_GPURenderPass* render_pass, uint32_t width,
                                        uint32_t height);

#ifdef __cplusplus
}
#endif

#endif /* RAKIT_UI_SDL3_GPU_H */
