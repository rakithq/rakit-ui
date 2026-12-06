/*
 * The system part of FreeType for Rakit UI, in place of src/base/ftsystem.c.
 * The library gives FreeType its memory with FT_New_Library and its fonts
 * with FT_New_Memory_Face, so this file has no heap and no file access.
 */
/* FreeType needs its headers in this order. */
/* clang-format off */
#include <ft2build.h>
#include FT_CONFIG_CONFIG_H
#include <freetype/internal/ftdebug.h>
#include <freetype/internal/ftstream.h>
#include <freetype/ftsystem.h>
#include <freetype/fterrors.h>
#include <freetype/fttypes.h>
/* clang-format on */

FT_BASE_DEF(FT_Error)
FT_Stream_Open(FT_Stream stream, const char* filepathname) {
    (void)filepathname;
    if (stream != NULL) {
        stream->descriptor.pointer = NULL;
        stream->pathname.pointer = NULL;
        stream->base = NULL;
        stream->size = 0;
        stream->pos = 0;
        stream->read = NULL;
        stream->close = NULL;
    }
    return FT_THROW(Cannot_Open_Stream);
}

FT_BASE_DEF(FT_Memory)
FT_New_Memory(void) {
    return NULL;
}

FT_BASE_DEF(void)
FT_Done_Memory(FT_Memory memory) {
    (void)memory;
}
