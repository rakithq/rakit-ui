# 4. Draw small text with coverage glyphs at the size of device pixels

Status: accepted (2026-12-07). It changes decision 7 of
[ADR 0003](0003-text-stack.md).

## Context

ADR 0003 made each glyph one SDF image at 48 px per em, and the GPU made it
smaller for small text. Text at 14 px was softer than the same text in
Chrome. A test that compares the pixels of the library with a screenshot of
Chrome (`tests/browser/text_sharp.html`, the mean absolute difference of the
gray pixels in the box of each line, from 0 to 255) gave 13.01 for black text
at 14 px and 7.71 at 32 px.

Chrome on Linux draws each glyph from its outline at the real pixel size:
grayscale coverage, light hinting (the FreeType auto-hinter for a font with no
hinting data), 4 subpixel x places, and a small correction of the coverage
for the luminance of the text color (Skia: contrast 0.2, gamma 1.2). A
prototype with each choice gave these scores at 14 px: all four 1.39, whole
pixel x places 11.32, no hinting 7.29, full hinting 12.04, and linear
(gamma-correct) blending in place of the correction 10.90.

## Decision

1. Text with a font size of at most `rkui_viewport.bitmap_text_limit` device
   pixels (default 32, at most 256) gets coverage glyphs: one-channel
   coverage images at the real size in the same R8 atlas, with the new
   material `RKUI_MATERIAL_GLYPH_COVERAGE`. Larger text keeps SDF glyphs and
   `RKUI_MATERIAL_GLYPH`. A limit below 0 gives SDF glyphs for all text, for
   a host that scales or moves the draw list by other amounts than the pixel
   ratio.
2. The scale of the screen is the existing `rkui_viewport.pixel_ratio`: a
   coverage glyph has the size of the font size multiplied by the pixel
   ratio. The draw list stays in CSS px, and the host scales it by the pixel
   ratio. There is no new function.
3. The library makes coverage images itself from the outline
   (`src/text/coverage.cpp`: the exact area of each pixel inside the outline,
   with the non-zero rule), as it makes SDF images. Both rasterizer options
   give the same images, except for hinting.
4. With FreeType, coverage glyphs get light hinting: the outline moves to
   whole pixels vertically only. The library builds FreeType with its
   auto-hinter (Latin and other alphabetic scripts, no CJK or Indic module)
   and still with no bytecode interpreter, so the auto-hinter gives the
   hinting of all TrueType fonts and no instructions of a font file run. CFF
   fonts (OTF files with PostScript outlines) get the light mode of the CFF
   hinter of FreeType, as in Chrome. Advances
   come from HarfBuzz with no hinting, so the layout does not change.
   stb_truetype gives no hinting.
5. The x place of a coverage glyph has 4 subpixel steps: the atlas key has
   the font, the glyph, the size in 1/64 px and the step. The left side of
   the image and the baseline of the line are on whole device pixels. SDF
   glyphs also get their baseline on a whole device pixel. Layout boxes do not
   change.
6. The reference shaders correct the coverage of both glyph materials for
   the luminance of the vertex color, as Skia does, and blending stays the
   normal blending of the color target. The SDF edge is one pixel wide:
   `clamp((d - 0.5) / w + 0.5, 0, 1)` in place of the old smoothstep over two
   pixels.
7. The auto-hinter of FreeType 2.14.3 reads a null pointer when an
   allocation fails while it makes the reverse character map of a style, and
   when it releases a hash whose table it could not allocate.
   `src/text/freetype/ftbase.c` builds the base module of the release with
   checked versions of `ft_hash_num_lookup` and `ft_hash_str_free`, so that
   an out-of-memory failure of the host allocator stays an error. After such
   a failure, the auto-hinter can keep the data of a style that it made only
   in part, so the library makes the FreeType face of that font again.

## Consequences

- The text test gives 1.52 for black text at 14 px and 1.06 at 32 px with
  FreeType (light text on dark: 1.22 and 0.86). stb_truetype has no hinting,
  so its small text is less like Chrome.
- A host must draw the new material. A host that does not know it skips its
  commands, and then small text does not show. The SDL3 GPU backend has the
  shader `glyph_coverage.frag`.
- The atlas holds an image for each size and subpixel step of a glyph, so
  text in many sizes uses more atlas pages than one SDF image for each glyph.
- The SDF shader reads the atlas one screen pixel outside of an image, and a
  coverage image can have its full value at its edge. So a page keeps the two
  kinds apart: coverage images fill it from the top and SDF images from the
  bottom, with an empty strip between them. The library sets the pixels of a
  page to 0 before it uses the page again.
- Text that the host scales by other amounts than the pixel ratio needs a
  limit below 0. Else its coverage glyphs get soft. SDF glyphs get thin below
  about 12 device px, so a host that scales text down gives a smaller pixel
  ratio in place of a scale.
- A pixel ratio that changes at each frame (an animation with coverage
  glyphs) makes new images at each size and fills more atlas pages: such a
  host also uses a limit below 0.
- For glyphs, the pixel ratio is from 0.25 to 256, so that device px
  positions do not overflow.
- The auto-hinter adds code to the FreeType build. The fix of decision 7
  must be checked again at each FreeType update, and removed when the release
  has it.
