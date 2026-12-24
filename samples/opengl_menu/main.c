/*
 * OpenGL menu: a game with its own OpenGL renderer that shows a Rakit UI menu
 * over its 3D scene.
 *
 * scene.c is the renderer of the game: boats on a sea, in plain OpenGL. The
 * menu is the page of the menu sample (menu.html), with a background that
 * lets the scene show, and with the same game side (menu_game.c). The OpenGL
 * backend of Rakit UI (rakit_ui_opengl.h) draws the menu in the context and
 * the framebuffer of the game.
 *
 * The mouse, the arrow keys, Tab, Enter and Escape use the menu.
 *
 *   opengl_menu                      opens a window; close it or choose Quit
 *                                    to stop
 *   opengl_menu --frames N           opens a window, draws N frames and stops
 *   opengl_menu --screenshot FILE    draws one frame to FILE and stops: PNG
 *                                    when FILE ends in ".png", else BMP
 *
 * Put "--es" first to use OpenGL ES 3.0 and not OpenGL 3.3. Put
 * "--time SECONDS" first (0 to 60) to draw the screenshot at that time.
 */
#include "menu_game.h"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_opengl.h"
#include "scene.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_opengl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 720

/* The menu page has a background of its own. These styles let the scene show,
 * a bit darker at the side of the buttons. */
static const char html_style[] = "background-color: transparent";
static const char body_style[] = "background-image: linear-gradient(to right, #0b1220d9, "
                                 "#0b122066 45%, #0b122000 75%)";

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

/* The OpenGL side of the program. */
typedef struct program {
    SDL_Window* window;
    SDL_GLContext gl;
    scene* game_scene;
    rkui_opengl_renderer* renderer;
    menu_game game;
} program;

/* Sets the style of the first element that matches `selector`. */
static int set_style(const menu_game* game, const char* selector, const char* style) {
    rkui_element element = 0;
    return rkui_document_query_selector(game->context, game->document, selector,
                                        SDL_strlen(selector), &element) == RKUI_OK &&
           rkui_element_set_attribute(game->context, element, "style", 5, style,
                                      SDL_strlen(style)) == RKUI_OK;
}

/* Makes a context that uses the textures of the renderer, attaches the game,
 * and loads menu.html from the folder of the program. */
static int create_ui(program* target) {
    menu_game* game = &target->game;
    rkui_context* context = NULL;
    rkui_context_desc desc;
    char* path = NULL;
    int ok;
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
    if (rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
        rkui_opengl_renderer_get_texture_interface(target->renderer, &desc.textures) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        return 0;
    }
    if (!menu_game_attach(game, context)) {
        SDL_Log("cannot attach the game");
        rkui_context_destroy(context);
        game->context = NULL;
        return 0;
    }
    ok = SDL_asprintf(&path, "%smenu.html", SDL_GetBasePath()) >= 0 &&
         rkui_document_load(context, path, SDL_strlen(path), &game->document) == RKUI_OK &&
         set_style(game, "html", html_style) && set_style(game, "body", body_style);
    if (!ok) {
        SDL_Log("cannot load %s", path != NULL ? path : "menu.html");
    }
    SDL_free(path);
    return ok;
}

static rkui_opengl_function get_function(const char* name) {
    return SDL_GL_GetProcAddress(name);
}

/* Destroys all parts that create_program made. The context of Rakit UI gives
 * its textures back to the renderer, so it goes first. */
static void destroy_program(program* target) {
    rkui_context_destroy(target->game.context);
    rkui_opengl_renderer_destroy(target->renderer);
    scene_destroy(target->game_scene);
    SDL_GL_DestroyContext(target->gl);
    SDL_DestroyWindow(target->window);
}

/* Makes the window with its OpenGL context, the scene and the menu. Gives 0
 * on failure: then call destroy_program too. */
static int create_program(program* target, int is_es, SDL_WindowFlags flags) {
    SDL_zerop(target);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                        is_es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, is_es ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    target->window = SDL_CreateWindow("Rakit UI: OpenGL menu", WINDOW_WIDTH, WINDOW_HEIGHT,
                                      SDL_WINDOW_OPENGL | flags);
    target->gl = target->window != NULL ? SDL_GL_CreateContext(target->window) : NULL;
    if (target->gl == NULL) {
        SDL_Log("cannot make the OpenGL window: %s", SDL_GetError());
        return 0;
    }
    SDL_GL_SetSwapInterval(1);
    target->game_scene = scene_create(is_es);
    if (target->game_scene == NULL) {
        SDL_Log("cannot make the scene");
        return 0;
    }
    if (rkui_opengl_renderer_create(get_function, &target->renderer) != RKUI_OK) {
        SDL_Log("cannot make the renderer of the UI");
        return 0;
    }
    target->game.log = log_line;
    menu_game_reset(&target->game, "en");
    return create_ui(target);
}

/* Runs an update of the UI, and the focus after a screen change. */
static int update(program* target, int width, int height, float delta_time) {
    menu_game* game = &target->game;
    rkui_viewport viewport;
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width;
    viewport.height = (float)height;
    return rkui_set_viewport(game->context, &viewport) == RKUI_OK &&
           rkui_update(game->context, delta_time) == RKUI_OK && menu_game_after_update(game);
}

/* Draws the scene and the UI over it into the current framebuffer. */
static int draw(program* target, int width, int height, float time) {
    rkui_draw_list draw_list;
    SDL_memset(&draw_list, 0, sizeof(draw_list));
    draw_list.struct_size = sizeof(draw_list);
    scene_draw(target->game_scene, width, height, time);
    if (rkui_render(target->game.context, &draw_list) != RKUI_OK ||
        rkui_opengl_renderer_upload(target->renderer, &draw_list) != RKUI_OK ||
        rkui_opengl_renderer_draw(target->renderer, (uint32_t)width, (uint32_t)height) != RKUI_OK) {
        SDL_Log("cannot draw the UI");
        return 0;
    }
    return 1;
}

/* Gives a key to the menu. */
static void handle_key(menu_game* game, const SDL_KeyboardEvent* event) {
    static const struct {
        SDL_Keycode key;
        rkui_nav_direction direction;
    } arrows[] = {
        {SDLK_UP, RKUI_NAV_UP},
        {SDLK_DOWN, RKUI_NAV_DOWN},
        {SDLK_LEFT, RKUI_NAV_LEFT},
        {SDLK_RIGHT, RKUI_NAV_RIGHT},
    };
    rkui_context* context = game->context;
    size_t i;
    if (event->key == SDLK_RETURN || event->key == SDLK_SPACE) {
        if (!event->repeat) {
            rkui_accept(context, event->down ? 1 : 0, NULL);
        }
        return;
    }
    if (!event->down) {
        return;
    }
    if (event->key == SDLK_ESCAPE) {
        menu_game_back(game);
    } else if (event->key == SDLK_TAB) {
        rkui_navigate(context,
                      (event->mod & SDL_KMOD_SHIFT) != 0 ? RKUI_NAV_PREVIOUS : RKUI_NAV_NEXT, NULL);
    }
    for (i = 0; i < SDL_arraysize(arrows); ++i) {
        if (event->key == arrows[i].key) {
            rkui_navigate(context, arrows[i].direction, NULL);
        }
    }
}

/* Gives the mouse and the keys of the window to the menu. The UI has pixels,
 * and SDL gives the mouse in window points. */
static void handle_event(program* target, const SDL_Event* event) {
    rkui_context* context = target->game.context;
    const float density = SDL_GetWindowPixelDensity(target->window);
    switch (event->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        handle_key(&target->game, &event->key);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        rkui_pointer_move(context, event->motion.x * density, event->motion.y * density, NULL);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button == SDL_BUTTON_LEFT) {
            rkui_pointer_move(context, event->button.x * density, event->button.y * density, NULL);
            rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, event->button.down ? 1 : 0,
                                NULL);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        rkui_pointer_wheel(context, 0.0f, event->wheel.y * -48.0f * density, NULL);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        rkui_pointer_leave(context, NULL);
        break;
    default:
        break;
    }
}

/* Shows the scene and the menu in the window. It stops after `frames` frames,
 * or with `frames` 0 when the window closes or the player chooses Quit. */
static int run_window(program* target, int frames) {
    const Uint64 start_ticks = SDL_GetTicksNS();
    Uint64 last_ticks = start_ticks;
    int running = 1;
    int drawn = 0;
    int ok = 1;
    while (running && ok) {
        const Uint64 ticks = SDL_GetTicksNS();
        const float delta_time = (float)(ticks - last_ticks) / (float)SDL_NS_PER_SECOND;
        const float time = (float)(ticks - start_ticks) / (float)SDL_NS_PER_SECOND;
        SDL_Event event;
        int width = 0;
        int height = 0;
        last_ticks = ticks;
        while (SDL_PollEvent(&event)) {
            handle_event(target, &event);
            if (event.type == SDL_EVENT_QUIT) {
                running = 0;
            }
        }
        SDL_GetWindowSizeInPixels(target->window, &width, &height);
        if (width > 0 && height > 0) {
            ok = update(target, width, height, delta_time) && draw(target, width, height, time);
        }
        SDL_GL_SwapWindow(target->window);
        ++drawn;
        if (target->game.quit || (frames > 0 && drawn >= frames)) {
            running = 0;
        }
    }
    if (frames > 0) {
        SDL_Log("drew %d frames", drawn);
    }
    return ok;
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

/* Reads the pixels of the back buffer of the window and saves them. */
static int save_window(int width, int height, const char* file) {
    typedef void(APIENTRY * read_pixels_function)(GLint x, GLint y, GLsizei width, GLsizei height,
                                                  GLenum format, GLenum type, void* pixels);
    const read_pixels_function read_pixels =
        (read_pixels_function)SDL_GL_GetProcAddress("glReadPixels");
    SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    int ok = 0;
    if (surface != NULL && read_pixels != NULL && surface->pitch == width * 4) {
        read_pixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);
        /* The first row of OpenGL is the lowest one. */
        ok = SDL_FlipSurface(surface, SDL_FLIP_VERTICAL) && save_image(surface, file);
    }
    SDL_DestroySurface(surface);
    if (!ok) {
        SDL_Log("cannot save %s: %s", file, SDL_GetError());
    }
    return ok;
}

/* Runs the UI to `time` in steps of 1/60 s, draws one frame and saves it. */
static int save_screenshot(program* target, float time, const char* file) {
    int width = 0;
    int height = 0;
    float left = time;
    int ok;
    SDL_GetWindowSizeInPixels(target->window, &width, &height);
    ok = update(target, width, height, 0.0f);
    for (; ok && left > 0.0f; left -= 1.0f / 60.0f) {
        ok = update(target, width, height, 1.0f / 60.0f);
    }
    return ok && draw(target, width, height, time) && save_window(width, height, file);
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
    program sample;
    double time = 0.0;
    int is_es = 0;
    int frames = 0;
    int ok;
    /* --es and --time come first. */
    while (argc >= 2 &&
           (strcmp(argv[1], "--es") == 0 || (argc >= 3 && strcmp(argv[1], "--time") == 0))) {
        int used = 1;
        if (strcmp(argv[1], "--es") == 0) {
            is_es = 1;
        } else {
            char* end = NULL;
            time = SDL_strtod(argv[2], &end);
            if (end == argv[2] || *end != '\0' || !(time >= 0.0 && time <= 60.0)) {
                SDL_Log("the time must be from 0 to 60");
                return 2;
            }
            used = 2;
        }
        argv[used] = argv[0];
        argv += used;
        argc -= used;
    }
    if (argc == 3 && strcmp(argv[1], "--frames") == 0) {
        frames = read_frames(argv[2]);
        if (frames == 0) {
            SDL_Log("the frames must be from 1 to 100000");
            return 2;
        }
    } else if (argc == 3 && strcmp(argv[1], "--screenshot") == 0) {
        screenshot = argv[2];
    } else if (argc != 1) {
        SDL_Log("usage: %s [--es] [--time SECONDS] [--frames N | --screenshot FILE]", argv[0]);
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cannot start SDL: %s", SDL_GetError());
        return 1;
    }
    ok = create_program(&sample, is_es,
                        screenshot != NULL ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE);
    if (ok) {
        ok = screenshot != NULL ? save_screenshot(&sample, (float)time, screenshot)
                                : run_window(&sample, frames);
    }
    destroy_program(&sample);
    SDL_Quit();
    return ok ? 0 : 1;
}
