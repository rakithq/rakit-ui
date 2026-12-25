/*
 * The game side of the HUD example: see hud_game.h.
 */
#include "hud_game.h"

#include <stdio.h>
#include <string.h>

/* percent(value, max): gives a value as a part of its maximum, for example
 * "72.0%" for the width of a bar. A page cannot divide. */
static void percent(void* user_data, const rkui_call* call) {
    hud_game* game = (hud_game*)user_data;
    double part = 0.0;
    int length;
    if (call->argument_count != 2 || call->arguments[0].type != RKUI_VALUE_NUMBER ||
        call->arguments[1].type != RKUI_VALUE_NUMBER) {
        return;
    }
    if (call->arguments[1].number > 0.0) {
        part = 100.0 * call->arguments[0].number / call->arguments[1].number;
    }
    /* A bar cannot be more than full. This also keeps the text short. */
    if (!(part > 0.0)) {
        part = 0.0;
    } else if (part > 100.0) {
        part = 100.0;
    }
    length = snprintf(game->percent, sizeof(game->percent), "%.1f%%", part);
    call->result->type = RKUI_VALUE_STRING;
    call->result->string = game->percent;
    call->result->string_length = (size_t)length;
}

static int bind_number(rkui_context* context, rkui_model model, const char* name,
                       const int32_t* value) {
    rkui_binding binding;
    memset(&binding, 0, sizeof(binding));
    binding.struct_size = sizeof(binding);
    binding.type = RKUI_BINDING_INT32;
    binding.data = value;
    return rkui_model_bind(context, model, name, strlen(name), &binding) == RKUI_OK;
}

int hud_game_attach(hud_game* game, rkui_context* context) {
    rkui_model model = 0;
    return rkui_register_function(context, "percent", 7, percent, game) == RKUI_OK &&
           rkui_model_create(context, "hud", 3, &model) == RKUI_OK &&
           bind_number(context, model, "health", &game->health) &&
           bind_number(context, model, "ammo", &game->ammo) &&
           bind_number(context, model, "score", &game->score);
}
