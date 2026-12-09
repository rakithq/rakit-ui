/*
 * The FreeType options of Rakit UI: the default options of the release, with
 * no file access, no environment, no compressed fonts and no bytecode
 * hinting.
 * FT_CONFIG_OPTIONS_H names this file (cmake/RakitTextDependencies.cmake).
 */
#ifndef RAKIT_FTOPTION_H
#define RAKIT_FTOPTION_H

#include <freetype/config/ftoption.h>
#include <freetype/config/public-macros.h>

/*
 * FreeType marks its functions for export. Rakit UI does not export them, so
 * that a shared rakit_ui does not clash with another FreeType in the game.
 */
#undef FT_PUBLIC_FUNCTION_ATTRIBUTE
#define FT_PUBLIC_FUNCTION_ATTRIBUTE

/* Fonts come from memory through the host file interface. */
#define FT_CONFIG_OPTION_DISABLE_STREAM_SUPPORT
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_GUESSING_EMBEDDED_RFORK
#undef FT_CONFIG_OPTION_INCREMENTAL

/* The library makes no OS calls, so it does not read FREETYPE_PROPERTIES. */
#undef FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES

/* TTF and OTF fonts only: no WOFF and no compressed PCF or BDF files. */
#undef FT_CONFIG_OPTION_USE_LZW
#undef FT_CONFIG_OPTION_USE_ZLIB
#undef TT_CONFIG_OPTION_BDF

/*
 * No bytecode interpreter: the auto-hinter gives the light hinting of all
 * TrueType fonts, so the instructions in a font file never run. CFF fonts use
 * the light mode of the CFF hinter. The auto-hinter has
 * only its Latin and other alphabetic scripts: milestone 1 shows Latin text.
 */
#undef TT_CONFIG_OPTION_BYTECODE_INTERPRETER
#undef TT_CONFIG_OPTION_SUBPIXEL_HINTING
#undef AF_CONFIG_OPTION_CJK
#undef AF_CONFIG_OPTION_INDIC

#endif
