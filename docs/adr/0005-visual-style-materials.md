# 5. Visual style materials

Status: accepted (2026-12-07).

## Context

Milestone 1 needs border, border-radius, gradients, box-shadow, opacity, 2D
transforms, images, text-shadow blur and `-rk-nine-slice` (spec stories 20
to 22, 26 and 28). Each one gives draw commands with its own material kind
(story 55), and the SDL3 GPU backend has reference shaders for each kind
(story 57).

`rkui_vertex` and `rkui_draw_command` are frozen structs, so a command cannot
carry new fields such as corner radii or gradient stops. `rkui_draw_list`
starts with `struct_size`, so it can get new members at its end.

## Decision

1. New material kinds at the end of `rkui_material`: TEXTURED (3),
   ROUNDED_BOX (4), SHADOW (5), GRADIENT (6) and NINE_SLICE (7). New texture
   format RGBA8 (1), with the color premultiplied by alpha. New memory tag
   IMAGE (5).
2. The draw list gets `material_data` (one frozen `rkui_material_data` for
   each command, at the same index) and `gradient_stops` at its end. A host
   of the first version gets neither.
3. The u and v of the vertices of the new materials are the position in the
   local space of the command, in px. Shapes are rounded rectangles in that
   space. The shaders compute coverage from a signed distance, so edges stay
   sharp under scale and rotation.
4. A command with material data is never merged with the command before it.
   The host gives the data of each command to its shader: the SDL3 backend
   pushes one uniform block of 400 bytes for each command.
5. Background and border: a box with no border and no radius stays one SOLID
   rectangle; else one ROUNDED_BOX gives the background color and the border.
   Inset shadows and background images go between the background color and
   the border, so then these are separate commands. Border styles other than
   solid draw as solid, with a warning. As in a browser, the background color
   of the html root element, or of its body when the root has none, fills the
   whole viewport. Background images do not go to the viewport yet.
6. box-shadow and text-shadow blur: a Gaussian blur of standard deviation
   blur / 2. The SHADOW shader computes it analytically (exact along x, 8
   samples along y). A text shadow with a blur gets a coverage glyph image
   that the glyph atlas blurs, 3 standard deviations larger on each side.
   Spread changes the radii with the rule of CSS Backgrounds 3, section
   7.1.1.
7. Gradients: linear-gradient and radial-gradient with up to 8 color stops
   and color hints, and positions of one to four values. The library
   resolves the stop offsets (CSS Images 3, section 3.5.3) and the gradient
   line or ending shape. A color hint becomes a stop with half of each color
   next to it: exact at the hint, linear between (a browser draws a curve
   there). Repeating and conic gradients give a warning.
8. opacity multiplies the alpha of the vertex colors and border colors of
   the element and its children, also of inline elements. A gradient gets
   it through its vertex alpha only. There are no offscreen layers.
   [ADR 0026](0026-opacity-groups.md) adds them for hosts that ask for them.
9. transform: the library multiplies the vertex positions by the 2D matrix of
   the element and its parents; u and v stay. Text under a scale or rotation
   gets SDF glyphs. Under a rotation that is not a multiple of 90 degrees,
   solid boxes become rounded boxes, and quads with a shape get 1 px more on
   each side, so that their edges get coverage. Hit tests use the inverse of
   the same matrix, so that the pointer finds an element where it is drawn.
   A matrix with no inverse, such as scale(0), gets no hit.
10. Images: PNG files through the file interface, decoded by Wuffs 0.3.6
    (the stable release; Apache License 2.0, in THIRD_PARTY_NOTICES.md). Wuffs
    makes no allocations: the library gives it memory from the host
    allocator. The library loads an image in the first update that needs it,
    keeps one texture for each path, and destroys the texture when no
    document uses it. A url in a style sheet is relative to that file.
11. `-rk-nine-slice: url() t r b l` gives a NINE_SLICE command over the border
    box in place of the border. The insets are image px and CSS px.
12. Shaders: one Slang source for each material in
    `backends/sdl3_gpu/shaders/slang`, with shared modules for the material
    data and shapes (`shapes.slang`) and the text coverage correction
    (`text.slang`). The build downloads slangc of the pinned release
    2026.23.1 (with its SHA-256) and compiles the sources to the SPIR-V of
    the backend. `scripts/generate-reference-shaders.sh` makes the GLSL and
    HLSL references from the same sources, into `shaders/` and
    `shaders/hlsl/`; they are in the repository for engine developers, and CI
    fails when they are not what the script makes. One source keeps the two
    languages the same, and D3D12 (DXIL) and Metal can come from it later.
    The move from GLSL kept the output of the text shaders pixel-identical on
    the GPU.

## Consequences

- A host of the first version, or a host that does not know a new material,
  skips the commands: such a host shows no borders, rounded boxes, shadows,
  gradients or images.
- Opacity on children that overlap differs from a browser: the parts below
  show through the parts above. With opacity groups
  ([ADR 0026](0026-opacity-groups.md)) it is the same as in a browser.
- Each styled box is one draw call, also when many boxes have the same
  material. A later version can put the material data in a storage buffer
  and merge commands.
- The draw list is the same on each compiler: the core computes square roots
  and sines with + - * / only (`src/core/math.hpp`).
- A game that ships the library must also ship the Wuffs license. Only the
  build uses Slang, so a game does not ship it.
- The generated HLSL uses registers with no space. A D3D12 backend needs the
  spaces of SDL GPU, so it gets them from the Slang sources then.
