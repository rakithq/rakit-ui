#include "menu_sounds.h"

#include <stddef.h>

static const char* const sound_names[MENU_SOUND_COUNT] = {
    "ui_hover", "ui_move", "ui_press", "ui_confirm", "ui_back", "ui_tick", "ui_toggle",
};

/* The names of the events, in the order of rkui_sound_event. */
static const char* const event_names[] = {"hover", "focus", "press", "click", "back", "input"};

static int load_sound(menu_sounds* sounds, int index) {
    char* path = NULL;
    SDL_AudioSpec spec;
    int ok;
    if (SDL_asprintf(&path, "%ssounds/%s.wav", SDL_GetBasePath(), sound_names[index]) < 0) {
        return 0;
    }
    ok = SDL_LoadWAV(path, &spec, &sounds->samples[index], &sounds->sizes[index]);
    if (!ok) {
        SDL_Log("cannot load %s, the sound stays silent: %s", path, SDL_GetError());
    } else if (sounds->spec.freq == 0) {
        sounds->spec = spec;
    } else if (spec.format != sounds->spec.format || spec.channels != sounds->spec.channels ||
               spec.freq != sounds->spec.freq) {
        /* All the streams take the format of the first file. */
        SDL_Log("%s has another format than the first sound, the sound stays silent", path);
        SDL_free(sounds->samples[index]);
        sounds->samples[index] = NULL;
        sounds->sizes[index] = 0;
        ok = 0;
    }
    SDL_free(path);
    return ok;
}

/* Stops the sounds, and releases the streams and the device. */
static void close_audio(menu_sounds* sounds) {
    int index;
    for (index = 0; index < MENU_SOUND_STREAMS; ++index) {
        SDL_DestroyAudioStream(sounds->streams[index]);
        sounds->streams[index] = NULL;
    }
    if (sounds->device != 0) {
        SDL_CloseAudioDevice(sounds->device);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sounds->device = 0;
    }
}

void menu_sounds_open(menu_sounds* sounds, int play) {
    int index;
    int loaded = 0;
    SDL_zerop(sounds);
    sounds->log = !play;
    for (index = 0; index < MENU_SOUND_COUNT; ++index) {
        loaded += load_sound(sounds, index);
    }
    if (!play || loaded == 0) {
        return;
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("no audio, the sounds go to the log: %s", SDL_GetError());
        sounds->log = 1;
        return;
    }
    sounds->device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (sounds->device == 0) {
        SDL_Log("no audio device, the sounds go to the log: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sounds->log = 1;
        return;
    }
    /* Each stream plays one sound. The device mixes the streams and changes
     * the format of the files to its own format. */
    for (index = 0; index < MENU_SOUND_STREAMS; ++index) {
        sounds->streams[index] = SDL_CreateAudioStream(&sounds->spec, NULL);
        if (sounds->streams[index] == NULL ||
            !SDL_BindAudioStream(sounds->device, sounds->streams[index])) {
            SDL_Log("cannot make an audio stream, the sounds go to the log: %s", SDL_GetError());
            close_audio(sounds);
            sounds->log = 1;
            return;
        }
    }
}

void menu_sounds_close(menu_sounds* sounds) {
    int index;
    close_audio(sounds);
    for (index = 0; index < MENU_SOUND_COUNT; ++index) {
        SDL_free(sounds->samples[index]);
        sounds->samples[index] = NULL;
        sounds->sizes[index] = 0;
    }
}

/* Gives the index of the sound with the name `name`, or -1. */
static int find_sound(const char* name, size_t length) {
    int index;
    for (index = 0; index < MENU_SOUND_COUNT; ++index) {
        if (SDL_strlen(sound_names[index]) == length &&
            SDL_memcmp(sound_names[index], name, length) == 0) {
            return index;
        }
    }
    return -1;
}

/* Plays a sound on a free stream, or on the stream of the oldest sound. */
static void play_sound(menu_sounds* sounds, int index) {
    SDL_AudioStream* stream = NULL;
    int tried;
    for (tried = 0; tried < MENU_SOUND_STREAMS && stream == NULL; ++tried) {
        SDL_AudioStream* next = sounds->streams[sounds->next_stream];
        sounds->next_stream = (sounds->next_stream + 1) % MENU_SOUND_STREAMS;
        if (SDL_GetAudioStreamQueued(next) == 0) {
            stream = next;
        }
    }
    if (stream == NULL) {
        stream = sounds->streams[sounds->next_stream];
        sounds->next_stream = (sounds->next_stream + 1) % MENU_SOUND_STREAMS;
        SDL_ClearAudioStream(stream);
    }
    SDL_PutAudioStreamData(stream, sounds->samples[index], (int)sounds->sizes[index]);
}

/* The UI calls this during an input call, before the listeners of the
 * event. It only reads, so it must not change the UI. */
static void on_sound(void* user_data, const rkui_sound* sound) {
    menu_sounds* sounds = (menu_sounds*)user_data;
    const int index = find_sound(sound->name, sound->name_length);
    if (sounds->log) {
        SDL_Log("sound: %s %.*s",
                sound->event < SDL_arraysize(event_names) ? event_names[sound->event] : "other",
                (int)sound->name_length, sound->name);
    }
    if (index < 0) {
        SDL_Log("no sound file for the name %.*s", (int)sound->name_length, sound->name);
        return;
    }
    if (sounds->device != 0 && sounds->samples[index] != NULL) {
        play_sound(sounds, index);
    }
}

rkui_sound_callback menu_sounds_callback(menu_sounds* sounds) {
    rkui_sound_callback callback;
    callback.user_data = sounds;
    callback.play = on_sound;
    return callback;
}
