/*
 * Rakit UI SDL3 GPU backend.
 *
 * Draws a Rakit UI draw list with the SDL3 GPU API. The shaders are SPIR-V,
 * so the device must accept SDL_GPU_SHADERFORMAT_SPIRV (Vulkan on Linux and
 * Windows). It must compile as C11 and as C++.
 *
 * Each frame:
 *   1. rkui_update and rkui_render give the draw list.
 *   2. rkui_sdl3_gpu_renderer_upload copies it to GPU buffers, before the
 *      render pass. With `changed` 0, it copies nothing.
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
 * @param device The GPU device. It must accept SPIR-V shaders.
 * @param color_format The format of the color target of the render pass, for
 * example from SDL_GetGPUSwapchainTextureFormat.
 * @param out_renderer Gets the new renderer on success, and null on failure.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT (also for a device that does
 * not accept SPIR-V) or RKUI_ERROR_OUT_OF_MEMORY. SDL_GetError tells more.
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
 * @brief Copies a draw list to the GPU buffers of the renderer.
 *
 * Call it before the render pass. With `changed` 0 and a draw list uploaded
 * before, it does nothing.
 *
 * @param renderer The renderer.
 * @param command_buffer The command buffer of the frame.
 * @param draw_list The draw list from rkui_render.
 * @return RKUI_OK, or RKUI_ERROR_INVALID_ARGUMENT or
 * RKUI_ERROR_OUT_OF_MEMORY.
 */
rkui_result rkui_sdl3_gpu_renderer_upload(rkui_sdl3_gpu_renderer* renderer,
                                          SDL_GPUCommandBuffer* command_buffer,
                                          const rkui_draw_list* draw_list);

/**
 * @brief Draws the last uploaded draw list.
 *
 * Solid commands are drawn. Commands with a texture or another material are
 * skipped: this version supports only RKUI_MATERIAL_SOLID.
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
