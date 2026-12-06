/*
 * Text: text.html with its fonts, drawn with the SDL3 GPU backend. The glyph
 * atlas uses the textures of the backend, so the program makes the renderer
 * before the context. The text stays sharp at 14, 32 and 96 px.
 *
 * The mouse moves over the menu buttons and clicks them. A click calls a
 * function of this program by the name in its data-on-click attribute, and
 * the function writes the call to the log.
 *
 *   text                                 opens a window; close it to stop
 *   text --screenshot FILE [X Y [press]] draws one frame to FILE (BMP) and
 *                                        stops; with X and Y, the pointer is
 *                                        there, and "press" holds the button
 */
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_sdl3_gpu.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_WIDTH 960
#define WINDOW_HEIGHT 640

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

/* Writes a call of a function from the UI to the log, for example
 * "start_game('new', 1)". */
static void log_call(void* user_data, const rkui_call* call) {
    char text[256];
    size_t length = 0;
    uint32_t index;
    (void)user_data;
    length += (size_t)SDL_snprintf(text, sizeof(text), "%.*s(", (int)call->name_length, call->name);
    for (index = 0; index < call->argument_count && length < sizeof(text); ++index) {
        const rkui_value* value = &call->arguments[index];
        const char* separator = index == 0 ? "" : ", ";
        if (value->type == RKUI_VALUE_NUMBER) {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s%g", separator,
                                           value->number);
        } else if (value->type == RKUI_VALUE_STRING) {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s'%.*s'",
                                           separator, (int)value->string_length, value->string);
        } else {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s%s", separator,
                                           value->boolean ? "true" : "false");
        }
    }
    SDL_Log("click: %s)", text);
}

/* Makes a context that uses the textures of `renderer`, registers the
 * functions of the menu, and loads text.html from the folder of the
 * program. */
static rkui_context* create_ui(rkui_sdl3_gpu_renderer* renderer) {
    rkui_context_desc desc;
    static const char* const functions[] = {"start_game", "load_game", "open_options", "quit_game"};
    rkui_context* context = NULL;
    rkui_document document = 0;
    char* path = NULL;
    size_t index;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.diagnostics.report = report;
    desc.index_size = 2;
    if (rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &desc.textures) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        return NULL;
    }
    for (index = 0; index < SDL_arraysize(functions); ++index) {
        if (rkui_register_function(context, functions[index], SDL_strlen(functions[index]),
                                   log_call, NULL) != RKUI_OK) {
            SDL_Log("cannot register %s", functions[index]);
            rkui_context_destroy(context);
            return NULL;
        }
    }
    if (SDL_asprintf(&path, "%stext.html", SDL_GetBasePath()) < 0 ||
        rkui_document_load(context, path, SDL_strlen(path), &document) != RKUI_OK) {
        SDL_Log("cannot load %s", path != NULL ? path : "text.html");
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

/* A place of the pointer for a screenshot, and if the primary button is
 * held there. */
typedef struct pointer_state {
    int has_pointer;
    float x;
    float y;
    int pressed;
} pointer_state;

/* Lays out the UI once, then moves the pointer and presses the button as
 * `pointer` says, so that the frame shows :hover and :active. */
static int apply_pointer(rkui_context* context, const pointer_state* pointer) {
    rkui_viewport viewport;
    if (!pointer->has_pointer) {
        return 1;
    }
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)WINDOW_WIDTH;
    viewport.height = (float)WINDOW_HEIGHT;
    return rkui_set_viewport(context, &viewport) == RKUI_OK &&
           rkui_update(context, 0.0f) == RKUI_OK &&
           rkui_pointer_move(context, pointer->x, pointer->y, NULL) == RKUI_OK &&
           (!pointer->pressed ||
            rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, 1, NULL) == RKUI_OK);
}

/* Draws one frame to an offscreen texture and saves it as a BMP file. */
static int save_screenshot(SDL_GPUDevice* device, const char* file, const pointer_state* pointer) {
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
    rkui_context* context = NULL;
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
        rkui_sdl3_gpu_renderer_create(device, format, &renderer) != RKUI_OK) {
        SDL_Log("cannot make the GPU objects: %s", SDL_GetError());
        goto done;
    }
    context = create_ui(renderer);
    if (context == NULL) {
        goto done;
    }
    if (!apply_pointer(context, pointer)) {
        SDL_Log("cannot move the pointer");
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
            ok = surface != NULL && SDL_SaveBMP(surface, file);
            SDL_DestroySurface(surface);
            SDL_UnmapGPUTransferBuffer(device, transfer);
        }
    }
    if (!ok) {
        SDL_Log("cannot save %s: %s", file, SDL_GetError());
    }
done:
    /* The context destroys its atlas textures through the renderer. */
    rkui_context_destroy(context);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
    return ok;
}

/* Gives the mouse events of the window to the UI. The UI has CSS px, which
 * are pixels of the swapchain, and SDL gives the mouse in window points. */
static void handle_event(rkui_context* context, SDL_Window* window, const SDL_Event* event) {
    const float density = SDL_GetWindowPixelDensity(window);
    switch (event->type) {
    case SDL_EVENT_MOUSE_MOTION:
        rkui_pointer_move(context, event->motion.x * density, event->motion.y * density, NULL);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        rkui_pointer_button_id button = RKUI_POINTER_BUTTON_PRIMARY;
        if (event->button.button == SDL_BUTTON_RIGHT) {
            button = RKUI_POINTER_BUTTON_SECONDARY;
        } else if (event->button.button == SDL_BUTTON_MIDDLE) {
            button = RKUI_POINTER_BUTTON_MIDDLE;
        } else if (event->button.button != SDL_BUTTON_LEFT) {
            break;
        }
        rkui_pointer_move(context, event->button.x * density, event->button.y * density, NULL);
        rkui_pointer_button(context, button, event->button.down ? 1 : 0, NULL);
        break;
    }
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        rkui_pointer_leave(context, NULL);
        break;
    default:
        break;
    }
}

/* Shows the UI in a window until the window closes. */
static int run_window(SDL_GPUDevice* device) {
    SDL_Window* window;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    rkui_context* context;
    Uint64 last_ticks;
    int running = 1;
    int ok = 1;

    window = SDL_CreateWindow("Rakit UI: text", WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (window == NULL || !SDL_ClaimWindowForGPUDevice(device, window) ||
        rkui_sdl3_gpu_renderer_create(device, SDL_GetGPUSwapchainTextureFormat(device, window),
                                      &renderer) != RKUI_OK) {
        SDL_Log("cannot open the window: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        return 0;
    }
    context = create_ui(renderer);
    if (context == NULL) {
        rkui_sdl3_gpu_renderer_destroy(renderer);
        SDL_ReleaseWindowFromGPUDevice(device, window);
        SDL_DestroyWindow(window);
        return 0;
    }
    last_ticks = SDL_GetTicksNS();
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
            handle_event(context, window, &event);
            if (event.type == SDL_EVENT_QUIT) {
                running = 0;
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
        }
        SDL_SubmitGPUCommandBuffer(command_buffer);
    }
    rkui_context_destroy(context);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyWindow(window);
    return ok;
}

int main(int argc, char** argv) {
    const char* screenshot = NULL;
    pointer_state pointer;
    SDL_GPUDevice* device;
    int ok;
    SDL_zero(pointer);
    if (argc >= 3 && argc <= 6 && argc != 4 && strcmp(argv[1], "--screenshot") == 0 &&
        (argc != 6 || strcmp(argv[5], "press") == 0)) {
        screenshot = argv[2];
        if (argc >= 5) {
            pointer.has_pointer = 1;
            pointer.x = (float)SDL_atof(argv[3]);
            pointer.y = (float)SDL_atof(argv[4]);
            pointer.pressed = argc == 6;
        }
    } else if (argc != 1) {
        SDL_Log("usage: %s [--screenshot FILE [X Y [press]]]", argv[0]);
        return 2;
    }
    /* The GPU device needs the video subsystem, also with no window. */
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cannot start SDL: %s", SDL_GetError());
        return 1;
    }
    device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, NULL);
    if (device == NULL) {
        SDL_Log("cannot make the GPU device: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    ok = screenshot != NULL ? save_screenshot(device, screenshot, &pointer) : run_window(device);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return ok ? 0 : 1;
}
