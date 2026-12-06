/*
 * The implementation of stb_truetype for the build option
 * RAKIT_UI_TEXT_RASTERIZER=stb. Its memory goes through src/text/raster_stb.cpp.
 */
#include <stddef.h>

void* rakit_ui_stb_allocate(size_t size, const void* user_data);
void rakit_ui_stb_release(void* memory, const void* user_data);

#define STBTT_malloc(size, user_data) rakit_ui_stb_allocate((size_t)(size), (user_data))
#define STBTT_free(memory, user_data) rakit_ui_stb_release((memory), (user_data))
/* A bad font must give an error, not stop the program. */
#define STBTT_assert(condition) ((void)0)
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
