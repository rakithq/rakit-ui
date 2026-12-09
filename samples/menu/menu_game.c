/*
 * The game side of the menu sample: see menu_game.h.
 */
#include "menu_game.h"

#include <stdio.h>
#include <string.h>

/* The text of each localization key in each language of the sample. A game
 * gets these texts from its own translation tools. */
static const struct {
    const char* key;
    const char* en;
    const char* id;
    const char* de;
} translations[] = {
    {"menu.player", "Player", "Pemain", "Spieler"},
    {"menu.play", "Play", "Main", "Spielen"},
    {"menu.settings", "Settings", "Pengaturan", "Einstellungen"},
    {"menu.quit", "Quit", "Keluar", "Beenden"},
    {"menu.starting", "Starting a new game...", "Memulai permainan baru...",
     "Neues Spiel startet..."},
    {"news.patch.title", "Patch 1.4", "Pembaruan 1.4", "Patch 1.4"},
    {"news.patch.text", "New boats, a photo mode and faster loading.",
     "Kapal baru, mode foto dan pemuatan lebih cepat.",
     "Neue Boote, ein Fotomodus und schnelleres Laden."},
    {"news.event.title", "Weekly event", "Acara mingguan", "Wochenevent"},
    {"news.event.text", "Win three harbor races to get the golden sail.",
     "Menangkan tiga balapan pelabuhan untuk mendapat layar emas.",
     "Gewinne drei Hafenrennen und hol dir das goldene Segel."},
    {"hint.select", "select", "pilih", "ausw\xC3\xA4hlen"},
    {"hint.change", "change", "ubah", "\xC3\xA4ndern"},
    {"hint.back", "back", "kembali",
     "zur\xC3\xBC"
     "ck"},
    {"settings.title", "Settings", "Pengaturan", "Einstellungen"},
    {"settings.back", "Back", "Kembali",
     "Zur\xC3\xBC"
     "ck"},
    {"settings.audio", "Audio", "Audio", "Audio"},
    {"settings.volume", "Volume", "Volume", "Lautst\xC3\xA4rke"},
    {"settings.music", "Music", "Musik", "Musik"},
    {"settings.effects", "Effects", "Efek", "Effekte"},
    {"settings.video", "Video", "Video", "Video"},
    {"settings.fullscreen", "Fullscreen", "Layar penuh", "Vollbild"},
    {"settings.vsync", "Vertical sync", "Sinkronisasi vertikal", "Vertikale Synchronisation"},
    {"settings.brightness", "Brightness", "Kecerahan", "Helligkeit"},
    {"settings.game", "Game", "Permainan", "Spiel"},
    {"settings.subtitles", "Subtitles", "Subtitel", "Untertitel"},
    {"settings.vibration", "Vibration", "Getaran", "Vibration"},
    {"settings.name", "Player name", "Nama pemain", "Spielername"},
    {"settings.language", "Language", "Bahasa", "Sprache"},
};

/* Copies `text` of `length` bytes into `buffer` of `size` bytes, cut to fit,
 * with a zero at the end. */
static void copy_text(char* buffer, size_t size, const char* text, size_t length) {
    if (length >= size) {
        length = size - 1;
    }
    memcpy(buffer, text, length);
    buffer[length] = '\0';
}

static void write_log(const menu_game* game, const char* text) {
    if (game->log != NULL) {
        game->log(game->log_user_data, text);
    }
}

void menu_game_reset(menu_game* game, const char* language) {
    void (*log)(void*, const char*) = game->log;
    void* log_user_data = game->log_user_data;
    const uint32_t version = rkui_get_version();
    memset(game, 0, sizeof(*game));
    game->log = log;
    game->log_user_data = log_user_data;
    copy_text(game->screen, sizeof(game->screen), "main", 4);
    snprintf(game->version, sizeof(game->version), "Rakit UI %u.%u.%u",
             (unsigned)RKUI_VERSION_GET_MAJOR(version), (unsigned)RKUI_VERSION_GET_MINOR(version),
             (unsigned)RKUI_VERSION_GET_PATCH(version));
    copy_text(game->player, sizeof(game->player), "Player One", 10);
    game->volume = 70;
    game->music = 50;
    game->effects = 80;
    game->brightness = 50;
    game->vsync = true;
    game->subtitles = true;
    copy_text(game->language, sizeof(game->language), language, strlen(language));
}

rkui_result menu_game_look_up_text(void* user_data, const char* key, size_t key_length,
                                   const char* language, size_t language_length,
                                   const char** out_text, size_t* out_text_length) {
    size_t index;
    (void)user_data;
    for (index = 0; index < sizeof(translations) / sizeof(translations[0]); ++index) {
        const char* text = translations[index].en;
        if (strlen(translations[index].key) != key_length ||
            memcmp(translations[index].key, key, key_length) != 0) {
            continue;
        }
        if (language_length == 2 && memcmp(language, "id", 2) == 0) {
            text = translations[index].id;
        } else if (language_length == 2 && memcmp(language, "de", 2) == 0) {
            text = translations[index].de;
        }
        *out_text = text;
        *out_text_length = strlen(text);
        return RKUI_OK;
    }
    return RKUI_ERROR_INVALID_ARGUMENT;
}

/* Shows `screen` from the next update, and gives the focus to the element
 * `focus_id` after that update. */
static void show_screen(menu_game* game, const char* screen, const char* focus_id) {
    char text[64];
    copy_text(game->screen, sizeof(game->screen), screen, strlen(screen));
    game->focus_id = focus_id;
    snprintf(text, sizeof(text), "screen: %s", screen);
    write_log(game, text);
}

/* play(): starts a new game. The sample only shows a status text. */
static void play(void* user_data, const rkui_call* call) {
    menu_game* game = (menu_game*)user_data;
    (void)call;
    game->started = true;
    write_log(game, "play: a new game starts");
}

/* open_settings(): shows the settings screen. */
static void open_settings(void* user_data, const rkui_call* call) {
    (void)call;
    show_screen((menu_game*)user_data, "settings", "volume");
}

/* close_settings(): goes back to the main menu, with the focus on the
 * Settings button. */
static void close_settings(void* user_data, const rkui_call* call) {
    (void)call;
    show_screen((menu_game*)user_data, "main", "open-settings");
}

/* quit(): stops the program. */
static void quit(void* user_data, const rkui_call* call) {
    menu_game* game = (menu_game*)user_data;
    (void)call;
    game->quit = true;
    write_log(game, "quit");
}

/* set_language(language): shows all texts in another language. */
static void set_language(void* user_data, const rkui_call* call) {
    menu_game* game = (menu_game*)user_data;
    char text[64];
    if (call->argument_count != 1 || call->arguments[0].type != RKUI_VALUE_STRING ||
        call->arguments[0].string_length >= sizeof(game->language)) {
        return;
    }
    copy_text(game->language, sizeof(game->language), call->arguments[0].string,
              call->arguments[0].string_length);
    if (rkui_set_language(game->context, game->language, strlen(game->language)) != RKUI_OK) {
        write_log(game, "cannot set the language");
        return;
    }
    snprintf(text, sizeof(text), "language: %s", game->language);
    write_log(game, text);
}

/* setting_changed(): a setting has its final value (a change event). The
 * inputs wrote the new value already. */
static void setting_changed(void* user_data, const rkui_call* call) {
    menu_game* game = (menu_game*)user_data;
    char text[160];
    (void)call;
    snprintf(text, sizeof(text),
             "settings: volume %d, music %d, effects %d, brightness %d, fullscreen %d, vsync %d, "
             "subtitles %d, vibration %d, name \"%s\"",
             (int)game->volume, (int)game->music, (int)game->effects, (int)game->brightness,
             (int)game->fullscreen, (int)game->vsync, (int)game->subtitles, (int)game->vibration,
             game->player);
    write_log(game, text);
}

/* Binds one value of `game` to `model`. */
static int bind_value(rkui_context* context, rkui_model model, const char* name,
                      rkui_binding_type type, void* data, size_t capacity, uint32_t flags) {
    rkui_binding binding;
    memset(&binding, 0, sizeof(binding));
    binding.struct_size = sizeof(binding);
    binding.type = type;
    binding.flags = flags;
    binding.data = data;
    binding.capacity = capacity;
    return rkui_model_bind(context, model, name, strlen(name), &binding) == RKUI_OK;
}

int menu_game_attach(menu_game* game, rkui_context* context) {
    static const struct {
        const char* name;
        rkui_function function;
    } functions[] = {
        {"play", play}, {"open_settings", open_settings}, {"close_settings", close_settings},
        {"quit", quit}, {"set_language", set_language},   {"setting_changed", setting_changed},
    };
    const uint32_t writable = RKUI_BINDING_WRITABLE;
    rkui_model model = 0;
    size_t index;
    int ok;
    game->context = context;
    for (index = 0; index < sizeof(functions) / sizeof(functions[0]); ++index) {
        if (rkui_register_function(context, functions[index].name, strlen(functions[index].name),
                                   functions[index].function, game) != RKUI_OK) {
            return 0;
        }
    }
    ok = rkui_model_create(context, "game", 4, &model) == RKUI_OK;
    ok = ok && bind_value(context, model, "screen", RKUI_BINDING_STRING, game->screen, 0, 0);
    ok = ok && bind_value(context, model, "started", RKUI_BINDING_BOOLEAN, &game->started, 0, 0);
    ok = ok && bind_value(context, model, "version", RKUI_BINDING_STRING, game->version, 0, 0);
    ok = ok && bind_value(context, model, "language", RKUI_BINDING_STRING, game->language, 0, 0);
    /* The settings inputs write these values. */
    ok = ok && bind_value(context, model, "player", RKUI_BINDING_STRING, game->player,
                          sizeof(game->player), writable);
    ok = ok && bind_value(context, model, "volume", RKUI_BINDING_INT32, &game->volume, 0, writable);
    ok = ok && bind_value(context, model, "music", RKUI_BINDING_INT32, &game->music, 0, writable);
    ok = ok &&
         bind_value(context, model, "effects", RKUI_BINDING_INT32, &game->effects, 0, writable);
    ok = ok && bind_value(context, model, "brightness", RKUI_BINDING_INT32, &game->brightness, 0,
                          writable);
    ok = ok && bind_value(context, model, "fullscreen", RKUI_BINDING_BOOLEAN, &game->fullscreen, 0,
                          writable);
    ok = ok && bind_value(context, model, "vsync", RKUI_BINDING_BOOLEAN, &game->vsync, 0, writable);
    ok = ok && bind_value(context, model, "subtitles", RKUI_BINDING_BOOLEAN, &game->subtitles, 0,
                          writable);
    ok = ok && bind_value(context, model, "vibration", RKUI_BINDING_BOOLEAN, &game->vibration, 0,
                          writable);
    return ok && rkui_set_language(context, game->language, strlen(game->language)) == RKUI_OK;
}

int menu_game_after_update(menu_game* game) {
    rkui_element element = 0;
    const char* focus_id = game->focus_id;
    if (focus_id == NULL) {
        return 1;
    }
    game->focus_id = NULL;
    /* An element that the new screen does not have (after an edit of
     * menu.html) gets no focus. */
    if (rkui_document_find_element_by_id(game->context, game->document, focus_id, strlen(focus_id),
                                         &element) != RKUI_OK ||
        element == 0) {
        return 1;
    }
    return rkui_set_focus(game->context, element) == RKUI_OK &&
           rkui_update(game->context, 0.0f) == RKUI_OK;
}

int menu_game_back(menu_game* game) {
    uint32_t used = 0;
    if (rkui_back(game->context, &used) != RKUI_OK) {
        return 0;
    }
    if (used == 0 && strcmp(game->screen, "settings") == 0) {
        show_screen(game, "main", "open-settings");
        used = 1;
    }
    return used != 0;
}
