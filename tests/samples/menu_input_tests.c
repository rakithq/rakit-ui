/*
 * Test of the input of the menu samples (samples/menu/menu_input.c): events of
 * SDL3 change menu.html. It runs next to the samples, with the video driver of
 * SDL3 that needs no display (see samples/CMakeLists.txt). It is in C, as the
 * samples.
 */
#include "menu_game.h"
#include "menu_input.h"
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stddef.h>
#include <stdint.h>

static int failures = 0;

#define CHECK(condition) check((condition) != 0, #condition, __LINE__)

static void check(int ok, const char* text, int line) {
    if (!ok) {
        ++failures;
        SDL_Log("%s:%d: check failed: %s", __FILE__, line, text);
    }
}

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

/* The test draws nothing, so all textures are the same handle. */
static rkui_result create_texture(void* user_data, uint32_t width, uint32_t height,
                                  rkui_texture_format format, uint64_t* out_texture) {
    (void)user_data;
    (void)width;
    (void)height;
    (void)format;
    *out_texture = 1;
    return RKUI_OK;
}

static void update_texture(void* user_data, uint64_t texture, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, const void* data, size_t row_pitch) {
    (void)user_data;
    (void)texture;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)data;
    (void)row_pitch;
}

static void destroy_texture(void* user_data, uint64_t texture) {
    (void)user_data;
    (void)texture;
}

/* The menu in a window. */
typedef struct program {
    SDL_Window* window;
    menu_game game;
    menu_input input;
} program;

/* One frame of the samples, of 1/60 s. */
static int frame(program* target) {
    menu_input_update(&target->input, &target->game, 1.0f / 60.0f);
    return rkui_update(target->game.context, 1.0f / 60.0f) == RKUI_OK &&
           menu_game_after_update(&target->game);
}

/* Loads menu.html from the folder of the program. Gives 0 on failure. */
static int open_program(program* target) {
    rkui_context_desc desc;
    rkui_context* context = NULL;
    rkui_viewport viewport;
    char* path = NULL;
    int ok;
    SDL_zerop(target);
    target->window = SDL_CreateWindow("test", 1280, 720, 0);
    SDL_zero(desc);
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.textures.create = create_texture;
    desc.textures.update = update_texture;
    desc.textures.destroy = destroy_texture;
    desc.localization.lookup = menu_game_look_up_text;
    if (target->window == NULL || rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        return 0;
    }
    SDL_zero(viewport);
    viewport.struct_size = sizeof(viewport);
    viewport.width = 1280.0f;
    viewport.height = 720.0f;
    menu_game_reset(&target->game, "en");
    ok = menu_game_attach(&target->game, context) &&
         rkui_set_viewport(context, &viewport) == RKUI_OK &&
         SDL_asprintf(&path, "%smenu.html", SDL_GetBasePath()) >= 0 &&
         rkui_document_load(context, path, SDL_strlen(path), &target->game.document) == RKUI_OK;
    SDL_free(path);
    menu_input_open(&target->input, target->window);
    return ok && frame(target);
}

/* The middle of the element `id` in px. Gives 0 when it has no box. */
static int find(const program* target, const char* id, float* x, float* y) {
    rkui_element element = 0;
    rkui_element_layout layout;
    SDL_zero(layout);
    layout.struct_size = sizeof(layout);
    if (rkui_document_find_element_by_id(target->game.context, target->game.document, id,
                                         SDL_strlen(id), &element) != RKUI_OK ||
        rkui_element_get_layout(target->game.context, element, &layout) != RKUI_OK ||
        !layout.has_box) {
        return 0;
    }
    *x = layout.border_box.x + layout.border_box.width * 0.5f;
    *y = layout.border_box.y + layout.border_box.height * 0.5f;
    return 1;
}

/* A click of the left mouse button on the element `id`, then a frame. */
static int click(program* target, const char* id) {
    SDL_Event event;
    SDL_zero(event);
    if (!find(target, id, &event.button.x, &event.button.y)) {
        return 0;
    }
    event.button.button = SDL_BUTTON_LEFT;
    event.button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.down = true;
    menu_input_handle_event(&target->input, &target->game, &event);
    event.button.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.down = false;
    menu_input_handle_event(&target->input, &target->game, &event);
    return frame(target);
}

/* Turns the wheel towards the player over the element `id`, then a frame. */
static int turn_wheel(program* target, const char* id) {
    SDL_Event event;
    SDL_zero(event);
    event.motion.type = SDL_EVENT_MOUSE_MOTION;
    if (!find(target, id, &event.motion.x, &event.motion.y)) {
        return 0;
    }
    menu_input_handle_event(&target->input, &target->game, &event);
    SDL_zero(event);
    event.wheel.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = -20.0f;
    menu_input_handle_event(&target->input, &target->game, &event);
    return frame(target);
}

/* A press and a release of a key, then a frame. */
static int press(program* target, SDL_Keycode key) {
    SDL_Event event;
    SDL_zero(event);
    event.key.key = key;
    event.key.type = SDL_EVENT_KEY_DOWN;
    event.key.down = true;
    menu_input_handle_event(&target->input, &target->game, &event);
    event.key.type = SDL_EVENT_KEY_UP;
    event.key.down = false;
    menu_input_handle_event(&target->input, &target->game, &event);
    return frame(target);
}

static int type(program* target, const char* text) {
    SDL_Event event;
    SDL_zero(event);
    event.text.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = text;
    menu_input_handle_event(&target->input, &target->game, &event);
    return frame(target);
}

/* The mouse opens the settings, and the keyboard changes the player name. */
static void test_player_name(program* target) {
    menu_game* game = &target->game;
    CHECK(SDL_TextInputActive(target->window));
    CHECK(click(target, "open-settings"));
    CHECK(SDL_strcmp(game->screen, "settings") == 0);
    CHECK(turn_wheel(target, "panel"));
    CHECK(click(target, "name"));
    CHECK(press(target, SDLK_END) && type(target, " 23"));
    CHECK(SDL_strcmp(game->player, "Player One 23") == 0);
    CHECK(press(target, SDLK_LEFT) && press(target, SDLK_BACKSPACE));
    CHECK(SDL_strcmp(game->player, "Player One 3") == 0);
    /* The Backspace key edits the text and does not go back. */
    CHECK(SDL_strcmp(game->screen, "settings") == 0);
    CHECK(press(target, SDLK_ESCAPE));
    CHECK(SDL_strcmp(game->screen, "main") == 0);
}

/* The Fullscreen setting changes the window. */
static void test_fullscreen(program* target) {
    CHECK((SDL_GetWindowFlags(target->window) & SDL_WINDOW_FULLSCREEN) == 0);
    target->game.fullscreen = true;
    CHECK(frame(target));
    CHECK((SDL_GetWindowFlags(target->window) & SDL_WINDOW_FULLSCREEN) != 0);
    target->game.fullscreen = false;
    CHECK(frame(target));
    CHECK((SDL_GetWindowFlags(target->window) & SDL_WINDOW_FULLSCREEN) == 0);
}

int main(int argc, char** argv) {
    program target;
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("cannot start SDL: %s", SDL_GetError());
        return 1;
    }
    if (open_program(&target)) {
        test_player_name(&target);
        test_fullscreen(&target);
    } else {
        SDL_Log("cannot open the menu");
        ++failures;
    }
    rkui_context_destroy(target.game.context);
    SDL_DestroyWindow(target.window);
    SDL_Quit();
    return failures == 0 ? 0 : 1;
}
