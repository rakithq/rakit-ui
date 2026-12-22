/*
 * Menu: the main menu and the settings screen of a game, from one HTML file
 * (menu.html) and one CSS file (menu.css), drawn with the SDL3 GPU backend.
 * The program uses only the C API of the library.
 *
 * menu_game.c has the game side: the "game" model with the values that the
 * screens show and the settings that the inputs change, the functions that
 * the buttons call, and the texts in English, Indonesian and German. This
 * file has the window, the input and the frame loop.
 *
 * The main menu has Play, Settings and Quit. Play shows a status text, Quit
 * stops the program. Settings shows the settings screen: three ranges, four
 * checkboxes, the player name and the language, in a panel that scrolls.
 * Back (the button, Escape or gamepad B) goes back to the main menu. After
 * a screen change, the first control of the new screen gets the focus.
 * The Fullscreen setting changes the window.
 *
 * The controls play sounds: menu.css gives a sound name to the hover,
 * focus, press, click, back and input events, and menu_sounds.c plays the
 * file of that name with SDL3 audio. In --screenshot mode the sounds only
 * go to the log, as "sound: EVENT NAME".
 *
 * The mouse moves over the buttons, clicks them and drags the ranges; the
 * wheel scrolls the panel. The keyboard and a gamepad move the focus: the
 * arrow keys, the d-pad and the left stick move it in a direction, Tab and
 * Shift+Tab in focus order. Enter, Space and A click the focused control;
 * left and right change a focused range. A focused text input takes the
 * typed text and the edit keys.
 *
 * The program reads its files through a desktop file watch, so a saved
 * menu.html or menu.css shows in the window at once (hot reload). The bound
 * values and the focus stay. A file with an error keeps the old screen, and
 * the log shows the error with its file, line and column.
 *
 *   menu           opens a window; close it or choose Quit to stop
 *   menu --frames N
 *                  opens a window, draws N frames and stops
 *   menu --screenshot FILE [STEP]...
 *                  runs the steps with no window and draws the last frame to
 *                  FILE (PNG when FILE ends in ".png", else BMP)
 *
 * The steps of --screenshot, each one followed by an update. Each update
 * also reads the saved files:
 *
 *   move X Y       moves the pointer to X, Y (CSS px)
 *   press, release presses or releases the primary button
 *   click X Y      moves the pointer, then presses and releases
 *   wheel DY       turns the wheel by DY px (positive: down)
 *   key KEY        up, down, left, right, next, previous, accept (a press
 *                  and a release), hold (a press only), back, end
 *   type TEXT      gives TEXT to a focused text input
 *   wait SECONDS   runs updates of 1/60 s for SECONDS of UI time, as fast
 *                  as it can
 *   sleep SECONDS  runs updates of 0 s for SECONDS of real time, one each
 *                  1/60 s, so that a file saved meanwhile shows
 *   shot FILE      draws the frame to FILE now (for a series of frames)
 *
 * Put "--language L" first to start in the language L: en (the default),
 * id or de. Put "--size W H" first to draw the screenshots at W x H.
 */
#include "menu_game.h"
#include "menu_sounds.h"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_sdl3_gpu.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 720

/* The size of the screenshots, from --size. */
static int shot_width = WINDOW_WIDTH;
static int shot_height = WINDOW_HEIGHT;

/* The first language of the texts, from --language. */
static const char* start_language = "en";

/* The left stick moves the focus when it is pushed this far, then again
 * after a delay, then at an interval while it is held, in seconds. It is
 * free again below the release distance, and it changes to the other axis
 * only when that axis is larger by the margin, so that noise near a
 * threshold or a diagonal does not move the focus. */
#define STICK_THRESHOLD 16000
#define STICK_RELEASE 12000
#define STICK_MARGIN 4000
#define REPEAT_DELAY 0.4f
#define REPEAT_INTERVAL 0.12f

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

static void log_line(void* user_data, const char* text) {
    (void)user_data;
    SDL_Log("%s", text);
}

/* The files of the UI: the watch that finds saved files and the path of
 * menu.html. The document of the game is 0 while menu.html does not load. */
static rkui_desktop_watch* file_watch = NULL;
static char* html_path = NULL;

/* Destroys the context, then the watch whose file interface it uses. */
static void destroy_ui(rkui_context* context) {
    rkui_context_destroy(context);
    rkui_desktop_watch_destroy(file_watch);
    file_watch = NULL;
    SDL_free(html_path);
    html_path = NULL;
}

/* Loads menu.html. Gives 0 when it does not load. */
static int load_menu(menu_game* game) {
    if (rkui_document_load(game->context, html_path, SDL_strlen(html_path), &game->document) !=
        RKUI_OK) {
        game->document = 0;
        SDL_Log("cannot load %s", html_path);
        return 0;
    }
    return 1;
}

/* Gives the saved files to the context. While menu.html does not load, a
 * saved file loads it again. */
static void reload_files(menu_game* game) {
    uint32_t changed = 0;
    if (rkui_desktop_watch_poll(file_watch, game->context, &changed) != RKUI_OK) {
        SDL_Log("a saved file has an error: the old screen stays");
        return;
    }
    if (changed == 0) {
        return;
    }
    if (game->document == 0) {
        if (load_menu(game)) {
            SDL_Log("loaded %s", html_path);
        }
        return;
    }
    SDL_Log("reloaded %u saved file(s)", (unsigned)changed);
}

/* Makes a context that uses the textures of `renderer`, the file interface
 * of a new watch and the sound callback of `sounds`, attaches the game, and
 * loads menu.html from the folder of the program. With `need_menu` 0, a
 * menu.html with an error gives an empty window that loads menu.html again
 * when it is saved. */
static rkui_context* create_ui(rkui_sdl3_gpu_renderer* renderer, menu_sounds* sounds,
                               menu_game* game, int need_menu) {
    rkui_context_desc desc;
    rkui_context* context = NULL;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.diagnostics.report = report;
    desc.index_size = 2;
    /* The most memory for panels that fade as one picture. */
    desc.group_memory_limit = (size_t)64 * 1024 * 1024;
    desc.localization.lookup = menu_game_look_up_text;
    desc.sounds = menu_sounds_callback(sounds);
    if (rkui_desktop_watch_create(&file_watch) != RKUI_OK ||
        rkui_desktop_watch_get_file_interface(file_watch, &desc.files) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &desc.textures) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        destroy_ui(context);
        return NULL;
    }
    if (!menu_game_attach(game, context)) {
        SDL_Log("cannot attach the game");
        destroy_ui(context);
        return NULL;
    }
    if (SDL_asprintf(&html_path, "%smenu.html", SDL_GetBasePath()) < 0) {
        html_path = NULL;
        destroy_ui(context);
        return NULL;
    }
    if (!load_menu(game) && need_menu) {
        destroy_ui(context);
        return NULL;
    }
    if (game->document == 0) {
        SDL_Log("save a fixed menu.html to load it");
    }
    return context;
}

/* Sets the viewport of the UI to a target of width x height pixels. The
 * same size again does nothing, so each frame can set it. */
static int set_viewport(rkui_context* context, Uint32 width, Uint32 height) {
    rkui_viewport viewport;
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width;
    viewport.height = (float)height;
    return rkui_set_viewport(context, &viewport) == RKUI_OK;
}

/* Gives the saved files to the context, then runs an update of the UI and
 * the focus after a screen change. */
static int update(menu_game* game, Uint32 width, Uint32 height, float delta_time) {
    reload_files(game);
    return set_viewport(game->context, width, height) &&
           rkui_update(game->context, delta_time) == RKUI_OK && menu_game_after_update(game);
}

/* Records the copy and the draw of the last update into the command buffer,
 * with a dark clear color. */
static int draw_frame(rkui_context* context, rkui_sdl3_gpu_renderer* renderer,
                      SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target, Uint32 width,
                      Uint32 height) {
    rkui_draw_list draw_list;
    SDL_GPUColorTargetInfo color_target;
    SDL_GPURenderPass* pass;
    SDL_memset(&draw_list, 0, sizeof(draw_list));
    draw_list.struct_size = sizeof(draw_list);
    if (rkui_render(context, &draw_list) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_upload(renderer, command_buffer, &draw_list) != RKUI_OK) {
        SDL_Log("cannot make the UI frame");
        return 0;
    }
    SDL_zero(color_target);
    color_target.texture = target;
    color_target.clear_color.r = 0.04f;
    color_target.clear_color.g = 0.07f;
    color_target.clear_color.b = 0.13f;
    color_target.clear_color.a = 1.0f;
    color_target.load_op = SDL_GPU_LOADOP_CLEAR;
    color_target.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(command_buffer, &color_target, 1, NULL);
    rkui_sdl3_gpu_renderer_draw(renderer, command_buffer, pass, width, height);
    SDL_EndGPURenderPass(pass);
    return 1;
}

/* The names of the directions, in the order of rkui_nav_direction. */
static const char* const direction_names[] = {"up", "down", "left", "right", "next", "previous"};

/* Moves the focus, and gives the event to the game when the UI does not use
 * it. */
static void navigate(rkui_context* context, rkui_nav_direction direction) {
    uint32_t used = 0;
    if (rkui_navigate(context, direction, &used) == RKUI_OK && !used) {
        SDL_Log("game: %s", direction_names[direction]);
    }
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

/* The GPU objects of the screenshots: an offscreen texture of the screenshot
 * size and a buffer to read it back. */
typedef struct offscreen {
    SDL_GPUDevice* device;
    SDL_GPUTexture* texture;
    SDL_GPUTransferBuffer* transfer;
    rkui_sdl3_gpu_renderer* renderer;
} offscreen;

/* Draws the last update to the offscreen texture and saves it to `file`
 * (see save_image). */
static int save_frame(const offscreen* target, rkui_context* context, const char* file) {
    const Uint32 width = (Uint32)shot_width;
    const Uint32 height = (Uint32)shot_height;
    const Uint32 pitch = width * 4;
    SDL_GPUCommandBuffer* command_buffer = SDL_AcquireGPUCommandBuffer(target->device);
    SDL_GPUCopyPass* copy_pass;
    SDL_GPUTextureRegion region;
    SDL_GPUTextureTransferInfo destination;
    SDL_GPUFence* fence;
    int ok = 0;
    if (!draw_frame(context, target->renderer, command_buffer, target->texture, width, height)) {
        SDL_CancelGPUCommandBuffer(command_buffer);
        return 0;
    }
    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    SDL_zero(region);
    region.texture = target->texture;
    region.w = width;
    region.h = height;
    region.d = 1;
    SDL_zero(destination);
    destination.transfer_buffer = target->transfer;
    SDL_DownloadFromGPUTexture(copy_pass, &region, &destination);
    SDL_EndGPUCopyPass(copy_pass);
    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(command_buffer);
    if (fence != NULL) {
        void* pixels;
        SDL_WaitForGPUFences(target->device, true, &fence, 1);
        SDL_ReleaseGPUFence(target->device, fence);
        pixels = SDL_MapGPUTransferBuffer(target->device, target->transfer, false);
        if (pixels != NULL) {
            /* The bytes are R, G, B, A in memory: SDL names that ABGR8888 on
             * a little-endian machine and RGBA8888 on a big-endian one. */
            SDL_Surface* surface = SDL_CreateSurfaceFrom(
                (int)width, (int)height, SDL_PIXELFORMAT_RGBA32, pixels, (int)pitch);
            ok = surface != NULL && save_image(surface, file);
            SDL_DestroySurface(surface);
            SDL_UnmapGPUTransferBuffer(target->device, target->transfer);
        }
    }
    if (!ok) {
        SDL_Log("cannot save %s: %s", file, SDL_GetError());
    }
    return ok;
}

/* Reads a number of a step. Gives 0 when the text is not a number. */
static int read_number(const char* text, float* out) {
    char* end = NULL;
    const double value = SDL_strtod(text, &end);
    if (end == text || *end != '\0') {
        return 0;
    }
    *out = (float)value;
    return 1;
}

/* Sends a key of a "key" step. Gives 0 for an unknown key. */
static int send_key(menu_game* game, const char* key) {
    size_t index;
    for (index = 0; index < SDL_arraysize(direction_names); ++index) {
        if (SDL_strcmp(key, direction_names[index]) == 0) {
            navigate(game->context, (rkui_nav_direction)index);
            return 1;
        }
    }
    if (SDL_strcmp(key, "accept") == 0) {
        return rkui_accept(game->context, 1, NULL) == RKUI_OK &&
               rkui_accept(game->context, 0, NULL) == RKUI_OK;
    }
    if (SDL_strcmp(key, "hold") == 0) {
        return rkui_accept(game->context, 1, NULL) == RKUI_OK;
    }
    if (SDL_strcmp(key, "back") == 0) {
        menu_game_back(game);
        return 1;
    }
    if (SDL_strcmp(key, "end") == 0) {
        return rkui_key(game->context, RKUI_KEY_END, NULL) == RKUI_OK;
    }
    return 0;
}

/* Runs the steps of --screenshot (see the top of this file), with an update
 * after each one. Gives the index of the first step that is not valid or
 * fails, or `count` when all ran. */
static int run_steps(const offscreen* target, menu_game* game, char** steps, int count) {
    const Uint32 width = (Uint32)shot_width;
    const Uint32 height = (Uint32)shot_height;
    int index = 0;
    while (index < count) {
        const char* step = steps[index];
        const int arguments = index + 1 < count ? count - index - 1 : 0;
        float x = 0.0f;
        float y = 0.0f;
        int ok = 0;
        int used = 1;
        if (SDL_strcmp(step, "move") == 0 || SDL_strcmp(step, "click") == 0) {
            used = 3;
            ok = arguments >= 2 && read_number(steps[index + 1], &x) &&
                 read_number(steps[index + 2], &y) &&
                 rkui_pointer_move(game->context, x, y, NULL) == RKUI_OK;
            if (ok && step[0] == 'c') {
                ok = rkui_pointer_button(game->context, RKUI_POINTER_BUTTON_PRIMARY, 1, NULL) ==
                         RKUI_OK &&
                     update(game, width, height, 0.0f) &&
                     rkui_pointer_button(game->context, RKUI_POINTER_BUTTON_PRIMARY, 0, NULL) ==
                         RKUI_OK;
            }
        } else if (SDL_strcmp(step, "press") == 0 || SDL_strcmp(step, "release") == 0) {
            ok = rkui_pointer_button(game->context, RKUI_POINTER_BUTTON_PRIMARY,
                                     step[0] == 'p' ? 1 : 0, NULL) == RKUI_OK;
        } else if (SDL_strcmp(step, "wheel") == 0) {
            used = 2;
            ok = arguments >= 1 && read_number(steps[index + 1], &y) &&
                 rkui_pointer_wheel(game->context, 0.0f, y, NULL) == RKUI_OK;
        } else if (SDL_strcmp(step, "key") == 0) {
            used = 2;
            ok = arguments >= 1 && send_key(game, steps[index + 1]);
        } else if (SDL_strcmp(step, "type") == 0) {
            used = 2;
            ok = arguments >= 1 && rkui_text_input(game->context, steps[index + 1],
                                                   SDL_strlen(steps[index + 1]), NULL) == RKUI_OK;
        } else if (SDL_strcmp(step, "wait") == 0) {
            used = 2;
            ok = arguments >= 1 && read_number(steps[index + 1], &x) && x >= 0.0f && x <= 60.0f;
            /* The last update of the wait runs after the step, as for the
             * other steps. */
            for (; ok && x > 1.0f / 60.0f; x -= 1.0f / 60.0f) {
                ok = update(game, width, height, 1.0f / 60.0f);
            }
        } else if (SDL_strcmp(step, "sleep") == 0) {
            used = 2;
            ok = arguments >= 1 && read_number(steps[index + 1], &x) && x >= 0.0f && x <= 60.0f;
            for (; ok && x > 0.0f; x -= 1.0f / 60.0f) {
                SDL_DelayNS(SDL_NS_PER_SECOND / 60);
                ok = update(game, width, height, 0.0f);
            }
        } else if (SDL_strcmp(step, "shot") == 0) {
            used = 2;
            ok = arguments >= 1 && save_frame(target, game->context, steps[index + 1]);
        }
        if (!ok ||
            !update(game, width, height, SDL_strcmp(step, "wait") == 0 ? 1.0f / 60.0f : 0.0f)) {
            return index;
        }
        index += used;
    }
    return count;
}

/* Runs the steps with no window and saves the last frame to `file`. */
static int save_screenshot(SDL_GPUDevice* device, const char* file, char** steps, int count) {
    const SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUTextureCreateInfo texture_info;
    SDL_GPUTransferBufferCreateInfo transfer_info;
    offscreen target;
    rkui_context* context = NULL;
    menu_game game;
    menu_sounds sounds;
    int ok = 0;
    int failed;

    SDL_zero(game);
    SDL_zero(sounds);
    game.log = log_line;
    menu_game_reset(&game, start_language);
    SDL_zero(target);
    target.device = device;
    SDL_zero(texture_info);
    texture_info.type = SDL_GPU_TEXTURETYPE_2D;
    texture_info.format = format;
    texture_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture_info.width = (Uint32)shot_width;
    texture_info.height = (Uint32)shot_height;
    texture_info.layer_count_or_depth = 1;
    texture_info.num_levels = 1;
    target.texture = SDL_CreateGPUTexture(device, &texture_info);
    SDL_zero(transfer_info);
    transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer_info.size = (Uint32)shot_width * 4 * (Uint32)shot_height;
    target.transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
    if (target.texture == NULL || target.transfer == NULL ||
        rkui_sdl3_gpu_renderer_create(device, format, &target.renderer) != RKUI_OK) {
        SDL_Log("cannot make the GPU objects: %s", SDL_GetError());
        goto done;
    }
    menu_sounds_open(&sounds, 0);
    context = create_ui(target.renderer, &sounds, &game, 1);
    if (context == NULL || !update(&game, (Uint32)shot_width, (Uint32)shot_height, 0.0f)) {
        goto done;
    }
    failed = run_steps(&target, &game, steps, count);
    if (failed != count) {
        SDL_Log("the step \"%s\" is not valid or fails", steps[failed]);
        goto done;
    }
    ok = save_frame(&target, context, file);
done:
    /* The context destroys its atlas textures through the renderer. */
    destroy_ui(context);
    menu_sounds_close(&sounds);
    rkui_sdl3_gpu_renderer_destroy(target.renderer);
    SDL_ReleaseGPUTransferBuffer(device, target.transfer);
    SDL_ReleaseGPUTexture(device, target.texture);
    return ok;
}

/* The direction of the left stick, for moves that repeat while it is held. */
typedef struct stick_state {
    int held;
    /* The gamepad that holds the stick. */
    SDL_JoystickID which;
    rkui_nav_direction direction;
    /* The time until the next move, in seconds. */
    float wait;
} stick_state;

/* Moves the focus when the left stick of `gamepad` points in a new
 * direction. */
static void handle_stick(rkui_context* context, SDL_JoystickID which, stick_state* stick) {
    SDL_Gamepad* gamepad = SDL_GetGamepadFromID(which);
    const int x = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX);
    const int y = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY);
    const int horizontal = SDL_abs(x) >= SDL_abs(y);
    const int distance = horizontal ? SDL_abs(x) : SDL_abs(y);
    rkui_nav_direction direction;
    if (stick->held && stick->which != which) {
        return;
    }
    if (distance < (stick->held ? STICK_RELEASE : STICK_THRESHOLD)) {
        stick->held = 0;
        return;
    }
    if (horizontal) {
        direction = x < 0 ? RKUI_NAV_LEFT : RKUI_NAV_RIGHT;
    } else {
        direction = y < 0 ? RKUI_NAV_UP : RKUI_NAV_DOWN;
    }
    if (stick->held) {
        /* How far the stick points in the held direction: 0 when it points
         * to the other side, so a flip from one side to the other changes
         * the direction. */
        int held_distance = stick->direction == RKUI_NAV_LEFT    ? -x
                            : stick->direction == RKUI_NAV_RIGHT ? x
                            : stick->direction == RKUI_NAV_UP    ? -y
                                                                 : y;
        if (held_distance < 0) {
            held_distance = 0;
        }
        if (stick->direction == direction || distance < held_distance + STICK_MARGIN) {
            return;
        }
    }
    stick->held = 1;
    stick->which = which;
    stick->direction = direction;
    stick->wait = REPEAT_DELAY;
    navigate(context, direction);
}

/* Moves the focus again while the left stick is held. */
static void repeat_stick(rkui_context* context, stick_state* stick, float delta_time) {
    if (!stick->held) {
        return;
    }
    stick->wait -= delta_time;
    if (stick->wait <= 0.0f) {
        /* One move per frame at most, also after a long frame. */
        stick->wait = REPEAT_INTERVAL;
        navigate(context, stick->direction);
    }
}

/* Gives a key that edits text to a focused text input first. Gives 1 when
 * the UI used it. */
static int edit_text(rkui_context* context, SDL_Keycode key) {
    static const struct {
        SDL_Keycode key;
        rkui_key_id id;
    } keys[] = {
        {SDLK_BACKSPACE, RKUI_KEY_BACKSPACE}, {SDLK_DELETE, RKUI_KEY_DELETE},
        {SDLK_LEFT, RKUI_KEY_LEFT},           {SDLK_RIGHT, RKUI_KEY_RIGHT},
        {SDLK_HOME, RKUI_KEY_HOME},           {SDLK_END, RKUI_KEY_END},
        {SDLK_RETURN, RKUI_KEY_ENTER},
    };
    size_t index;
    uint32_t used = 0;
    for (index = 0; index < SDL_arraysize(keys); ++index) {
        if (keys[index].key == key) {
            rkui_key(context, keys[index].id, &used);
        }
    }
    return used != 0;
}

/* Gives the keys and the buttons of a gamepad to the UI. */
static void handle_buttons(menu_game* game, const SDL_Event* event) {
    rkui_context* context = game->context;
    switch (event->type) {
    case SDL_EVENT_TEXT_INPUT:
        rkui_text_input(context, event->text.text, SDL_strlen(event->text.text), NULL);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const SDL_Keycode key = event->key.key;
        /* A focused text input takes the edit keys, also key repeats. */
        if (event->key.down && edit_text(context, key)) {
            break;
        }
        if (key == SDLK_RETURN || key == SDLK_SPACE) {
            if (!event->key.repeat) {
                rkui_accept(context, event->key.down ? 1 : 0, NULL);
            }
        } else if (!event->key.down) {
            break;
        } else if (key == SDLK_UP) {
            navigate(context, RKUI_NAV_UP);
        } else if (key == SDLK_DOWN) {
            navigate(context, RKUI_NAV_DOWN);
        } else if (key == SDLK_LEFT) {
            navigate(context, RKUI_NAV_LEFT);
        } else if (key == SDLK_RIGHT) {
            navigate(context, RKUI_NAV_RIGHT);
        } else if (key == SDLK_TAB) {
            navigate(context,
                     (event->key.mod & SDL_KMOD_SHIFT) != 0 ? RKUI_NAV_PREVIOUS : RKUI_NAV_NEXT);
        } else if ((key == SDLK_ESCAPE || key == SDLK_BACKSPACE) && !event->key.repeat) {
            menu_game_back(game);
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const Uint8 button = event->gbutton.button;
        if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
            rkui_accept(context, event->gbutton.down ? 1 : 0, NULL);
        } else if (!event->gbutton.down) {
            break;
        } else if (button == SDL_GAMEPAD_BUTTON_EAST) {
            menu_game_back(game);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_UP) {
            navigate(context, RKUI_NAV_UP);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
            navigate(context, RKUI_NAV_DOWN);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) {
            navigate(context, RKUI_NAV_LEFT);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            navigate(context, RKUI_NAV_RIGHT);
        }
        break;
    }
    default:
        break;
    }
}

/* Gives the mouse, keyboard and gamepad events of the window to the UI. The
 * UI has CSS px, which are pixels of the swapchain, and SDL gives the mouse
 * in window points. */
static void handle_event(menu_game* game, SDL_Window* window, const SDL_Event* event,
                         stick_state* stick) {
    rkui_context* context = game->context;
    const float density = SDL_GetWindowPixelDensity(window);
    handle_buttons(game, event);
    switch (event->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_OpenGamepad(event->gdevice.which) == NULL) {
            SDL_Log("cannot open the gamepad: %s", SDL_GetError());
        }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        SDL_CloseGamepad(SDL_GetGamepadFromID(event->gdevice.which));
        if (stick->which == event->gdevice.which) {
            stick->held = 0;
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX ||
            event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            handle_stick(context, event->gaxis.which, stick);
        }
        break;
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
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        /* The window can change without the setting, for example with a key
         * of the window manager: the checkbox follows the window. */
        game->fullscreen = event->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        rkui_pointer_leave(context, NULL);
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        /* SDL gives a positive y for a turn away from the player, which
         * moves the content down. One notch scrolls 48 px. */
        const float step = event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -48.0f : 48.0f;
        rkui_pointer_wheel(context, event->wheel.x * step * density,
                           -event->wheel.y * step * density, NULL);
        break;
    }
    default:
        break;
    }
}

/* Shows the UI in a window. It stops after `frames` frames, or with `frames`
 * 0 when the window closes or the player chooses Quit. */
static int run_window(SDL_GPUDevice* device, int frames) {
    SDL_Window* window;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    rkui_context* context;
    menu_game game;
    Uint64 start_ticks;
    Uint64 last_ticks;
    stick_state stick;
    menu_sounds sounds;
    bool fullscreen = false;
    int running = 1;
    int drawn = 0;
    int ok = 1;

    SDL_zero(stick);
    window = SDL_CreateWindow("Rakit UI: menu", WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (window == NULL || !SDL_ClaimWindowForGPUDevice(device, window) ||
        rkui_sdl3_gpu_renderer_create(device, SDL_GetGPUSwapchainTextureFormat(device, window),
                                      &renderer) != RKUI_OK) {
        SDL_Log("cannot open the window: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        return 0;
    }
    SDL_zero(game);
    game.log = log_line;
    menu_game_reset(&game, start_language);
    /* The text input of the settings gets the typed text. */
    SDL_StartTextInput(window);
    menu_sounds_open(&sounds, 1);
    context = create_ui(renderer, &sounds, &game, 0);
    if (context == NULL) {
        menu_sounds_close(&sounds);
        rkui_sdl3_gpu_renderer_destroy(renderer);
        SDL_ReleaseWindowFromGPUDevice(device, window);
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
            handle_event(&game, window, &event, &stick);
            if (event.type == SDL_EVENT_QUIT) {
                running = 0;
            }
        }
        repeat_stick(context, &stick, delta_time);
        if (game.fullscreen != fullscreen) {
            if (SDL_SetWindowFullscreen(window, game.fullscreen)) {
                fullscreen = game.fullscreen;
            } else {
                SDL_Log("cannot change the window: %s", SDL_GetError());
                game.fullscreen = fullscreen;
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
            ok = update(&game, width, height, delta_time) &&
                 draw_frame(context, renderer, command_buffer, swapchain, width, height);
            ++drawn;
        }
        SDL_SubmitGPUCommandBuffer(command_buffer);
        if (game.quit || (frames > 0 && drawn >= frames)) {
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
    destroy_ui(context);
    menu_sounds_close(&sounds);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyWindow(window);
    return ok;
}

/* Reads a whole number: digits only, from 1 to `limit`. Gives 0 for other
 * text. */
static int read_whole_number(const char* text, long limit) {
    char* end = NULL;
    long value;
    /* strtol also accepts spaces and a sign before the digits. */
    if (text[0] < '0' || text[0] > '9') {
        return 0;
    }
    value = SDL_strtol(text, &end, 10);
    if (*end != '\0' || value < 1 || value > limit) {
        return 0;
    }
    return (int)value;
}

int main(int argc, char** argv) {
    const char* screenshot = NULL;
    SDL_GPUDevice* device;
    int frames = 0;
    int ok;
    /* The language and the size come first. */
    while ((argc >= 3 && strcmp(argv[1], "--language") == 0) ||
           (argc >= 4 && strcmp(argv[1], "--size") == 0)) {
        int used = 2;
        if (strcmp(argv[1], "--language") == 0) {
            start_language = argv[2];
            if (strcmp(start_language, "en") != 0 && strcmp(start_language, "id") != 0 &&
                strcmp(start_language, "de") != 0) {
                SDL_Log("the language must be en, id or de");
                return 2;
            }
        } else {
            shot_width = read_whole_number(argv[2], 4096);
            shot_height = read_whole_number(argv[3], 4096);
            if (shot_width < 64 || shot_width > 4096 || shot_height < 64 || shot_height > 4096) {
                SDL_Log("the size must be from 64 to 4096");
                return 2;
            }
            used = 3;
        }
        argv[used] = argv[0];
        argv += used;
        argc -= used;
    }
    if (argc == 3 && strcmp(argv[1], "--frames") == 0) {
        frames = read_whole_number(argv[2], 100000);
        if (frames == 0) {
            SDL_Log("the frames must be from 1 to 100000");
            return 2;
        }
    } else if (argc >= 3 && strcmp(argv[1], "--screenshot") == 0) {
        screenshot = argv[2];
    } else if (argc != 1) {
        SDL_Log("usage: %s [--language L] [--frames N | [--size W H] --screenshot FILE [STEP]...]",
                argv[0]);
        return 2;
    }
    /* The GPU device needs the video subsystem, also with no window. */
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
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
    ok = screenshot != NULL ? save_screenshot(device, screenshot, argv + 3, argc - 3)
                            : run_window(device, frames);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return ok ? 0 : 1;
}
