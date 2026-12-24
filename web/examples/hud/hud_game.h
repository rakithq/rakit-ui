/*
 * The game side of the HUD example: the values of the "hud" model, and the
 * function that hud.html calls. A game changes these values in its own code.
 * On the page, sliders do it.
 */
#ifndef RAKIT_UI_WEB_HUD_GAME_H
#define RAKIT_UI_WEB_HUD_GAME_H

#include "rakit_ui.h"

#include <stdint.h>

/* The values that the "hud" model shows. The library reads them at each
 * rkui_update, so a new value needs no call. */
typedef struct hud_game {
    /* From 0 to 100. */
    int32_t health;
    int32_t ammo;
    int32_t score;
    /* The last result of percent(), as "72.0%". */
    char percent[32];
} hud_game;

/* Registers percent(), makes the "hud" model and binds the values of `game` to
 * it. `game` must stay valid as long as the context. Gives 0 on failure. */
int hud_game_attach(hud_game* game, rkui_context* context);

#endif
