/*
 * Styles: styles.html shows each visual style of the library (borders and
 * radii, shadows, gradients, images, nine-slice frames, opacity, transforms
 * and text shadows), drawn with the SDL3 GPU backend and its reference
 * shaders. A tile lifts with CSS transitions when the mouse is over it. A
 * loading spinner and a damage number move with CSS animations.
 * F1 turns the debug overlay on and off: the outline of each element, the
 * margin, border, padding and content of the element under the mouse, and
 * the focus.
 *
 *   styles                       opens a window; close it to stop
 *   styles --frames N            opens a window, draws N frames and stops
 *   styles [--overlay] --screenshot FILE [X Y SECONDS [press | wheel DY]]
 *                                draws one frame to FILE and stops (PNG
 *                                when FILE ends in ".png", else BMP);
 *                                with --overlay, the debug overlay is on;
 *                                with X Y SECONDS, the pointer is at X, Y
 *                                and the transitions and animations ran for
 *                                SECONDS; with press, the primary button is
 *                                down there; with wheel DY, the wheel
 *                                scrolled DY px there
 */
#include "rakit_ui.h"
#include "rakit_ui_debug.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_sdl3_gpu.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_WIDTH 800
#define WINDOW_HEIGHT 544
/* The px that one notch of the mouse wheel scrolls. */
#define WHEEL_STEP 48.0f
/* The key that turns the debug overlay on and off. */
#define OVERLAY_KEY SDLK_F1

static void* allocate(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag) {
    (void)user_data;
    (void)tag;
    return SDL_aligned_alloc(alignment, size);
}

static void deallocate(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag) {
    (void)user_data;
    (void)size;
    (void)alignment;
    (void)tag;
    SDL_aligned_free(memory);
}

static void report(void* user_data, const rkui_diagnostic* diagnostic) {
    (void)user_data;
    SDL_Log("%s: %.*s:%u:%u: %.*s",
            diagnostic->severity == RKUI_SEVERITY_ERROR ? "error" : "warning",
            (int)diagnostic->file_length, diagnostic->file, diagnostic->line, diagnostic->column,
            (int)diagnostic->message_length, diagnostic->message);
}

/* Makes a context whose images and glyphs use `textures`, and loads
 * styles.html from the folder of the program. */
static rkui_context* create_ui(const rkui_texture_interface* textures) {
    rkui_context_desc desc;
    rkui_context* context = NULL;
    rkui_document document = 0;
    char* path = NULL;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.diagnostics.report = report;
    desc.index_size = 2;
    /* The most memory for panels that fade as one picture. */
    desc.group_memory_limit = (size_t)64 * 1024 * 1024;
    desc.textures = *textures;
    if (rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        return NULL;
    }
    if (SDL_asprintf(&path, "%sstyles.html", SDL_GetBasePath()) < 0 ||
        rkui_document_load(context, path, SDL_strlen(path), &document) != RKUI_OK) {
        SDL_Log("cannot load %s", path != NULL ? path : "styles.html");
        SDL_free(path);
        rkui_context_destroy(context);
        return NULL;
    }
    SDL_free(path);
    return context;
}

/* Runs one UI frame and records the copy and the draw into the command
 * buffer, with a dark clear color. */
static int draw_frame(rkui_context* context, rkui_sdl3_gpu_renderer* renderer,
                      SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target, Uint32 width,
                      Uint32 height, float delta_time) {
    rkui_draw_list draw_list;
    SDL_GPUColorTargetInfo color_target;
    SDL_GPURenderPass* pass;
    rkui_viewport viewport;
    SDL_memset(&draw_list, 0, sizeof(draw_list));
    draw_list.struct_size = sizeof(draw_list);
    /* The UI fills the target. The same size again does nothing, so each
     * frame can set it. */
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width;
    viewport.height = (float)height;
    if (rkui_set_viewport(context, &viewport) != RKUI_OK ||
        rkui_update(context, delta_time) != RKUI_OK ||
        rkui_render(context, &draw_list) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_upload(renderer, command_buffer, &draw_list) != RKUI_OK) {
        SDL_Log("cannot make the UI frame");
        return 0;
    }
    SDL_zero(color_target);
    color_target.texture = target;
    color_target.clear_color.r = 0.08f;
    color_target.clear_color.g = 0.09f;
    color_target.clear_color.b = 0.11f;
    color_target.clear_color.a = 1.0f;
    color_target.load_op = SDL_GPU_LOADOP_CLEAR;
    color_target.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(command_buffer, &color_target, 1, NULL);
    rkui_sdl3_gpu_renderer_draw(renderer, command_buffer, pass, width, height);
    SDL_EndGPURenderPass(pass);
    return 1;
}

/* The options of a screenshot: if the debug overlay is on, where the pointer
 * is, if the primary button is down, and how long the transitions run before
 * it. */
typedef struct hover_shot {
    int overlay;
    int active;
    int pressed;
    float wheel;
    float x;
    float y;
    float seconds;
} hover_shot;

/* Moves the pointer for a screenshot, presses the primary button when the
 * shot asks for it, and runs the transitions that the hover starts for the
 * time of the shot, in frames of 1/60 s. */
static int run_hover(rkui_context* context, const hover_shot* hover) {
    rkui_viewport viewport;
    uint32_t used = 0;
    float left;
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)WINDOW_WIDTH;
    viewport.height = (float)WINDOW_HEIGHT;
    if (rkui_set_viewport(context, &viewport) != RKUI_OK || rkui_update(context, 0.0f) != RKUI_OK ||
        rkui_pointer_move(context, hover->x, hover->y, &used) != RKUI_OK ||
        (hover->pressed &&
         rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, 1, &used) != RKUI_OK) ||
        (hover->wheel != 0.0f &&
         rkui_pointer_wheel(context, 0.0f, hover->wheel, &used) != RKUI_OK) ||
        rkui_update(context, 0.0f) != RKUI_OK) {
        return 0;
    }
    for (left = hover->seconds; left > 0.0f; left -= 1.0f / 60.0f) {
        if (rkui_update(context, left < 1.0f / 60.0f ? left : 1.0f / 60.0f) != RKUI_OK) {
            return 0;
        }
    }
    return 1;
}

/* Saves `surface` to `file`: PNG when the name ends in ".png", else BMP.
 * Gives 0 on failure. */
static int save_image(SDL_Surface* surface, const char* file) {
    const size_t length = SDL_strlen(file);
    if (length >= 4 && SDL_strcasecmp(file + length - 4, ".png") == 0) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
        return SDL_SavePNG(surface, file);
#else
        SDL_SetError("PNG files need SDL 3.4 or later");
        return 0;
#endif
    }
    return SDL_SaveBMP(surface, file);
}

/* Draws one frame to an offscreen texture and saves it to `file` (see
 * save_image). */
static int save_screenshot(SDL_GPUDevice* device, const char* file, const hover_shot* hover) {
    rkui_context* context = NULL;
    rkui_texture_interface textures;
    const SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const Uint32 pitch = WINDOW_WIDTH * 4;
    SDL_GPUTextureCreateInfo texture_info;
    SDL_GPUTransferBufferCreateInfo transfer_info;
    SDL_GPUTexture* texture;
    SDL_GPUTransferBuffer* transfer;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    SDL_GPUCommandBuffer* command_buffer;
    SDL_GPUCopyPass* copy_pass;
    SDL_GPUTextureRegion region;
    SDL_GPUTextureTransferInfo destination;
    SDL_GPUFence* fence;
    int ok = 0;

    SDL_zero(texture_info);
    texture_info.type = SDL_GPU_TEXTURETYPE_2D;
    texture_info.format = format;
    texture_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture_info.width = WINDOW_WIDTH;
    texture_info.height = WINDOW_HEIGHT;
    texture_info.layer_count_or_depth = 1;
    texture_info.num_levels = 1;
    texture = SDL_CreateGPUTexture(device, &texture_info);
    SDL_zero(transfer_info);
    transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer_info.size = pitch * WINDOW_HEIGHT;
    transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
    if (texture == NULL || transfer == NULL ||
        rkui_sdl3_gpu_renderer_create(device, format, &renderer) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &textures) != RKUI_OK) {
        SDL_Log("cannot make the GPU objects: %s", SDL_GetError());
        goto done;
    }
    context = create_ui(&textures);
    if (context == NULL ||
        (hover->overlay && rkui_set_debug_overlay(context, RKUI_DEBUG_OVERLAY_ALL) != RKUI_OK) ||
        (hover->active && !run_hover(context, hover))) {
        goto done;
    }
    command_buffer = SDL_AcquireGPUCommandBuffer(device);
    if (!draw_frame(context, renderer, command_buffer, texture, WINDOW_WIDTH, WINDOW_HEIGHT,
                    0.0f)) {
        SDL_CancelGPUCommandBuffer(command_buffer);
        goto done;
    }
    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    SDL_zero(region);
    region.texture = texture;
    region.w = WINDOW_WIDTH;
    region.h = WINDOW_HEIGHT;
    region.d = 1;
    SDL_zero(destination);
    destination.transfer_buffer = transfer;
    SDL_DownloadFromGPUTexture(copy_pass, &region, &destination);
    SDL_EndGPUCopyPass(copy_pass);
    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(command_buffer);
    if (fence != NULL) {
        void* pixels;
        SDL_WaitForGPUFences(device, true, &fence, 1);
        SDL_ReleaseGPUFence(device, fence);
        pixels = SDL_MapGPUTransferBuffer(device, transfer, false);
        if (pixels != NULL) {
            /* The bytes are R, G, B, A in memory: SDL names that ABGR8888 on
             * a little-endian machine and RGBA8888 on a big-endian one. */
            SDL_Surface* surface = SDL_CreateSurfaceFrom(
                WINDOW_WIDTH, WINDOW_HEIGHT, SDL_PIXELFORMAT_RGBA32, pixels, (int)pitch);
            ok = surface != NULL && save_image(surface, file);
            SDL_DestroySurface(surface);
            SDL_UnmapGPUTransferBuffer(device, transfer);
        }
    }
    if (!ok) {
        SDL_Log("cannot save %s: %s", file, SDL_GetError());
    }
done:
    /* The context uses the textures of the renderer: it goes first. */
    rkui_context_destroy(context);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return ok;
}

/* Shows the UI in a window. It stops after `frames` frames, or with `frames`
 * 0 when the window closes. */
static int run_window(SDL_GPUDevice* device, int frames) {
    SDL_Window* window;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    rkui_context* context = NULL;
    rkui_texture_interface textures;
    Uint64 start_ticks;
    Uint64 last_ticks;
    rkui_debug_overlay_flags overlay = 0;
    int running = 1;
    int drawn = 0;
    int ok = 1;

    window =
        SDL_CreateWindow("Rakit UI: styles", WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (window == NULL || !SDL_ClaimWindowForGPUDevice(device, window) ||
        rkui_sdl3_gpu_renderer_create(device, SDL_GetGPUSwapchainTextureFormat(device, window),
                                      &renderer) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &textures) != RKUI_OK ||
        (context = create_ui(&textures)) == NULL) {
        SDL_Log("cannot open the window: %s", SDL_GetError());
        rkui_sdl3_gpu_renderer_destroy(renderer);
        SDL_DestroyWindow(window);
        return 0;
    }
    start_ticks = SDL_GetTicksNS();
    last_ticks = start_ticks;
    while (running && ok) {
        SDL_Event event;
        SDL_GPUCommandBuffer* command_buffer;
        SDL_GPUTexture* swapchain = NULL;
        Uint32 width = 0;
        Uint32 height = 0;
        const Uint64 ticks = SDL_GetTicksNS();
        const float delta_time = (float)(ticks - last_ticks) / (float)SDL_NS_PER_SECOND;
        last_ticks = ticks;
        while (SDL_PollEvent(&event)) {
            uint32_t used = 0;
            if (event.type == SDL_EVENT_QUIT) {
                running = 0;
            } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
                /* The UI is in pixels of the swapchain; the mouse is in
                 * points of the window. */
                const float scale = SDL_GetWindowPixelDensity(window);
                rkui_pointer_move(context, event.motion.x * scale, event.motion.y * scale, &used);
            } else if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == OVERLAY_KEY &&
                       !event.key.repeat) {
                overlay = overlay == 0 ? RKUI_DEBUG_OVERLAY_ALL : 0;
                rkui_set_debug_overlay(context, overlay);
            } else if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
                rkui_pointer_leave(context, &used);
            } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                /* SDL gives a positive y for a turn away from the player,
                 * which moves the content down. */
                const float sign = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                rkui_pointer_wheel(context, event.wheel.x * sign * WHEEL_STEP,
                                   -event.wheel.y * sign * WHEEL_STEP, &used);
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                       event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                if (event.button.button == SDL_BUTTON_LEFT) {
                    rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY,
                                        event.type == SDL_EVENT_MOUSE_BUTTON_DOWN, &used);
                }
            }
        }
        command_buffer = SDL_AcquireGPUCommandBuffer(device);
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(command_buffer, window, &swapchain, &width,
                                                   &height)) {
            SDL_Log("cannot get the swapchain texture: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(command_buffer);
            ok = 0;
            break;
        }
        if (swapchain != NULL) {
            ok =
                draw_frame(context, renderer, command_buffer, swapchain, width, height, delta_time);
            ++drawn;
        }
        SDL_SubmitGPUCommandBuffer(command_buffer);
        if (frames > 0 && drawn >= frames) {
            running = 0;
        } else if (frames > 0 &&
                   ticks - start_ticks > (Uint64)(10 + frames / 10) * (Uint64)SDL_NS_PER_SECOND) {
            /* The window gets no swapchain texture, for example when it is
             * hidden: stop with an error after 10 s and 0.1 s for each frame
             * (60 frames take 1 s at 60 Hz). */
            SDL_Log("drew only %d of %d frames", drawn, frames);
            ok = 0;
        }
    }
    if (frames > 0) {
        SDL_Log("drew %d frames with the %s GPU driver", drawn, SDL_GetGPUDeviceDriver(device));
    }
    /* The context uses the textures of the renderer: it goes first. */
    rkui_context_destroy(context);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyWindow(window);
    return ok;
}

/* Reads the N of --frames: digits only, from 1 to 100000. Gives 0 for other
 * text. */
static int read_frames(const char* text) {
    char* end = NULL;
    long value;
    /* strtol also accepts spaces and a sign before the digits. */
    if (text[0] < '0' || text[0] > '9') {
        return 0;
    }
    value = SDL_strtol(text, &end, 10);
    if (*end != '\0' || value < 1 || value > 100000) {
        return 0;
    }
    return (int)value;
}

int main(int argc, char** argv) {
    const char* screenshot = NULL;
    const char* program = argv[0];
    hover_shot hover;
    SDL_GPUDevice* device;
    int frames = 0;
    int ok;
    SDL_zero(hover);
    if (argc == 3 && strcmp(argv[1], "--frames") == 0) {
        frames = read_frames(argv[2]);
        if (frames == 0) {
            SDL_Log("the frames must be from 1 to 100000");
            return 2;
        }
        argc = 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--overlay") == 0) {
        hover.overlay = 1;
        --argc;
        ++argv;
    }
    if ((argc == 3 || argc == 6 || (argc == 7 && strcmp(argv[6], "press") == 0) ||
         (argc == 8 && strcmp(argv[6], "wheel") == 0)) &&
        strcmp(argv[1], "--screenshot") == 0) {
        screenshot = argv[2];
        hover.pressed = argc == 7;
        hover.wheel = argc == 8 ? (float)SDL_atof(argv[7]) : 0.0f;
        if (argc >= 6) {
            hover.active = 1;
            hover.x = (float)SDL_atof(argv[3]);
            hover.y = (float)SDL_atof(argv[4]);
            hover.seconds = (float)SDL_atof(argv[5]);
        }
    } else if (argc != 1 || hover.overlay) {
        SDL_Log("usage: %s [--frames N | [--overlay] --screenshot FILE [X Y SECONDS [press | "
                "wheel DY]]]",
                program);
        return 2;
    }
    /* The GPU device needs the video subsystem, also with no window. */
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cannot start SDL: %s", SDL_GetError());
        return 1;
    }
    device =
        SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL, false, NULL);
    if (device == NULL) {
        SDL_Log("cannot make the GPU device: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    ok = screenshot != NULL ? save_screenshot(device, screenshot, &hover)
                            : run_window(device, frames);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return ok ? 0 : 1;
}
