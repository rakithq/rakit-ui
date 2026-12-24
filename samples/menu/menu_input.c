/*
 * The input of the menu samples: see menu_input.h.
 */
#include "menu_input.h"

#include <stdbool.h>
#include <stddef.h>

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

const char* const menu_input_directions[6] = {"up", "down", "left", "right", "next", "previous"};

void menu_input_navigate(rkui_context* context, rkui_nav_direction direction) {
    uint32_t used = 0;
    if (rkui_navigate(context, direction, &used) == RKUI_OK && !used) {
        SDL_Log("game: %s", menu_input_directions[direction]);
    }
}

/* Moves the focus when the left stick of `gamepad` points in a new
 * direction. */
static void handle_stick(rkui_context* context, SDL_JoystickID which, menu_input_stick* stick) {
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
    menu_input_navigate(context, direction);
}

/* Moves the focus again while the left stick is held. */
static void repeat_stick(rkui_context* context, menu_input_stick* stick, float delta_time) {
    if (!stick->held) {
        return;
    }
    stick->wait -= delta_time;
    if (stick->wait <= 0.0f) {
        /* One move per frame at most, also after a long frame. */
        stick->wait = REPEAT_INTERVAL;
        menu_input_navigate(context, stick->direction);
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
            menu_input_navigate(context, RKUI_NAV_UP);
        } else if (key == SDLK_DOWN) {
            menu_input_navigate(context, RKUI_NAV_DOWN);
        } else if (key == SDLK_LEFT) {
            menu_input_navigate(context, RKUI_NAV_LEFT);
        } else if (key == SDLK_RIGHT) {
            menu_input_navigate(context, RKUI_NAV_RIGHT);
        } else if (key == SDLK_TAB) {
            menu_input_navigate(context, (event->key.mod & SDL_KMOD_SHIFT) != 0 ? RKUI_NAV_PREVIOUS
                                                                                : RKUI_NAV_NEXT);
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
            menu_input_navigate(context, RKUI_NAV_UP);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
            menu_input_navigate(context, RKUI_NAV_DOWN);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) {
            menu_input_navigate(context, RKUI_NAV_LEFT);
        } else if (button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            menu_input_navigate(context, RKUI_NAV_RIGHT);
        }
        break;
    }
    default:
        break;
    }
}

void menu_input_handle_event(menu_input* input, menu_game* game, const SDL_Event* event) {
    rkui_context* context = game->context;
    menu_input_stick* stick = &input->stick;
    const float density = SDL_GetWindowPixelDensity(input->window);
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

void menu_input_open(menu_input* input, SDL_Window* window) {
    SDL_zerop(input);
    input->window = window;
    if (!SDL_StartTextInput(window)) {
        SDL_Log("cannot get typed text: %s", SDL_GetError());
    }
}

void menu_input_update(menu_input* input, menu_game* game, float delta_time) {
    repeat_stick(game->context, &input->stick, delta_time);
    if (game->fullscreen == input->fullscreen) {
        return;
    }
    if (SDL_SetWindowFullscreen(input->window, game->fullscreen)) {
        input->fullscreen = game->fullscreen;
    } else {
        SDL_Log("cannot change the window: %s", SDL_GetError());
        game->fullscreen = input->fullscreen;
    }
}
