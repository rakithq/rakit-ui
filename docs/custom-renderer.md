# Draw with your own renderer

Rakit UI does not call a graphics API. In each frame it gives a draw list:
flat arrays of vertices, indices and draw commands. This page tells how to
draw it with the renderer of your engine. Read
[Getting started](getting-started.md) first for the context, the input and
the frame loop.

The SDL3 GPU backend is a full working example of this page:
[renderer.c](../backends/sdl3_gpu/renderer.c), with its
[shaders](../backends/sdl3_gpu/shaders). When your engine draws with OpenGL,
you do not need this page: use the
[OpenGL backend](getting-started.md#draw-with-opengl), or start from its
[code](../backends/opengl/renderer.c).

## What you write

1. A texture interface: three functions that make, fill and destroy a
   texture. The library uses it for its glyph atlas and for images.
2. One vertex shader, and one fragment shader for each material. The
   repository has a reference for each one.
3. A function that copies the draw list to the GPU and makes one draw call
   for each command.

You do not need MSAA, a depth buffer or a stencil buffer. The shaders compute
the soft edges.

## The frame

```text
input  ->  rkui_set_viewport  ->  rkui_update  ->  rkui_render  ->  your renderer
                                  (texture         (draw list)
                                   functions)
```

- During `rkui_update`, the library can call your texture functions.
- `rkui_render` gives the draw list and does no work on the GPU.
- `changed` is 0 when the draw list is the same as in the last call of
  `rkui_render`. Then you can keep the vertex and index buffers of the last
  frame, but you must still draw.
- The arrays belong to the context. They are valid until the next
  `rkui_update`, `rkui_document_load`, `rkui_document_unload` or
  `rkui_context_destroy`. Copy what a render thread needs after that.

## Vertices and coordinates

`rkui_vertex` has 20 bytes:

| Field | Offset | Format | Meaning |
| --- | --- | --- | --- |
| `x`, `y` | 0 | 2 floats | The position in CSS px. x goes right and y goes down from the top left corner of the viewport. |
| `u`, `v` | 8 | 2 floats | For the glyph materials, the texture coordinate from 0 to 1. For the materials with a shape, the position in the local space of the command, in px. `RKUI_MATERIAL_SOLID` does not use it. |
| `color` | 16 | 4 bytes, normalized | Red, green, blue and alpha. The color is not multiplied by alpha. |

The library applies the CSS transforms to `x` and `y` only. `u` and `v` keep
the position without the transform, so the shader of a turned box still
computes with a straight box.

The indices are triangles, with `index_size` bytes each. The size is 2 by
default. Set `rkui_context_desc.index_size` to 4 for 32-bit indices. Turn
face culling off: a CSS transform can mirror a box.

## Draw commands

Draw the commands in the order of the array. Each `rkui_draw_command` is one
draw call:

| Field | Meaning |
| --- | --- |
| `material` | The shader to use: an `RKUI_MATERIAL_` value. |
| `texture` | The handle from your `create` function, or 0. |
| `use_scissor`, `scissor` | With `use_scissor` 1, draw only in the rectangle `scissor`, in CSS px. |
| `index_offset`, `index_count` | The range in the index array. |
| `vertex_offset` | The number to add to each index (the base vertex). |

Three more arrays go with the commands:

- `material_data[i]` has the shape, the border and the other values for the
  shader of command `i`.
- `clips[i]` has a clip with round corners for command `i`. Most commands
  have `RKUI_CLIP_NONE`.
- `gradient_stops` has the color stops of all gradients.

Skip a command with a material that you do not know. So you can write the
shaders one at a time, and a later version of the library can add a material.

## Textures

The library makes all textures through `rkui_context_desc.textures`. Without
this interface, the UI has no text and no images.

| Format | Use | GPU format |
| --- | --- | --- |
| `RKUI_TEXTURE_FORMAT_R8` | The pages of the glyph atlas, 1024 x 1024 px each. | R8 UNORM |
| `RKUI_TEXTURE_FORMAT_RGBA8` | PNG images. The color is already multiplied by alpha. | R8G8B8A8 UNORM, not sRGB |

- `create` makes a texture with all pixels 0 and gives a handle: a number
  that is not 0, for example a pointer or an index plus 1. The library puts
  this number in `rkui_draw_command.texture`.
- `update` copies pixels into a rectangle of a texture. The pixels are valid
  only during the call, so copy them when your upload comes later. An atlas
  page gets many small updates over time, one for each new glyph. When the
  library uses a page again, it first sets the old pixels to 0 in blocks of up
  to 64 x 64 px, so a page can get a few hundred updates in one frame. Updates
  can overlap: copy them in the order of the calls.
- `destroy` tells that no later draw command uses the texture. The GPU can
  still draw an older frame with it, so wait for that frame before you free
  it.

The library calls these functions only in `rkui_update` and
`rkui_context_destroy`, on your thread. So destroy the context before the
renderer. Upload the waiting pixels before you draw the frame, also when
`changed` is 0.

Use linear filtering and no mipmaps. Clamp at the edges, but use a sampler
that repeats on both axes for `RKUI_MATERIAL_TEXTURED`.

## Blending and color

The reference shaders give a color that is not multiplied by alpha. Use this
blend state for all materials:

| | Source factor | Destination factor | Operation |
| --- | --- | --- | --- |
| Color | source alpha | 1 - source alpha | add |
| Alpha | 1 | 1 - source alpha | add |

When you draw the UI to a texture of its own that starts with all pixels 0,
the result in that texture has its color multiplied by alpha.

All colors are sRGB values, and the library expects blending of these values
with no conversion, as in a browser. So draw to a UNORM target, for example
`B8G8R8A8_UNORM`, and not to an `_SRGB` format. An `_SRGB` target converts
the colors again, so they get too bright. An engine that renders in linear
light or HDR draws the UI after its tone mapping, or into a UNORM texture
that it adds to the scene.

## Materials

The table gives the use of each material, and the fields of
`rkui_material_data` that its shader reads.

| Material | Draws | Texture | Fields |
| --- | --- | --- | --- |
| `RKUI_MATERIAL_SOLID` (0) | A box with one color. | no | none |
| `RKUI_MATERIAL_GLYPH` (1) | Large text, and text under a scale or a rotation. | R8, distances | none |
| `RKUI_MATERIAL_GLYPH_COVERAGE` (2) | Small text (up to 32 device pixels by default) and blurred text shadows. | R8, coverage | none |
| `RKUI_MATERIAL_TEXTURED` (3) | An image. | RGBA8 | `shape`, `geometry`, `flags` |
| `RKUI_MATERIAL_ROUNDED_BOX` (4) | A box with round corners, a border, or both. | no | `shape`, `border_widths`, `border_colors` |
| `RKUI_MATERIAL_SHADOW` (5) | A box shadow. | no | `shape`, `clip`, `blur`, `flags` |
| `RKUI_MATERIAL_GRADIENT` (6) | A linear or radial gradient. | no | `shape`, `geometry`, `flags`, `first_stop`, `stop_count` |
| `RKUI_MATERIAL_NINE_SLICE` (7) | A frame from an image in nine parts. | RGBA8 | `shape`, `slice`, `slice_widths` |
| `RKUI_MATERIAL_GROUP` (8) | The picture of an [opacity group](#opacity-groups). Only when you ask for groups. | your own | `shape`, `geometry` |

What each fragment shader does:

- **Solid**: gives the vertex color.
- **Glyph**: reads the distance `d` from the red channel: 0.5 at the edge of
  the glyph, and higher inside. The coverage is
  `clamp((d - 0.5) / fwidth(d) + 0.5, 0, 1)`. It corrects the coverage for
  the brightness of the text color, and multiplies the vertex alpha by it.
- **Glyph coverage**: reads the coverage from the red channel, and does the
  same correction and multiplication. Each quad is on whole device pixels, so
  draw it at its exact place.
- **Textured**: `geometry` is the rectangle of one copy of the image. The
  copies repeat on x or y with `RKUI_MATERIAL_FLAG_REPEAT_X` and
  `RKUI_MATERIAL_FLAG_REPEAT_Y`. The image fills only the shape.
- **Rounded box**: fills the shape with the vertex color, and draws the
  border on top. The border is the part of the shape outside the inner shape.
- **Shadow**: blurs the shape with a Gaussian blur of standard deviation
  `blur`. A normal shadow shows only outside `clip`. With
  `RKUI_MATERIAL_FLAG_INSET`, it shows inside `clip` and outside the shape.
- **Gradient**: without `RKUI_MATERIAL_FLAG_RADIAL`, `geometry` is the start
  point and the end point of the line. With it, `geometry` is the center and
  the two radii. The colors of the stops mix with premultiplied alpha. The
  library gives at most 8 stops for each gradient.
- **Nine-slice**: keeps the size of the corners, stretches the sides on one
  axis and the center on both.

For the textured, gradient and nine-slice materials, the vertex color is
white, and its alpha has the CSS `opacity`. The shaders that sample an image
get premultiplied colors, so they divide the result by its alpha at the end
to match the blend state.

Each command with material data draws one shape. The library joins solid
boxes, and glyphs with the same texture, into one command when it can.

### The clip

A scissor rectangle cannot give round corners. When `clips[i].kind` is
`RKUI_CLIP_ROUNDED_RECT`, each fragment shader also does these steps:

1. It takes the position of the pixel in the draw list (`x` and `y` of the
   vertices, in CSS px).
2. It moves the position to the space of the clip with the matrix `to_shape`.
3. It multiplies the alpha by the coverage of the rounded rectangle `shape`.

The scissor of the same command holds the clip, so a renderer that does not
read the clips shows square corners there.

## Opacity groups

When a panel with `opacity: 0.5` has parts over each other, a browser draws
the panel as one picture, and then fades the picture. Your renderer can do
the same. Without it, the parts below show through the parts above.

This part is optional. The library gives groups only when you set the most
memory that their pictures can use:

```c
desc.group_memory_limit = (size_t)64 * 1024 * 1024; /* before rkui_context_create */
```

Set it only when your renderer has these steps, because a renderer without
them shows the panel with full opacity.

`list.groups` has the groups, and each one is a range of commands:

```text
commands   0      1      2        3        4        5
           solid  GROUP  content  content  content  solid
                  |      `--- command_count = 3 -'
                  `--- command = 1
```

1. Before the render pass of the UI, go over `list.groups` from the first to
   the last. A group in another group comes first.
2. For each group, start a render pass on a texture with alpha, with the size
   of `bounds` in device pixels. Clear it to 0, 0, 0, 0.
3. Draw the `command_count` commands after `command` into it. Move them, so
   that the top left corner of `bounds` is at the corner of the texture. Use
   the same shaders and the same blend state.
4. Draw the UI as always. For a command with `RKUI_MATERIAL_GROUP`, use the
   shader of `RKUI_MATERIAL_TEXTURED` with the texture of the group
   `command->texture - 1`. Then go on after its content. Do the same when you
   find such a command in step 3.

Some rules:

- `texture` of a group command is the number of the group plus 1, and not a
  handle of your texture interface.
- The picture has colors that are multiplied by alpha, as the images of the
  library, so the textured shader works with no change. Use a sampler that
  clamps.
- Your texture can be larger than `bounds`. Then write the size of the full
  texture in px to the third and the fourth number of `geometry`.
- `bounds` is in CSS px, and its edges are on whole device pixels: multiply by
  the pixel ratio and round to the nearest number.
- When `changed` is 0, the pictures of the last frame are still correct. Keep
  the textures and do steps 1 to 3 only for a new draw list.
- Each group needs its own texture until the UI is drawn. The library counts
  4 bytes for each pixel, with the width and the height rounded up to
  `RKUI_GROUP_SIZE_STEP`. When you round in the same way, you can keep a
  texture while a panel grows, and you never need more than the limit.

## The reference shaders

All shaders come from the Slang sources in
[shaders/slang](../backends/sdl3_gpu/shaders/slang). The repository also has
them as [GLSL](../backends/sdl3_gpu/shaders) for Vulkan,
[HLSL](../backends/sdl3_gpu/shaders/hlsl) and
[MSL](../backends/sdl3_gpu/shaders/msl), and as
[GLSL for OpenGL](../backends/opengl/shaders). Copy the ones that you need, or
compile the Slang sources to your target with `slangc`.

One vertex shader, `solid.vert`, serves all materials. The other inputs are:

| Input | GLSL | HLSL | MSL |
| --- | --- | --- | --- |
| Position, `u` and `v`, color | locations 0, 1, 2 | `POSITION`, `TEXCOORD0`, `COLOR0` | attributes 0, 1, 2 |
| Vertex uniform: the size of the target | set 1, binding 0 | `b0` | `buffer(0)` |
| Texture and sampler | set 2, binding 0 | `t0`, `s0` | `texture(0)`, `sampler(0)` |
| Fragment uniform: the material | set 3, binding 0 | `b0` | `buffer(0)` |
| Fragment uniform: the clip | set 3, binding 1 | `b1` | `buffer(1)` |
| Entry point | `main` | `main` | `main_0` |

The descriptor sets are the ones of SDL GPU. Change them when your engine
uses other sets.

The HLSL files compile with `fxc` (shader model 5.1) and with `dxc` (shader
model 6.0) and its default HLSL version.

## The renderer

This is a full renderer in C, except for the calls of the graphics API.
`gpu.h` stands for the graphics code of your engine: its functions are
short wrappers around Vulkan, D3D12, OpenGL or your render layer.

**ui_renderer.c**

```c
#include "gpu.h" /* your engine */
#include "rakit_ui.h"

#include <math.h>
#include <string.h>

/* ---- Textures: the functions for rkui_context_desc.textures ---- */

static rkui_result create_texture(void* user_data, uint32_t width, uint32_t height,
                                  rkui_texture_format format, uint64_t* out_texture) {
    gpu_texture* texture = NULL;
    (void)user_data;
    if (format == RKUI_TEXTURE_FORMAT_R8) {
        texture = gpu_create_texture(width, height, GPU_FORMAT_R8_UNORM);
    } else if (format == RKUI_TEXTURE_FORMAT_RGBA8) {
        texture = gpu_create_texture(width, height, GPU_FORMAT_RGBA8_UNORM);
    }
    if (texture == NULL) {
        return RKUI_ERROR_OUT_OF_MEMORY;
    }
    *out_texture = (uint64_t)(uintptr_t)texture;
    return RKUI_OK;
}

static void update_texture(void* user_data, uint64_t texture, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, const void* data, size_t row_pitch) {
    (void)user_data;
    /* Copies the pixels now, and uploads them before the next draw. */
    gpu_update_texture((gpu_texture*)(uintptr_t)texture, x, y, width, height, data, row_pitch);
}

static void destroy_texture(void* user_data, uint64_t texture) {
    (void)user_data;
    /* Frees the texture when the GPU has finished the frames that use it. */
    gpu_destroy_texture((gpu_texture*)(uintptr_t)texture);
}

void ui_get_textures(rkui_texture_interface* out_textures) {
    out_textures->user_data = NULL;
    out_textures->create = create_texture;
    out_textures->update = update_texture;
    out_textures->destroy = destroy_texture;
}

/* ---- Uniforms of the reference fragment shaders ---- */

#define MAX_STOPS 8

/* 400 bytes. */
typedef struct material_uniform {
    float shape_rect[4];
    float shape_radii[8];
    float clip_rect[4];
    float clip_radii[8];
    float border_widths[4];
    float border_colors[4][4];
    float geometry[4];
    float slice[4];
    float slice_widths[4];
    float params[4]; /* the blur, the flags, the number of stops, and 0 */
    float stop_colors[MAX_STOPS][4];
    float stop_offsets[MAX_STOPS];
} material_uniform;

/* 80 bytes. */
typedef struct clip_uniform {
    float rect[4];
    float radii[8];
    float matrix[4];      /* to_shape[0] to to_shape[3] */
    float offset_kind[4]; /* to_shape[4], to_shape[5], the kind, and 0 */
} clip_uniform;

static void copy_rounded_rect(float rect[4], float radii[8], const rkui_rounded_rect* from) {
    rect[0] = from->rect.x;
    rect[1] = from->rect.y;
    rect[2] = from->rect.width;
    rect[3] = from->rect.height;
    memcpy(radii, from->radii, sizeof(from->radii));
}

static void copy_color(float to[4], const uint8_t from[4]) {
    int channel;
    for (channel = 0; channel < 4; ++channel) {
        to[channel] = (float)from[channel] / 255.0f;
    }
}

static material_uniform make_material(const rkui_draw_list* list, const rkui_material_data* data) {
    material_uniform out;
    uint32_t index;
    memset(&out, 0, sizeof(out));
    copy_rounded_rect(out.shape_rect, out.shape_radii, &data->shape);
    copy_rounded_rect(out.clip_rect, out.clip_radii, &data->clip);
    memcpy(out.border_widths, data->border_widths, sizeof(out.border_widths));
    for (index = 0; index < 4; ++index) {
        copy_color(out.border_colors[index], data->border_colors[index]);
    }
    memcpy(out.geometry, data->geometry, sizeof(out.geometry));
    memcpy(out.slice, data->slice, sizeof(out.slice));
    memcpy(out.slice_widths, data->slice_widths, sizeof(out.slice_widths));
    out.params[0] = data->blur;
    out.params[1] = (float)data->flags;
    for (index = 0; index < data->stop_count && index < MAX_STOPS; ++index) {
        const rkui_gradient_stop* stop = &list->gradient_stops[data->first_stop + index];
        copy_color(out.stop_colors[index], stop->color);
        out.stop_offsets[index] = stop->offset;
        out.params[2] = (float)(index + 1);
    }
    return out;
}

static clip_uniform make_clip(const rkui_command_clip* clip) {
    clip_uniform out;
    memset(&out, 0, sizeof(out));
    copy_rounded_rect(out.rect, out.radii, &clip->shape);
    memcpy(out.matrix, clip->to_shape, sizeof(out.matrix));
    out.offset_kind[0] = clip->to_shape[4];
    out.offset_kind[1] = clip->to_shape[5];
    out.offset_kind[2] = (float)clip->kind;
    return out;
}

/* ---- The draw ---- */

/* Changes an edge from CSS px to the nearest device pixel in the target. */
static uint32_t to_pixel(float edge, float pixel_ratio, uint32_t size) {
    const float pixel = floorf(edge * pixel_ratio + 0.5f);
    return pixel <= 0.0f ? 0 : pixel >= (float)size ? size : (uint32_t)pixel;
}

static void set_scissor(gpu_commands* gpu, const rkui_draw_command* command, float pixel_ratio,
                        uint32_t width, uint32_t height) {
    uint32_t left = 0;
    uint32_t top = 0;
    uint32_t right = width;
    uint32_t bottom = height;
    if (command->use_scissor) {
        const rkui_rect* area = &command->scissor;
        left = to_pixel(area->x, pixel_ratio, width);
        top = to_pixel(area->y, pixel_ratio, height);
        right = to_pixel(area->x + area->width, pixel_ratio, width);
        bottom = to_pixel(area->y + area->height, pixel_ratio, height);
    }
    gpu_set_scissor(gpu, left, top, right - left, bottom - top);
}

/* Draws the list to a color target of width x height device pixels.
 * `pixel_ratio` is the one of rkui_viewport. This renderer does not draw
 * opacity groups, so group_memory_limit stays 0. */
void ui_draw(gpu_commands* gpu, const rkui_draw_list* list, float pixel_ratio, uint32_t width,
             uint32_t height) {
    /* The size of the target in CSS px: the vertex shader divides by it. */
    const float target_size[2] = {(float)width / pixel_ratio, (float)height / pixel_ratio};
    uint32_t index;

    if (list->command_count == 0) {
        return; /* the arrays can be null */
    }
    if (list->changed) {
        gpu_upload_vertices(gpu, list->vertices, list->vertex_count * sizeof(rkui_vertex));
        gpu_upload_indices(gpu, list->indices, (size_t)list->index_count * list->index_size,
                           list->index_size);
    }
    gpu_set_vertex_uniform(gpu, target_size, sizeof(target_size));

    for (index = 0; index < list->command_count; ++index) {
        const rkui_draw_command* command = &list->commands[index];
        const clip_uniform clip = make_clip(&list->clips[index]);
        if (command->index_count == 0 || command->material > RKUI_MATERIAL_NINE_SLICE) {
            continue; /* nothing to draw, or a material of a later version */
        }
        /* One pipeline for each material, with the same blend state. */
        gpu_bind_pipeline(gpu, command->material);
        if (command->texture != 0) {
            const gpu_sampler sampler = command->material == RKUI_MATERIAL_TEXTURED
                                            ? GPU_SAMPLER_LINEAR_REPEAT
                                            : GPU_SAMPLER_LINEAR_CLAMP;
            gpu_bind_texture(gpu, (gpu_texture*)(uintptr_t)command->texture, sampler);
        }
        if (command->material >= RKUI_MATERIAL_TEXTURED) {
            const material_uniform material = make_material(list, &list->material_data[index]);
            gpu_set_fragment_uniform(gpu, 0, &material, sizeof(material));
        }
        gpu_set_fragment_uniform(gpu, 1, &clip, sizeof(clip));
        set_scissor(gpu, command, pixel_ratio, width, height);
        gpu_draw_indexed(gpu, command->index_count, command->index_offset, command->vertex_offset);
    }
}
```

Give the texture interface when you make the context, and draw after the
update in each frame:

```c
ui_get_textures(&desc.textures); /* before rkui_context_create */
```

```c
rkui_draw_list list;
memset(&list, 0, sizeof(list));
list.struct_size = sizeof(list);
if (rkui_set_viewport(ui, &viewport) == RKUI_OK && rkui_update(ui, delta_time) == RKUI_OK &&
    rkui_render(ui, &list) == RKUI_OK) {
    gpu_upload_textures(gpu); /* the pixels from update_texture */
    ui_draw(gpu, &list, viewport.pixel_ratio, target_width, target_height);
}
```

This code draws each list one time. When your engine keeps more than one
vertex buffer, for example one for each frame in flight, upload the list to
each buffer that does not have it yet.

## Screens with a high pixel density

One px of the draw list is one CSS px. For a screen with 2 device pixels in
each CSS px, give the viewport in CSS px and the ratio:

```c
rkui_viewport viewport;
memset(&viewport, 0, sizeof(viewport));
viewport.struct_size = sizeof(viewport);
viewport.width = (float)target_width / 2.0f;
viewport.height = (float)target_height / 2.0f;
viewport.pixel_ratio = 2.0f;
```

- The library makes the glyph images for this ratio and puts text and box
  edges on whole device pixels.
- The draw list stays in CSS px. Your renderer scales the positions and the
  scissor rectangles by the ratio, as `ui_draw` does. Do not scale `u`, `v`,
  the material data or the clips.
- Pointer positions are in CSS px too: divide device pixels by the ratio.
- A `pixel_ratio` of 0 means 1 for the library. `ui_draw` divides by the
  ratio, so give it 1 and not 0.

The SDL3 GPU backend does not scale the draw list. The samples use a ratio of
1 and a viewport in device pixels.

When the game also scales or moves the UI by itself, for example in a zoom
animation, set `rkui_viewport.bitmap_text_limit` to a value below 0. All text
then uses `RKUI_MATERIAL_GLYPH`, which stays sharp at other sizes. Only blurred
text shadows keep `RKUI_MATERIAL_GLYPH_COVERAGE`.

## Notes for each graphics API

**Vulkan**

- The y axis of Vulkan goes down, and `solid.vert` is for an axis that goes
  up. Use a viewport with a negative height, or remove the minus sign from
  the shader.
- The material uniform is larger than the 128 bytes that each device has for
  push constants. Write the uniforms to one buffer and bind it with dynamic
  offsets.
- A scissor offset below 0 is not valid. `to_pixel` keeps it in the target.

**D3D12**

- The input layout is `R32G32_FLOAT` at 0, `R32G32_FLOAT` at 8 and
  `R8G8B8A8_UNORM` at 16, with a stride of 20 bytes.
- Constant buffer views start at multiples of 256 bytes, so the uniforms use
  512 and 256 bytes in the upload buffer.
- The rows of a texture upload also start at multiples of 256 bytes. Copy the
  pixels row by row with `row_pitch`.

**OpenGL**

The [OpenGL backend](../backends/opengl/renderer.c) does all of this.

- GLSL for OpenGL has no `set`. The files in
  [backends/opengl/shaders](../backends/opengl/shaders) are for OpenGL 3.3. For
  OpenGL ES 3.0, put `#version 300 es` and the precision of `float`, `int` and
  `sampler2D` in place of the first line.
- The names of the uniform blocks are `block_Material_0` and `block_Clip_0`.
  Give them their bindings with `glUniformBlockBinding`.
- The origin of `glScissor` is the bottom left corner: give
  `height - bottom` as y.
- Draw with `glDrawElementsBaseVertex`, and give the index offset in bytes:
  `index_offset * index_size`. OpenGL ES 3.0 does not have this function: add
  `vertex_offset * sizeof(rkui_vertex)` to the offsets of the vertex
  attributes, and draw with `glDrawElements`.
- With 16-bit indices, a command can use index 65535. WebGL 2 always takes it
  as a primitive restart: set `index_size` to 4 there.
- In a texture that you draw into, the first row is the lowest one. Draw the
  picture of an opacity group upside down, so that it has its top row first as
  the images have.
- Before `glTexSubImage2D`, set `GL_UNPACK_ALIGNMENT` to 1, and
  `GL_UNPACK_ROW_LENGTH` to `row_pitch` divided by the bytes of a pixel.
- The first row of the pixels goes to v = 0, so do not flip the images.

## Check your renderer

- Text looks too thin, too bold or too bright: check that the target is not
  an `_SRGB` format, and that the glyph shader corrects the coverage.
- Small text is soft: check the pixel ratio, and that the target has exactly
  `width * pixel_ratio` pixels.
- Images have dark edges: check the blend state. The textures have
  premultiplied colors.
- Boxes are missing: check that each material has a pipeline, and that face
  culling is off.
- A faded panel shows with full opacity: `group_memory_limit` is not 0, but the
  renderer skips `RKUI_MATERIAL_GROUP`.
- Compare your picture with the [styles sample](../samples/styles/main.c),
  which shows each visual style. It saves a picture with
  `styles --screenshot styles.png`.

## Next steps

- [rakit_ui.h](../include/rakit_ui.h): the comments of the draw list structs
  and the materials.
- [ADR 0005](adr/0005-visual-style-materials.md): the materials.
- [ADR 0004](adr/0004-coverage-glyphs-for-small-text.md): the two kinds of
  glyphs.
- [ADR 0015](adr/0015-shape-edges.md): the soft edges and the clips.
- [ADR 0026](adr/0026-opacity-groups.md): the opacity groups.
