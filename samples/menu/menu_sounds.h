/*
 * The sounds of the menu sample. menu.css gives a sound name to the hover,
 * focus, press, click, back and input events of the controls, and the UI
 * gives each name to the sound callback of the context. This file plays the
 * WAV file of that name from the "sounds" folder next to the program, with
 * SDL3 audio only. A game can link the same callback to any audio library.
 */
#ifndef MENU_SOUNDS_H
#define MENU_SOUNDS_H

#include "rakit_ui.h"

#include <SDL3/SDL.h>

/* The names of the sounds: the files are sounds/NAME.wav. */
#define MENU_SOUND_COUNT 7

/* The number of sounds that can play at the same time. A new sound when all
 * play stops the oldest one. */
#define MENU_SOUND_STREAMS 8

typedef struct menu_sounds {
    /* The playback device, or 0 when the sounds only go to the log. */
    SDL_AudioDeviceID device;
    SDL_AudioStream* streams[MENU_SOUND_STREAMS];
    int next_stream;
    /* The samples of each file, in the order of the names. */
    Uint8* samples[MENU_SOUND_COUNT];
    Uint32 sizes[MENU_SOUND_COUNT];
    SDL_AudioSpec spec;
    /* With 1, each sound also goes to the log, as "sound: EVENT NAME". */
    int log;
} menu_sounds;

/* Loads the sound files and opens the default playback device. With `play`
 * 0, or when there is no audio device, the sounds only go to the log. A
 * file that does not load stays silent, with a message in the log. Gives 0
 * when SDL cannot make the audio streams. */
int menu_sounds_open(menu_sounds* sounds, int play);

/* Stops the sounds, and releases the device and the samples. */
void menu_sounds_close(menu_sounds* sounds);

/* The sound callback for rkui_context_desc.sounds. */
rkui_sound_callback menu_sounds_callback(menu_sounds* sounds);

#endif
