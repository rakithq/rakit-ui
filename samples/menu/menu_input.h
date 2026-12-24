/*
 * The input of the menu samples: it gives the mouse, the keyboard, the typed
 * text and the gamepads of SDL3 to the menu, and it changes the window for
 * the Fullscreen setting. The menu sample and the OpenGL menu sample use it.
 */
#pragma once

#include "menu_game.h"
#include "rakit_ui.h"

#include <SDL3/SDL.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The direction of the left stick, for moves that repeat while it is held. */
typedef struct menu_input_stick {
    int held;
    /* The gamepad that holds the stick. */
    SDL_JoystickID which;
    rkui_nav_direction direction;
    /* The time until the next move, in seconds. */
    float wait;
} menu_input_stick;

typedef struct menu_input {
    SDL_Window* window;
    /* True when the Fullscreen setting made the window fullscreen. */
    bool fullscreen;
    menu_input_stick stick;
} menu_input;

/* The names of the directions, in the order of rkui_nav_direction. */
extern const char* const menu_input_directions[6];

/* Starts the input of `window`, also the typed text for the text input of
 * the settings. For the gamepads, the program starts SDL with
 * SDL_INIT_GAMEPAD. */
void menu_input_open(menu_input* input, SDL_Window* window);

/* Gives an event of the window or of a gamepad to the menu. The UI has CSS
 * px, which are pixels of the window, and SDL gives the mouse in window
 * points. */
void menu_input_handle_event(menu_input* input, menu_game* game, const SDL_Event* event);

/* Call it once per frame after the events: it moves the focus again while the
 * left stick is held, and changes the window when the Fullscreen setting
 * changed. */
void menu_input_update(menu_input* input, menu_game* game, float delta_time);

/* Moves the focus, and gives the event to the game when the UI does not use
 * it. */
void menu_input_navigate(rkui_context* context, rkui_nav_direction direction);

#ifdef __cplusplus
}
#endif
