/*
 * The web demo: the examples of the page on a WebGL 2 canvas, as WebAssembly.
 *
 * It is a small host of Rakit UI. It uses only the public C API, the OpenGL
 * backend and the game sides of the examples: the menu sample (menu_game.h) and
 * the HUD (hud_game.h). Each game side has its own data model, so one context
 * has both. The page (src/drawing.js) gives the files, the input, the values of
 * the HUD and the time, and gets the problems of the files. The page plays no
 * sounds, so there is no sound callback.
 *
 * The functions that the page calls give an rkui_result, or 1 when the UI used
 * the input.
 */
#include "hud_game.h"
#include "menu_game.h"
#include "rakit_ui.h"
#include "rakit_ui_opengl.h"

#include <GLES3/gl3.h>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The page has one demo, so its state is global. */
static rkui_opengl_renderer* renderer;
/* It also has the context and the document of the example that shows. */
static menu_game game;
static hud_game hud;
/* The HTML file of the example that shows. */
static char html_path[64];

/* ---- The functions of the page (demo_library.js) ---- */

/* Gives a copy of the file at `path`, which the caller frees, or NULL. */
extern void* page_copy_file(const char* path, size_t path_length, size_t* out_size);

/* Gives a problem of a file to the page. The texts have no zero at the end. */
extern void page_report(int is_error, const char* file, size_t file_length, uint32_t line,
                        uint32_t column, const char* text, size_t text_length);

/* Tells the page that the player chose Quit in the menu. */
extern void page_quit(void);

/* ---- The callbacks of the library ---- */

static void* allocate(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag) {
    (void)user_data;
    (void)tag;
    /* malloc gives this alignment already. */
    if (alignment <= _Alignof(max_align_t)) {
        return malloc(size);
    }
    /* aligned_alloc needs a size that is a multiple of the alignment. */
    if (size > SIZE_MAX - (alignment - 1)) {
        return NULL;
    }
    return aligned_alloc(alignment, (size + alignment - 1) & ~(alignment - 1));
}

static void deallocate(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag) {
    (void)user_data;
    (void)size;
    (void)alignment;
    (void)tag;
    free(memory);
}

static rkui_result load_file(void* user_data, const char* path, size_t path_length,
                             const void** out_data, size_t* out_size) {
    void* copy = page_copy_file(path, path_length, out_size);
    (void)user_data;
    if (copy == NULL) {
        return RKUI_ERROR_FILE_READ;
    }
    *out_data = copy;
    return RKUI_OK;
}

static void release_file(void* user_data, const void* data, size_t size) {
    (void)user_data;
    (void)size;
    free((void*)data);
}

static void report(void* user_data, const rkui_diagnostic* diagnostic) {
    (void)user_data;
    page_report(diagnostic->severity == RKUI_SEVERITY_ERROR, diagnostic->file,
                diagnostic->file_length, diagnostic->line, diagnostic->column, diagnostic->message,
                diagnostic->message_length);
}

static rkui_opengl_function get_gl_function(const char* name) {
    return (rkui_opengl_function)emscripten_webgl_get_proc_address(name);
}

/* ---- The functions for the page ---- */

/* Makes the renderer and the context of the library on the canvas of the
 * page. Gives RKUI_ERROR_VERSION_MISMATCH when the browser has no WebGL 2. */
EMSCRIPTEN_KEEPALIVE rkui_result demo_create(void) {
    EmscriptenWebGLContextAttributes attributes;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE webgl;
    rkui_context* context = NULL;
    rkui_context_desc desc;
    rkui_result result;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.alpha = 0;
    attributes.depth = 0;
    attributes.antialias = 0;
    webgl = emscripten_webgl_create_context("#canvas", &attributes);
    if (webgl <= 0 || emscripten_webgl_make_context_current(webgl) != EMSCRIPTEN_RESULT_SUCCESS) {
        return RKUI_ERROR_VERSION_MISMATCH;
    }
    result = rkui_opengl_renderer_create(get_gl_function, &renderer);
    if (result != RKUI_OK) {
        return result;
    }
    /* Only the UI draws on the canvas, so there is no state to put back. */
    rkui_opengl_renderer_set_state_saving(renderer, 0);
    memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.files.load = load_file;
    desc.files.release = release_file;
    desc.diagnostics.report = report;
    /* In WebGL 2, the index 65535 always starts a new shape. */
    desc.index_size = 4;
    /* The most memory for panels that fade as one picture. */
    desc.group_memory_limit = (size_t)64 * 1024 * 1024;
    desc.localization.lookup = menu_game_look_up_text;
    result = rkui_opengl_renderer_get_texture_interface(renderer, &desc.textures);
    if (result == RKUI_OK) {
        result = rkui_context_create(&desc, &context);
    }
    if (result != RKUI_OK) {
        return result;
    }
    menu_game_reset(&game, "en");
    return menu_game_attach(&game, context) && hud_game_attach(&hud, context)
               ? RKUI_OK
               : RKUI_ERROR_OUT_OF_MEMORY;
}

/* Starts a new game and loads the example with the HTML file `path` from the
 * files of the page. The values of the HUD stay. */
EMSCRIPTEN_KEEPALIVE rkui_result demo_start(const char* path) {
    rkui_context* context = game.context;
    const size_t length = strlen(path);
    rkui_result result;
    if (length >= sizeof(html_path)) {
        return RKUI_ERROR_INVALID_ARGUMENT;
    }
    memcpy(html_path, path, length + 1);
    result = rkui_document_unload(context, game.document);
    if (result != RKUI_OK) {
        return result;
    }
    menu_game_reset(&game, "en");
    game.context = context;
    result = rkui_set_language(context, game.language, strlen(game.language));
    if (result != RKUI_OK) {
        return result;
    }
    return rkui_document_load(context, html_path, length, &game.document);
}

/* Sets the values of the HUD, as the code of a game does. The next frame shows
 * them. */
EMSCRIPTEN_KEEPALIVE void demo_set_hud(int32_t health, int32_t ammo, int32_t score) {
    hud.health = health;
    hud.ammo = ammo;
    hud.score = score;
}

/* Loads the example and its style sheet again after a change of one of them, and
 * the game continues. When a file has an error, the old page stays.
 *
 * For a changed style sheet, rkui_file_changed with the path of that file is
 * enough to draw it. But then the library does not check the HTML file again,
 * and a change of the CSS can cause or correct a problem there, for example a
 * font-family with no font. */
EMSCRIPTEN_KEEPALIVE rkui_result demo_reload(void) {
    return rkui_file_changed(game.context, html_path, strlen(html_path));
}

/* Updates the UI, and draws it when it changed or when `must_draw` is not 0.
 * The canvas has `width` x `height` device pixels, and `pixel_ratio` of them
 * in one CSS px. */
EMSCRIPTEN_KEEPALIVE rkui_result demo_frame(uint32_t width, uint32_t height, float pixel_ratio,
                                            float delta_time, int must_draw) {
    rkui_viewport viewport;
    rkui_draw_list draw_list;
    rkui_result result;
    memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width / pixel_ratio;
    viewport.height = (float)height / pixel_ratio;
    viewport.pixel_ratio = pixel_ratio;
    result = rkui_set_viewport(game.context, &viewport);
    if (result == RKUI_OK) {
        result = rkui_update(game.context, delta_time);
    }
    if (result != RKUI_OK) {
        return result;
    }
    if (!menu_game_after_update(&game)) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    if (game.quit) {
        /* A page has no program to stop. */
        game.quit = false;
        page_quit();
    }
    memset(&draw_list, 0, sizeof(draw_list));
    draw_list.struct_size = sizeof(draw_list);
    result = rkui_render(game.context, &draw_list);
    if (result == RKUI_OK) {
        result = rkui_opengl_renderer_set_pixel_ratio(renderer, pixel_ratio);
    }
    if (result == RKUI_OK) {
        result = rkui_opengl_renderer_upload(renderer, &draw_list);
    }
    /* The browser keeps the last picture of the canvas. */
    if (result != RKUI_OK || (draw_list.changed == 0 && !must_draw)) {
        return result;
    }
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    return rkui_opengl_renderer_draw(renderer, width, height);
}

/* Gives the name and the version of the library, as "Rakit UI 0.6.0". */
EMSCRIPTEN_KEEPALIVE const char* demo_version(void) {
    return game.version;
}

/* ---- Input, in CSS px of the canvas ---- */

EMSCRIPTEN_KEEPALIVE void demo_pointer_move(float x, float y) {
    rkui_pointer_move(game.context, x, y, NULL);
}

EMSCRIPTEN_KEEPALIVE void demo_pointer_press(int pressed) {
    rkui_pointer_button(game.context, RKUI_POINTER_BUTTON_PRIMARY, pressed ? 1 : 0, NULL);
}

EMSCRIPTEN_KEEPALIVE void demo_pointer_leave(void) {
    rkui_pointer_leave(game.context, NULL);
}

EMSCRIPTEN_KEEPALIVE uint32_t demo_wheel(float x, float y) {
    uint32_t used = 0;
    rkui_pointer_wheel(game.context, x, y, &used);
    return used;
}

EMSCRIPTEN_KEEPALIVE uint32_t demo_edit_key(rkui_key_id key) {
    uint32_t used = 0;
    rkui_key(game.context, key, &used);
    return used;
}

EMSCRIPTEN_KEEPALIVE uint32_t demo_type(const char* text) {
    uint32_t used = 0;
    rkui_text_input(game.context, text, strlen(text), &used);
    return used;
}

EMSCRIPTEN_KEEPALIVE uint32_t demo_navigate(rkui_nav_direction direction) {
    uint32_t used = 0;
    rkui_navigate(game.context, direction, &used);
    return used;
}

EMSCRIPTEN_KEEPALIVE void demo_accept(int pressed) {
    rkui_accept(game.context, pressed ? 1 : 0, NULL);
}

EMSCRIPTEN_KEEPALIVE int demo_back(void) {
    return menu_game_back(&game);
}
