/*
 * The game side of the menu sample, with no SDL: the values of the "game"
 * model, the functions that menu.html calls, the texts in three languages
 * and the focus after a screen change. The sample program and the flow test
 * of the C API use it, so the test runs the code of the sample.
 */
#ifndef RAKIT_UI_SAMPLE_MENU_GAME_H
#define RAKIT_UI_SAMPLE_MENU_GAME_H

#include "rakit_ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The values that the "game" model shows, and the state of the menu. */
typedef struct menu_game {
    /* The screen that shows: "main" or "settings". */
    char screen[16];
    /* True after Play. */
    bool started;
    /* The version of the library, as "Rakit UI 0.1.0". */
    char version[32];
    /* The settings, which the inputs change. */
    char player[32];
    int32_t volume;
    int32_t music;
    int32_t effects;
    int32_t brightness;
    bool fullscreen;
    bool vsync;
    bool subtitles;
    bool vibration;
    /* The language of the texts: "en", "id" or "de". */
    char language[8];
    /* True after Quit: the program stops. */
    bool quit;
    /* Writes a line to the log of the program; NULL for no log. */
    void (*log)(void* user_data, const char* text);
    void* log_user_data;
    /* The context and the document of menu.html. The program sets the
     * document after the load; it stays the same after a reload. */
    rkui_context* context;
    rkui_document document;
    /* The id of the element that gets the focus after the next update, or
     * NULL. */
    const char* focus_id;
} menu_game;

/* Sets the values of a new game, with the texts in `language` (en, id or
 * de). Keeps the log function. */
void menu_game_reset(menu_game* game, const char* language);

/* Registers the functions of menu.html, makes the "game" model, binds the
 * values of `game` to it and sets the language. Gives 0 on failure. */
int menu_game_attach(menu_game* game, rkui_context* context);

/* The lookup function of the context (rkui_localization): the text of `key`
 * in `language`. The user data is not used. */
rkui_result menu_game_look_up_text(void* user_data, const char* key, size_t key_length,
                                   const char* language, size_t language_length,
                                   const char** out_text, size_t* out_text_length);

/* Call after each rkui_update. After a screen change, it gives the focus to
 * the first control of the new screen and updates again, so that the next
 * draw list shows the focus. Gives 0 on failure. */
int menu_game_after_update(menu_game* game);

/* Sends the back key or button. When the UI does not use it (no focus) on
 * the settings screen, it closes the settings. Gives 1 when it was used. */
int menu_game_back(menu_game* game);

#ifdef __cplusplus
}
#endif

#endif
