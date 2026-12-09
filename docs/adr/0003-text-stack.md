# 3. Shape text with HarfBuzz and read glyph outlines with FreeType or stb_truetype

Status: accepted (2026-12-06)

## Context

Milestone 1 shows Latin text, and the boxes of text must be almost the same
as in a browser. Chrome shapes text with HarfBuzz, so kerning and ligatures
change the width of each word. Glyphs must stay sharp at all sizes, and the
host draws them with its own renderer.

The core gets all memory from the host allocator and has no global state
(c-api-rules.md, rule 7). HarfBuzz has no allocator with user data: it has
only four global functions, `hb_malloc_impl`, `hb_calloc_impl`,
`hb_realloc_impl` and `hb_free_impl`, set at compile time. It also makes some
objects on first use and keeps them for all users in the process: the default
Unicode functions, the font functions and the language list. FreeType takes
an allocator for each library object (`FT_New_Library`). stb_truetype takes a
user data pointer for each font.

## Decision

1. The text module (`src/text/`) is a part of the `rakit_ui` library. It has
   an internal C++ interface and no public text interface in milestone 1.
2. HarfBuzz shapes all text. FreeType reads the glyph outlines by default.
   The build option `RAKIT_UI_TEXT_RASTERIZER=stb` uses stb_truetype in place
   of FreeType. HarfBuzz gives all metrics, so the layout is the same with
   both options.
3. The library makes the SDF image of each glyph from its outline itself
   (`src/text/sdf.cpp`): the distance to the nearest edge, with the sign from
   the non-zero winding rule. The SDF renderer of FreeType 2.14.3 does not
   release its memory, and reads memory that it released, when an allocation
   fails during a render; stb_truetype does not check its allocations in
   `stbtt_GetGlyphSDF`. One generator also gives the same images with both
   options.
4. The library builds the third-party code with its own targets
   (`cmake/RakitTextDependencies.cmake`): HarfBuzz 15.2.0 as its one-file
   build, and FreeType 2.14.3 with only the TrueType, CFF and SFNT modules
   and a system file with no heap and no file access. CMake
   FetchContent downloads the pinned release archives and checks their
   SHA-256. stb_truetype is one header in `third_party/stb`.
   [ADR 0004](0004-coverage-glyphs-for-small-text.md) adds the auto-hinter
   module of FreeType and a fix of its base module.
5. Memory:
   - All memory of the text module has the tag `RKUI_MEMORY_TAG_TEXT`.
     Third-party blocks start with a header that keeps the allocator and the
     size, because these libraries release a block with no size.
   - The HarfBuzz functions use the allocator of the current scope, a
     `thread_local` pointer that the text module sets around each call into
     HarfBuzz (`HarfBuzzMemoryScope`).
   - `prepare_harfbuzz()` makes the shared objects of HarfBuzz once per
     process, from a fixed static block of 64 KB. So they never come from the
     allocator of a context, which can be gone before the process ends.
   - This static block, its counter, the state of `prepare_harfbuzz()`, the
     `thread_local` scope pointer and the `thread_local` count of failed
     allocations (it tells an out-of-memory failure of a third-party library
     from a parse failure) are the only exception to "no global state".
     They use `<atomic>`, which the core does not use.
   - The text module also uses `<cmath>` for the SDF images and the curves
     of glyph outlines. Its functions do not allocate.
6. Fonts are only TTF and OTF files from `@font-face`. There are no OS fonts
   and no built-in font. WOFF and WOFF2 need decompression (zlib, Brotli)
   and give a game almost nothing, because its package is compressed already.
7. Glyphs are one-channel signed distance fields at 48 px per em, with a
   spread of 6 px, in an atlas of R8 textures from the host texture
   interface. The material `RKUI_MATERIAL_GLYPH` tells the host to draw them
   with an SDF shader.
   [ADR 0004](0004-coverage-glyphs-for-small-text.md) changes this: small
   text gets coverage glyphs at the size of device pixels, and SDF glyphs
   stay for large text.

## Consequences

- Text widths match Chrome, because both use HarfBuzz with the same font.
- Each allocation of the text module, HarfBuzz and FreeType goes through the
  host allocator, except the small, fixed static block. The heap check covers
  the objects of the third-party code too.
- A build needs the network once, or `FETCHCONTENT_SOURCE_DIR_*` set to local
  copies of the releases.
- A game that ships Rakit UI must also give the notices of FreeType and
  HarfBuzz (`THIRD_PARTY_NOTICES.md`).
- The shared `rakit_ui` library exports no HarfBuzz or FreeType symbols. A
  game that links the static `rakit_ui` and also its own static HarfBuzz or
  FreeType gets two copies of the same symbols: such a game uses the shared
  library.
- HarfBuzz compiles as one large file, which adds about two minutes to a
  clean build.
- stb_truetype does not check the tables of a font: its own documentation
  says not to use it on font files from an untrusted source, and a broken
  font can make it read out of bounds. FreeType checks them. So the stb
  option is only for fonts that ship with the game.
- One-channel SDF glyphs get round corners at very large sizes. A
  multi-channel SDF can fix this later, with its own glyph generator.
