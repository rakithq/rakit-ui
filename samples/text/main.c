/*
 * Text: text.html with its fonts, drawn with the SDL3 GPU backend. The glyph
 * atlas uses the textures of the backend, so the program makes the renderer
 * before the context. The text stays sharp at 14, 32 and 96 px.
 *
 * The mouse moves over the menu buttons and clicks them. A click calls a
 * function of this program by the name in its data-on-click attribute, and
 * the function writes the call to the log. The menu shows the values of the
 * "game" model of this program: the name of the player, the number of
 * games, and a list of save slots. The functions change these values, and
 * the next frame shows them. The menu buttons and the setting rows are
 * custom tags: text.html defines them once in a template.
 *
 * The program also changes the document from code, with the DOM functions:
 * a click listener on the level buttons writes the chosen level to the
 * status text and gives the button the class "chosen", and a focus listener
 * on the body writes each focus move to the log.
 *
 * The keyboard and a gamepad move the focus: the arrow keys, the d-pad and
 * the left stick move it in a direction, Tab and Shift+Tab in focus order.
 * Enter, Space and A click the focused button; Escape, Backspace and B go
 * back. An event that the UI does not use goes to the "game", which writes
 * it to the log.
 *
 * The texts of the menu and of the settings have data-l10n keys. The lookup
 * function of this program gives their texts in English, Indonesian and
 * German, and the Language buttons in the panel change the language with
 * rkui_set_language: the next frame shows all texts in the new language.
 * A level button changes the data-l10n key of the status text, so the
 * status text also follows the language.
 *
 * The settings in the panel are inputs with data-value: two checkboxes, a
 * range for the volume and a text input for the name of the player. A
 * change writes the value of the "game" model at once, so the greeting of
 * the menu shows the new name. Left and right change the focused range; in
 * the focused text input, the edit keys and the typed text change the name.
 *
 * The program reads its files through a desktop file watch, so a saved
 * text.html or text.css shows in the window at once (hot reload). The bound
 * values and the focus stay. A file with an error keeps the old screen, and
 * the log shows the error with its file, line and column. After a new
 * text.html, the program finds its elements and adds its listeners again.
 *
 *   text           opens a window; close it to stop
 *   text --frames N
 *                  opens a window, draws N frames and stops
 *   text --screenshot FILE [click X Y]... [X Y [press]] [--keys KEYS]
 *                  draws one frame to FILE and stops (PNG when FILE ends in
 *                  ".png", else BMP); each "click X Y"
 *                  clicks there first; with X and Y, the pointer is there,
 *                  and "press" holds the button; KEYS is a list such as
 *                  "down,down,hold" of up, down, left, right, next,
 *                  previous, accept (a press and a release), hold (a press
 *                  only) and back
 *
 * Put "--language L" first to start in the language L: en (the default),
 * id or de.
 *
 * Put "--scale S" first, with S from 1 to 8, to scale the UI up by S as a
 * game can do, for example in a zoom animation: the program multiplies the
 * positions of the draw list by S, and the library gives SDF glyphs for all
 * text (a bitmap text limit below 0), so the text stays sharp at each scale.
 * SDF glyphs get thin below about 12 device px, so the program does not
 * scale down. With --scale, the click and pointer places of --screenshot are
 * in px of the UI before the scale.
 */
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_sdl3_gpu.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define WINDOW_WIDTH 960
#define WINDOW_HEIGHT 720
#define MAX_SLOTS 4

/* The scale of the UI from --scale: 1 for no scale. */
static float ui_scale = 1.0f;

/* The first language of the texts, from --language. */
static const char* start_language = "en";

/* The copy of the draw list with scaled positions, for --scale. */
typedef struct scaled_list {
    rkui_vertex* vertices;
    uint32_t vertex_capacity;
    rkui_draw_command* commands;
    uint32_t command_capacity;
} scaled_list;

static scaled_list scaled_copy;
#define MAX_CLICKS 8

/* A save slot of the game. */
typedef struct save_slot {
    int32_t id;
    char name[32];
    double seconds;
} save_slot;

/* The values that the "game" model shows. */
typedef struct game_state {
    char player[32];
    /* The settings, which the inputs change. */
    bool subtitles;
    bool vibration;
    int32_t volume;
    int32_t plays;
    int32_t selected;
    int32_t slot_count;
    int32_t next_id;
    save_slot slots[MAX_SLOTS];
    /* The text of the last format_time result. */
    char time_text[16];
    /* The language of the texts: "en", "id" or "de". */
    char language[8];
    /* The context, the status text and the chosen level button, for the
     * listeners. */
    rkui_context* context;
    rkui_element status;
    rkui_element chosen;
    /* The body, whose handle stops after a new text.html. */
    rkui_element body;
} game_state;

static void reset_game(game_state* game) {
    SDL_memset(game, 0, sizeof(*game));
    SDL_strlcpy(game->player, "Player One", sizeof(game->player));
    SDL_strlcpy(game->language, start_language, sizeof(game->language));
    game->subtitles = true;
    game->volume = 70;
    game->selected = 1;
    game->next_id = 1;
    /* Two saves at the start, so that the list has items. */
    for (; game->slot_count < 2; ++game->slot_count) {
        save_slot* slot = &game->slots[game->slot_count];
        slot->id = game->next_id++;
        SDL_snprintf(slot->name, sizeof(slot->name), "Save %d", (int)slot->id);
        slot->seconds = 754.0 + 3600.0 * (double)game->slot_count;
    }
}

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

/* Writes a call of a function from the UI to the log, for example
 * "start_game('new', 1)" from a click or "go_back()" from the back key. */
static void log_call(void* user_data, const rkui_call* call) {
    char text[256];
    size_t length = 0;
    uint32_t index;
    (void)user_data;
    length += (size_t)SDL_snprintf(text, sizeof(text), "%.*s(", (int)call->name_length, call->name);
    for (index = 0; index < call->argument_count && length < sizeof(text); ++index) {
        const rkui_value* value = &call->arguments[index];
        const char* separator = index == 0 ? "" : ", ";
        if (value->type == RKUI_VALUE_NUMBER) {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s%g", separator,
                                           value->number);
        } else if (value->type == RKUI_VALUE_STRING) {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s'%.*s'",
                                           separator, (int)value->string_length, value->string);
        } else {
            length += (size_t)SDL_snprintf(text + length, sizeof(text) - length, "%s%s", separator,
                                           value->boolean ? "true" : "false");
        }
    }
    SDL_Log("call: %s)", text);
}

/* start_game(...): one more game. */
static void start_game(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    log_call(NULL, call);
    ++game->plays;
}

/* save_game(): adds a save slot, while the list has room. */
static void save_game(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    save_slot* slot;
    log_call(NULL, call);
    if (game->slot_count == MAX_SLOTS) {
        return;
    }
    slot = &game->slots[game->slot_count++];
    slot->id = game->next_id++;
    SDL_snprintf(slot->name, sizeof(slot->name), "Save %d", (int)slot->id);
    slot->seconds = 60.0 * (double)(game->plays + 1);
    game->selected = slot->id;
}

/* clear_saves(): removes all save slots. */
static void clear_saves(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    log_call(NULL, call);
    game->slot_count = 0;
    game->selected = 0;
}

/* select_slot(id): selects a save slot. */
static void select_slot(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    log_call(NULL, call);
    if (call->argument_count == 1 && call->arguments[0].type == RKUI_VALUE_NUMBER) {
        game->selected = (int32_t)call->arguments[0].number;
    }
}

/* The text of each localization key in each language of the program. A
 * game gets these texts from its own translation tools. */
static const struct {
    const char* key;
    const char* en;
    const char* id;
    const char* de;
} translations[] = {
    {"menu.hello", "Hello", "Halo", "Hallo"},
    {"menu.play", "Play", "Main", "Spielen"},
    {"menu.save", "Save game", "Simpan permainan", "Spiel speichern"},
    {"menu.clear", "Clear saves", "Hapus simpanan", "Spielst\xC3\xA4nde l\xC3\xB6schen"},
    {"menu.online", "Play online", "Main daring", "Online spielen"},
    {"menu.saves", "Saves", "Simpanan", "Spielst\xC3\xA4nde"},
    {"menu.no_saves", "No saves yet", "Belum ada simpanan", "Noch keine Spielst\xC3\xA4nde"},
    {"level.easy", "Easy", "Mudah", "Leicht"},
    {"level.normal", "Normal", "Normal", "Normal"},
    {"level.hard", "Hard", "Sulit", "Schwer"},
    {"status.choose", "Choose a level", "Pilih tingkat kesulitan", "W\xC3\xA4hle eine Stufe"},
    {"status.easy", "Level: Easy", "Tingkat: Mudah", "Stufe: Leicht"},
    {"status.normal", "Level: Normal", "Tingkat: Normal", "Stufe: Normal"},
    {"status.hard", "Level: Hard", "Tingkat: Sulit", "Stufe: Schwer"},
    {"settings.subtitles", "Subtitles", "Subtitel", "Untertitel"},
    {"settings.vibration", "Vibration", "Getaran", "Vibration"},
    {"settings.volume", "Volume", "Volume", "Lautst\xC3\xA4rke"},
    {"settings.name", "Name", "Nama", "Name"},
    {"settings.language", "Language", "Bahasa", "Sprache"},
};

/* The lookup function of the context: the text of `key` in `language`. */
static rkui_result look_up_text(void* user_data, const char* key, size_t key_length,
                                const char* language, size_t language_length, const char** out_text,
                                size_t* out_text_length) {
    size_t index;
    (void)user_data;
    for (index = 0; index < SDL_arraysize(translations); ++index) {
        const char* text = translations[index].en;
        if (SDL_strlen(translations[index].key) != key_length ||
            SDL_memcmp(translations[index].key, key, key_length) != 0) {
            continue;
        }
        if (language_length == 2 && SDL_memcmp(language, "id", 2) == 0) {
            text = translations[index].id;
        } else if (language_length == 2 && SDL_memcmp(language, "de", 2) == 0) {
            text = translations[index].de;
        }
        *out_text = text;
        *out_text_length = SDL_strlen(text);
        return RKUI_OK;
    }
    return RKUI_ERROR_INVALID_ARGUMENT;
}

/* set_language(language): shows all texts in another language. */
static void set_language(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    log_call(NULL, call);
    if (call->argument_count != 1 || call->arguments[0].type != RKUI_VALUE_STRING ||
        call->arguments[0].string_length >= sizeof(game->language)) {
        return;
    }
    SDL_memcpy(game->language, call->arguments[0].string, call->arguments[0].string_length);
    game->language[call->arguments[0].string_length] = '\0';
    if (rkui_set_language(game->context, game->language, SDL_strlen(game->language)) != RKUI_OK) {
        SDL_Log("cannot set the language %s", game->language);
    }
}

/* format_time(seconds): gives the time as "h:mm:ss" text for the bindings. */
static void format_time(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    int total = 0;
    if (call->argument_count == 1 && call->arguments[0].type == RKUI_VALUE_NUMBER) {
        total = (int)call->arguments[0].number;
    }
    SDL_snprintf(game->time_text, sizeof(game->time_text), "%d:%02d:%02d", total / 3600,
                 total / 60 % 60, total % 60);
    call->result->type = RKUI_VALUE_STRING;
    call->result->string = game->time_text;
    call->result->string_length = SDL_strlen(game->time_text);
}

static uint32_t slot_count(void* user_data) {
    return (uint32_t)((const game_state*)user_data)->slot_count;
}

/* Binds the values of one save slot for data-for. */
static void bind_slot(void* user_data, uint32_t index, rkui_item* item) {
    game_state* game = (game_state*)user_data;
    save_slot* slot = &game->slots[index];
    rkui_binding binding;
    SDL_memset(&binding, 0, sizeof(binding));
    binding.struct_size = sizeof(binding);
    binding.type = RKUI_BINDING_INT32;
    binding.data = &slot->id;
    rkui_item_bind(item, "id", 2, &binding);
    binding.type = RKUI_BINDING_STRING;
    binding.data = slot->name;
    rkui_item_bind(item, "name", 4, &binding);
    binding.type = RKUI_BINDING_DOUBLE;
    binding.data = &slot->seconds;
    rkui_item_bind(item, "seconds", 7, &binding);
}

/* Makes the "game" model and binds the values of `game` to it. */
static int bind_game(rkui_context* context, game_state* game) {
    rkui_model model = 0;
    rkui_binding binding;
    int ok = rkui_model_create(context, "game", 4, &model) == RKUI_OK;
    SDL_memset(&binding, 0, sizeof(binding));
    binding.struct_size = sizeof(binding);
    /* The settings inputs write these values. */
    binding.flags = RKUI_BINDING_WRITABLE;
    binding.type = RKUI_BINDING_STRING;
    binding.data = game->player;
    binding.capacity = sizeof(game->player);
    ok = ok && rkui_model_bind(context, model, "player", 6, &binding) == RKUI_OK;
    binding.type = RKUI_BINDING_BOOLEAN;
    binding.data = &game->subtitles;
    ok = ok && rkui_model_bind(context, model, "subtitles", 9, &binding) == RKUI_OK;
    binding.data = &game->vibration;
    ok = ok && rkui_model_bind(context, model, "vibration", 9, &binding) == RKUI_OK;
    binding.type = RKUI_BINDING_INT32;
    binding.data = &game->volume;
    ok = ok && rkui_model_bind(context, model, "volume", 6, &binding) == RKUI_OK;
    binding.flags = 0;
    binding.capacity = 0;
    binding.data = &game->plays;
    ok = ok && rkui_model_bind(context, model, "plays", 5, &binding) == RKUI_OK;
    binding.data = &game->selected;
    ok = ok && rkui_model_bind(context, model, "selected", 8, &binding) == RKUI_OK;
    binding.data = &game->slot_count;
    ok = ok && rkui_model_bind(context, model, "slot_count", 10, &binding) == RKUI_OK;
    binding.type = RKUI_BINDING_STRING;
    binding.data = game->language;
    ok = ok && rkui_model_bind(context, model, "language", 8, &binding) == RKUI_OK;
    binding.type = RKUI_BINDING_LIST;
    binding.data = NULL;
    binding.list.user_data = game;
    binding.list.count = slot_count;
    binding.list.bind_item = bind_slot;
    ok = ok && rkui_model_bind(context, model, "slots", 5, &binding) == RKUI_OK;
    return ok;
}

/* Gives the text of an element in `text`, or an empty text when it does
 * not fit. */
static void read_text(rkui_context* context, rkui_element element, char* text, size_t size) {
    size_t length = 0;
    text[0] = '\0';
    if (rkui_element_get_text(context, element, text, size - 1, &length) == RKUI_OK &&
        length < size) {
        text[length] = '\0';
    }
}

/* A click on a level button: the status text shows the level, and the
 * button gets the class "chosen" in place of the button before it. The
 * status text gets the key "status.easy" for the button with the key
 * "level.easy", so it shows the level in the language of the texts. */
static void choose_level(void* user_data, const rkui_event* event) {
    game_state* game = user_data;
    char key[32];
    char status[40];
    size_t length = 0;
    uint32_t found = 0;
    if (event->target == event->current_element) {
        return;
    }
    if (rkui_element_get_attribute(game->context, event->target, "data-l10n", 9, key,
                                   sizeof(key) - 1, &length, &found) != RKUI_OK ||
        found == 0 || length < 6 || length >= sizeof(key) || SDL_memcmp(key, "level.", 6) != 0) {
        return;
    }
    key[length] = '\0';
    SDL_snprintf(status, sizeof(status), "status.%s", key + 6);
    if (game->chosen != 0) {
        rkui_element_remove_class(game->context, game->chosen, "chosen", 6);
    }
    game->chosen = event->target;
    if (rkui_element_set_attribute(game->context, game->status, "data-l10n", 9, status,
                                   SDL_strlen(status)) != RKUI_OK ||
        rkui_element_add_class(game->context, game->chosen, "chosen", 6) != RKUI_OK) {
        SDL_Log("cannot show the level");
    }
}

/* A focus move: the log gets the text of the focused element. */
static void log_focus(void* user_data, const rkui_event* event) {
    const game_state* game = user_data;
    char text[64];
    read_text(game->context, event->target, text, sizeof(text));
    SDL_Log("focus: %s", text);
}

/* Finds the status text and the level buttons, and adds the listeners. */
static int listen_to_document(rkui_context* context, rkui_document document, game_state* game) {
    rkui_element levels = 0;
    rkui_listener listener = 0;
    game->context = context;
    return rkui_document_find_element_by_id(context, document, "status", 6, &game->status) ==
               RKUI_OK &&
           rkui_document_query_selector(context, document, ".levels", 7, &levels) == RKUI_OK &&
           rkui_document_query_selector(context, document, "body", 4, &game->body) == RKUI_OK &&
           levels != 0 && game->body != 0 &&
           rkui_element_add_listener(context, levels, RKUI_EVENT_CLICK, choose_level, game,
                                     &listener) == RKUI_OK &&
           rkui_element_add_listener(context, game->body, RKUI_EVENT_FOCUS, log_focus, game,
                                     &listener) == RKUI_OK;
}

/* The files of the UI: the watch that finds saved files, the path of
 * text.html and its document, which is 0 while text.html does not load. */
static rkui_desktop_watch* file_watch = NULL;
static char* html_path = NULL;
static rkui_document html_document = 0;

/* Destroys the context, then the watch whose file interface it uses. */
static void destroy_ui(rkui_context* context) {
    rkui_context_destroy(context);
    rkui_desktop_watch_destroy(file_watch);
    file_watch = NULL;
    SDL_free(html_path);
    html_path = NULL;
    html_document = 0;
}

/* Loads text.html and adds the listeners. Gives 0 when it does not load. */
static int load_menu(rkui_context* context, game_state* game) {
    if (rkui_document_load(context, html_path, SDL_strlen(html_path), &html_document) != RKUI_OK) {
        SDL_Log("cannot load %s", html_path);
        return 0;
    }
    if (!listen_to_document(context, html_document, game)) {
        SDL_Log("cannot add the listeners");
        return 0;
    }
    return 1;
}

/* Gives the saved files to the context. After a new text.html, the old
 * element handles stop, so the program finds its elements and adds its
 * listeners again. While text.html does not load, a saved file loads it
 * again. */
static void reload_files(rkui_context* context, game_state* game) {
    uint32_t changed = 0;
    size_t length = 0;
    const rkui_result result = rkui_desktop_watch_poll(file_watch, context, &changed);
    if (result != RKUI_OK) {
        SDL_Log("a saved file has an error: the old screen stays");
        return;
    }
    if (changed == 0) {
        return;
    }
    if (html_document == 0) {
        if (load_menu(context, game)) {
            SDL_Log("loaded %s", html_path);
        }
        return;
    }
    if (rkui_element_get_text(context, game->body, NULL, 0, &length) == RKUI_ERROR_INVALID_HANDLE) {
        game->chosen = 0;
        if (!listen_to_document(context, html_document, game)) {
            SDL_Log("cannot add the listeners");
        }
    }
    SDL_Log("reloaded %u saved file(s)", (unsigned)changed);
}

/* Makes a context that uses the textures of `renderer` and the file
 * interface of a new watch, registers the functions of the menu, binds the
 * values of `game`, and loads text.html from the folder of the program.
 * With `need_menu` 0, a text.html with an error gives an empty window that
 * loads text.html again when it is saved. */
static rkui_context* create_ui(rkui_sdl3_gpu_renderer* renderer, game_state* game, int need_menu) {
    rkui_context_desc desc;
    static const struct {
        const char* name;
        rkui_function function;
    } functions[] = {
        {"start_game", start_game},    {"save_game", save_game},       {"clear_saves", clear_saves},
        {"select_slot", select_slot},  {"format_time", format_time},   {"quit_game", log_call},
        {"set_level", log_call},       {"go_back", log_call},          {"play_online", log_call},
        {"setting_changed", log_call}, {"set_language", set_language},
    };
    rkui_context* context = NULL;
    size_t index;
    SDL_memset(&desc, 0, sizeof(desc));
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.diagnostics.report = report;
    desc.index_size = 2;
    desc.localization.user_data = game;
    desc.localization.lookup = look_up_text;
    if (rkui_desktop_watch_create(&file_watch) != RKUI_OK ||
        rkui_desktop_watch_get_file_interface(file_watch, &desc.files) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &desc.textures) != RKUI_OK ||
        rkui_context_create(&desc, &context) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        destroy_ui(context);
        return NULL;
    }
    for (index = 0; index < SDL_arraysize(functions); ++index) {
        if (rkui_register_function(context, functions[index].name,
                                   SDL_strlen(functions[index].name), functions[index].function,
                                   game) != RKUI_OK) {
            SDL_Log("cannot register %s", functions[index].name);
            destroy_ui(context);
            return NULL;
        }
    }
    if (rkui_set_language(context, game->language, SDL_strlen(game->language)) != RKUI_OK ||
        !bind_game(context, game)) {
        SDL_Log("cannot bind the game model");
        destroy_ui(context);
        return NULL;
    }
    if (SDL_asprintf(&html_path, "%stext.html", SDL_GetBasePath()) < 0) {
        html_path = NULL;
        destroy_ui(context);
        return NULL;
    }
    if (!load_menu(context, game)) {
        if (need_menu) {
            destroy_ui(context);
            return NULL;
        }
        html_document = 0;
        SDL_Log("save a fixed text.html to load it");
    }
    return context;
}

/* Sets the viewport of the UI for a target of width x height pixels: the
 * target size, or a smaller one with --scale. The same size again does
 * nothing, so each frame can set it. */
static int set_viewport(rkui_context* context, Uint32 width, Uint32 height) {
    rkui_viewport viewport;
    SDL_memset(&viewport, 0, sizeof(viewport));
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width / ui_scale;
    viewport.height = (float)height / ui_scale;
    viewport.bitmap_text_limit = ui_scale == 1.0f ? 0.0f : -1.0f;
    return rkui_set_viewport(context, &viewport) == RKUI_OK;
}

/* Copies `list` into `copy` with the positions and the scissor rectangles
 * multiplied by ui_scale. Gives 0 when there is no memory. */
static int scale_draw_list(const rkui_draw_list* list, scaled_list* copy, rkui_draw_list* out) {
    uint32_t index;
    if (list->vertex_count > copy->vertex_capacity) {
        rkui_vertex* vertices =
            SDL_realloc(copy->vertices, list->vertex_count * sizeof(rkui_vertex));
        if (vertices == NULL) {
            return 0;
        }
        copy->vertices = vertices;
        copy->vertex_capacity = list->vertex_count;
    }
    if (list->command_count > copy->command_capacity) {
        rkui_draw_command* commands =
            SDL_realloc(copy->commands, list->command_count * sizeof(rkui_draw_command));
        if (commands == NULL) {
            return 0;
        }
        copy->commands = commands;
        copy->command_capacity = list->command_count;
    }
    for (index = 0; index < list->vertex_count; ++index) {
        copy->vertices[index] = list->vertices[index];
        copy->vertices[index].x *= ui_scale;
        copy->vertices[index].y *= ui_scale;
    }
    for (index = 0; index < list->command_count; ++index) {
        copy->commands[index] = list->commands[index];
        copy->commands[index].scissor.x *= ui_scale;
        copy->commands[index].scissor.y *= ui_scale;
        copy->commands[index].scissor.width *= ui_scale;
        copy->commands[index].scissor.height *= ui_scale;
    }
    *out = *list;
    out->vertices = copy->vertices;
    out->commands = copy->commands;
    return 1;
}

/* Runs one UI frame and records the copy and the draw into the command
 * buffer, with a dark clear color. */
static int draw_frame(rkui_context* context, rkui_sdl3_gpu_renderer* renderer,
                      SDL_GPUCommandBuffer* command_buffer, SDL_GPUTexture* target, Uint32 width,
                      Uint32 height, float delta_time) {
    rkui_draw_list draw_list;
    rkui_draw_list drawn;
    SDL_GPUColorTargetInfo color_target;
    SDL_GPURenderPass* pass;
    SDL_memset(&draw_list, 0, sizeof(draw_list));
    draw_list.struct_size = sizeof(draw_list);
    /* The UI fills the target. */
    if (!set_viewport(context, width, height) || rkui_update(context, delta_time) != RKUI_OK ||
        rkui_render(context, &draw_list) != RKUI_OK) {
        SDL_Log("cannot make the UI frame");
        return 0;
    }
    drawn = draw_list;
    if (ui_scale != 1.0f && !scale_draw_list(&draw_list, &scaled_copy, &drawn)) {
        SDL_Log("cannot scale the UI frame");
        return 0;
    }
    if (rkui_sdl3_gpu_renderer_upload(renderer, command_buffer, &drawn) != RKUI_OK) {
        SDL_Log("cannot make the UI frame");
        return 0;
    }
    SDL_zero(color_target);
    color_target.texture = target;
    color_target.clear_color.r = 0.08f;
    color_target.clear_color.g = 0.09f;
    color_target.clear_color.b = 0.11f;
    color_target.clear_color.a = 1.0f;
    color_target.load_op = SDL_GPU_LOADOP_CLEAR;
    color_target.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(command_buffer, &color_target, 1, NULL);
    rkui_sdl3_gpu_renderer_draw(renderer, command_buffer, pass, width, height);
    SDL_EndGPURenderPass(pass);
    return 1;
}

/* The clicks before a screenshot, then a place of the pointer, and if the
 * primary button is held there. `keys` is the list of keys after the
 * pointer, or NULL. */
typedef struct pointer_state {
    int click_count;
    float click_x[MAX_CLICKS];
    float click_y[MAX_CLICKS];
    int has_pointer;
    float x;
    float y;
    int pressed;
    const char* keys;
} pointer_state;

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

/* Sends the back key, and gives it to the game when the UI does not use it. */
static void go_back(rkui_context* context) {
    uint32_t used = 0;
    if (rkui_back(context, &used) == RKUI_OK && !used) {
        SDL_Log("game: back");
    }
}

/* Sends the keys of a list such as "down,down,hold" (see the top of this
 * file), with an update after each key, as frames would do. */
static int apply_keys(rkui_context* context, const char* keys) {
    const char* key = keys;
    while (key != NULL && *key != '\0') {
        const char* end = SDL_strchr(key, ',');
        const size_t length = end != NULL ? (size_t)(end - key) : SDL_strlen(key);
        size_t index;
        int known = 0;
        for (index = 0; index < SDL_arraysize(direction_names); ++index) {
            if (SDL_strlen(direction_names[index]) == length &&
                SDL_strncmp(key, direction_names[index], length) == 0) {
                navigate(context, (rkui_nav_direction)index);
                known = 1;
            }
        }
        if (length == 6 && SDL_strncmp(key, "accept", length) == 0) {
            known = rkui_accept(context, 1, NULL) == RKUI_OK &&
                    rkui_accept(context, 0, NULL) == RKUI_OK;
        } else if (length == 4 && SDL_strncmp(key, "hold", length) == 0) {
            known = rkui_accept(context, 1, NULL) == RKUI_OK;
        } else if (length == 4 && SDL_strncmp(key, "back", length) == 0) {
            go_back(context);
            known = 1;
        }
        if (!known || rkui_update(context, 0.0f) != RKUI_OK) {
            SDL_Log("cannot send the key %.*s", (int)length, key);
            return 0;
        }
        key = end != NULL ? end + 1 : NULL;
    }
    return 1;
}

/* Lays out the UI, makes the clicks of `pointer` with an update after each
 * one, then moves the pointer, presses the button and sends the keys as
 * `pointer` says, so that the frame shows the new values, :hover, :active
 * and :focus. */
static int apply_pointer(rkui_context* context, const pointer_state* pointer) {
    int index;
    if (!set_viewport(context, WINDOW_WIDTH, WINDOW_HEIGHT) ||
        rkui_update(context, 0.0f) != RKUI_OK) {
        return 0;
    }
    for (index = 0; index < pointer->click_count; ++index) {
        if (rkui_pointer_move(context, pointer->click_x[index], pointer->click_y[index], NULL) !=
                RKUI_OK ||
            rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, 1, NULL) != RKUI_OK ||
            rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, 0, NULL) != RKUI_OK ||
            rkui_update(context, 0.0f) != RKUI_OK) {
            return 0;
        }
    }
    if (!pointer->has_pointer && pointer->click_count != 0 &&
        rkui_pointer_leave(context, NULL) != RKUI_OK) {
        return 0;
    }
    return (!pointer->has_pointer ||
            rkui_pointer_move(context, pointer->x, pointer->y, NULL) == RKUI_OK) &&
           (!pointer->pressed ||
            rkui_pointer_button(context, RKUI_POINTER_BUTTON_PRIMARY, 1, NULL) == RKUI_OK) &&
           apply_keys(context, pointer->keys);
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

/* Draws one frame to an offscreen texture and saves it to `file` (see
 * save_image). */
static int save_screenshot(SDL_GPUDevice* device, const char* file, const pointer_state* pointer) {
    const SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const Uint32 pitch = WINDOW_WIDTH * 4;
    SDL_GPUTextureCreateInfo texture_info;
    SDL_GPUTransferBufferCreateInfo transfer_info;
    SDL_GPUTexture* texture;
    SDL_GPUTransferBuffer* transfer;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    SDL_GPUCommandBuffer* command_buffer;
    SDL_GPUCopyPass* copy_pass;
    SDL_GPUTextureRegion region;
    SDL_GPUTextureTransferInfo destination;
    SDL_GPUFence* fence;
    rkui_context* context = NULL;
    game_state game;
    int ok = 0;

    reset_game(&game);
    SDL_zero(texture_info);
    texture_info.type = SDL_GPU_TEXTURETYPE_2D;
    texture_info.format = format;
    texture_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture_info.width = WINDOW_WIDTH;
    texture_info.height = WINDOW_HEIGHT;
    texture_info.layer_count_or_depth = 1;
    texture_info.num_levels = 1;
    texture = SDL_CreateGPUTexture(device, &texture_info);
    SDL_zero(transfer_info);
    transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer_info.size = pitch * WINDOW_HEIGHT;
    transfer = SDL_CreateGPUTransferBuffer(device, &transfer_info);
    if (texture == NULL || transfer == NULL ||
        rkui_sdl3_gpu_renderer_create(device, format, &renderer) != RKUI_OK) {
        SDL_Log("cannot make the GPU objects: %s", SDL_GetError());
        goto done;
    }
    context = create_ui(renderer, &game, 1);
    if (context == NULL) {
        goto done;
    }
    if (!apply_pointer(context, pointer)) {
        SDL_Log("cannot move the pointer or send the keys");
        goto done;
    }
    command_buffer = SDL_AcquireGPUCommandBuffer(device);
    if (!draw_frame(context, renderer, command_buffer, texture, WINDOW_WIDTH, WINDOW_HEIGHT,
                    0.0f)) {
        SDL_CancelGPUCommandBuffer(command_buffer);
        goto done;
    }
    copy_pass = SDL_BeginGPUCopyPass(command_buffer);
    SDL_zero(region);
    region.texture = texture;
    region.w = WINDOW_WIDTH;
    region.h = WINDOW_HEIGHT;
    region.d = 1;
    SDL_zero(destination);
    destination.transfer_buffer = transfer;
    SDL_DownloadFromGPUTexture(copy_pass, &region, &destination);
    SDL_EndGPUCopyPass(copy_pass);
    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(command_buffer);
    if (fence != NULL) {
        void* pixels;
        SDL_WaitForGPUFences(device, true, &fence, 1);
        SDL_ReleaseGPUFence(device, fence);
        pixels = SDL_MapGPUTransferBuffer(device, transfer, false);
        if (pixels != NULL) {
            /* The bytes are R, G, B, A in memory: SDL names that ABGR8888 on
             * a little-endian machine and RGBA8888 on a big-endian one. */
            SDL_Surface* surface = SDL_CreateSurfaceFrom(
                WINDOW_WIDTH, WINDOW_HEIGHT, SDL_PIXELFORMAT_RGBA32, pixels, (int)pitch);
            ok = surface != NULL && save_image(surface, file);
            SDL_DestroySurface(surface);
            SDL_UnmapGPUTransferBuffer(device, transfer);
        }
    }
    if (!ok) {
        SDL_Log("cannot save %s: %s", file, SDL_GetError());
    }
done:
    /* The context destroys its atlas textures through the renderer. */
    destroy_ui(context);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    SDL_ReleaseGPUTexture(device, texture);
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
static void handle_buttons(rkui_context* context, const SDL_Event* event) {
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
            go_back(context);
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
            go_back(context);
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
static void handle_event(rkui_context* context, SDL_Window* window, const SDL_Event* event,
                         stick_state* stick) {
    const float density = SDL_GetWindowPixelDensity(window) / ui_scale;
    handle_buttons(context, event);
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
 * 0 when the window closes. */
static int run_window(SDL_GPUDevice* device, int frames) {
    SDL_Window* window;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    rkui_context* context;
    game_state game;
    Uint64 start_ticks;
    Uint64 last_ticks;
    stick_state stick;
    int running = 1;
    int drawn = 0;
    int ok = 1;

    SDL_zero(stick);
    window = SDL_CreateWindow("Rakit UI: text", WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE);
    if (window == NULL || !SDL_ClaimWindowForGPUDevice(device, window) ||
        rkui_sdl3_gpu_renderer_create(device, SDL_GetGPUSwapchainTextureFormat(device, window),
                                      &renderer) != RKUI_OK) {
        SDL_Log("cannot open the window: %s", SDL_GetError());
        SDL_DestroyWindow(window);
        return 0;
    }
    reset_game(&game);
    /* The text inputs of the settings get the typed text. */
    SDL_StartTextInput(window);
    context = create_ui(renderer, &game, 0);
    if (context == NULL) {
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
            handle_event(context, window, &event, &stick);
            if (event.type == SDL_EVENT_QUIT) {
                running = 0;
            }
        }
        repeat_stick(context, &stick, delta_time);
        reload_files(context, &game);
        command_buffer = SDL_AcquireGPUCommandBuffer(device);
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(command_buffer, window, &swapchain, &width,
                                                   &height)) {
            SDL_Log("cannot get the swapchain texture: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(command_buffer);
            ok = 0;
            break;
        }
        if (swapchain != NULL) {
            ok =
                draw_frame(context, renderer, command_buffer, swapchain, width, height, delta_time);
            ++drawn;
        }
        SDL_SubmitGPUCommandBuffer(command_buffer);
        if (frames > 0 && drawn >= frames) {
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
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyWindow(window);
    return ok;
}

/* Reads the arguments after --screenshot FILE into `pointer`. Gives 0 when
 * they are not valid. */
static int read_pointer(int argc, char** argv, pointer_state* pointer) {
    int index = 3;
    while (index + 2 < argc && strcmp(argv[index], "click") == 0) {
        if (pointer->click_count == MAX_CLICKS) {
            return 0;
        }
        pointer->click_x[pointer->click_count] = (float)SDL_atof(argv[index + 1]);
        pointer->click_y[pointer->click_count] = (float)SDL_atof(argv[index + 2]);
        ++pointer->click_count;
        index += 3;
    }
    if (index == argc) {
        return 1;
    }
    if (index + 2 > argc || (index + 3 == argc && strcmp(argv[index + 2], "press") != 0) ||
        index + 3 < argc) {
        return 0;
    }
    pointer->has_pointer = 1;
    pointer->x = (float)SDL_atof(argv[index]);
    pointer->y = (float)SDL_atof(argv[index + 1]);
    pointer->pressed = index + 3 == argc;
    return 1;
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
    pointer_state pointer;
    SDL_GPUDevice* device;
    int frames = 0;
    int ok;
    SDL_zero(pointer);
    /* The scale and the language come first. */
    while (argc >= 3 && (strcmp(argv[1], "--scale") == 0 || strcmp(argv[1], "--language") == 0)) {
        if (strcmp(argv[1], "--language") == 0) {
            start_language = argv[2];
            if (strcmp(start_language, "en") != 0 && strcmp(start_language, "id") != 0 &&
                strcmp(start_language, "de") != 0) {
                SDL_Log("the language must be en, id or de");
                return 2;
            }
        } else {
            ui_scale = (float)SDL_atof(argv[2]);
            if (!(ui_scale >= 1.0f && ui_scale <= 8.0f)) {
                SDL_Log("the scale must be from 1 to 8");
                return 2;
            }
        }
        argv[2] = argv[0];
        argv += 2;
        argc -= 2;
    }
    /* The keys come last. */
    if (argc >= 5 && strcmp(argv[argc - 2], "--keys") == 0) {
        pointer.keys = argv[argc - 1];
        argc -= 2;
    }
    if (argc == 3 && strcmp(argv[1], "--frames") == 0 && pointer.keys == NULL) {
        frames = read_frames(argv[2]);
        if (frames == 0) {
            SDL_Log("the frames must be from 1 to 100000");
            return 2;
        }
    } else if (argc >= 3 && strcmp(argv[1], "--screenshot") == 0 &&
               read_pointer(argc, argv, &pointer)) {
        screenshot = argv[2];
    } else if (argc != 1 || pointer.keys != NULL) {
        SDL_Log("usage: %s [--scale S] [--language L] [--frames N | --screenshot FILE "
                "[click X Y]... [X Y [press]] [--keys KEYS]]",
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
    ok = screenshot != NULL ? save_screenshot(device, screenshot, &pointer)
                            : run_window(device, frames);
    SDL_free(scaled_copy.vertices);
    SDL_free(scaled_copy.commands);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return ok ? 0 : 1;
}
