#pragma once

// The benchmark screens have no images, so the RmlUi SDL GPU renderer does
// not need SDL_image: this header takes its place, and an image fails to
// load.

#include <SDL3/SDL.h>

inline SDL_Surface* IMG_LoadTyped_IO(SDL_IOStream* stream, bool close_io, const char* /*type*/) {
    if (close_io) {
        SDL_CloseIO(stream);
    }
    SDL_SetError("the benchmark has no image loader");
    return nullptr;
}
