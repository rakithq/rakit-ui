# 26. Opacity groups

Status: accepted (2026-12-22)

## Context

[ADR 0005](0005-visual-style-materials.md) multiplies `opacity` into the color
of each part of an element. When a panel fades, its background shows through
its image, and the image shows through its text. A browser draws the panel as
one picture first, and then fades the picture. The difference shows in each
fade of a card, a menu or a dialog.

To draw a picture, a renderer needs a texture, memory for it, and a render pass
of its own. The library does not call a graphics API, so the draw list must
tell the renderer what to do. A renderer that was written before this decision
must still show a correct screen.

## Decision

1. A group: an element with `opacity` between 0 and 1 is a group when parts of
   it can overlap. The draw list has the commands of its content, and one
   command that draws the finished picture with the opacity
   (`RKUI_MATERIAL_GROUP`). The new array `groups` of `rkui_draw_list` gives
   the rectangle of each picture and the commands that belong to it.

2. Only when it shows: the library compares the rectangles of the parts. When
   none of them overlap, the opacity goes to the colors as before, and the
   draw list is the same as without groups. (With faded elements in each other
   that have no group, an alpha can differ by a rounding step.) So one faded
   box, icon or text costs nothing more. A box with a border over its
   background, or with a shadow, has parts that overlap. The glyphs of one text count as one part. An element
   with more than 16 parts gets a group with no comparison, because a group is
   always correct.

3. The host asks for it: `group_memory_limit`, the new last field of
   `rkui_context_desc`, is the most memory for the pictures of one draw list.
   0 is the default and gives no groups. A renderer skips a material that it
   does not know, so without this setting an old renderer would show a faded
   panel with full opacity.

4. The limit: the library counts 4 bytes for each device pixel, with the width
   and the height of each picture rounded up to 64
   (`RKUI_GROUP_SIZE_STEP`). The step lets a renderer keep its texture while a
   panel changes its size a little. An element that does not fit fades as
   without groups, and the first one gives a warning.

5. The order: the command of a group comes before its content, so a renderer
   goes over the draw list one time and skips the content. In the array
   `groups`, a group comes after the groups in it, so a renderer draws the
   pictures in the order of the array.

6. The picture: its rectangle is on whole device pixels, and it is cut to the
   viewport and to the clips of the content. The vertices have their transform
   already, so one pixel of the picture is one pixel of the screen, and text
   stays as sharp as before. The clips stay on the commands of the content.

7. The SDL3 GPU renderer draws the pictures in
   `rkui_sdl3_gpu_renderer_upload`, before the render pass of the host. So a
   host changes nothing but the setting. It keeps one texture for each group of
   the last draw list, and releases the ones that a new draw list does not
   use. When `changed` is 0, it draws no picture again. The pictures use the
   shader of `RKUI_MATERIAL_TEXTURED`.

8. A change of only text ([ADR 0014](0014-incremental-updates.md)): text in a
   group makes the library build the full draw list again, because the group
   can get another size. It does the same for text in a faded element with
   more parts, also when they do not overlap, because the new text can be
   longer. Text outside of faded elements, and an element that is only one
   faded text, keep the fast way.

## Consequences

- A new field, a new array and a new material, all at the end: a new minor
  version ([ADR 0013](0013-semantic-versioning.md)).
- A renderer of a game needs a render target for groups. The guide for custom
  renderers has the steps ([custom-renderer.md](../custom-renderer.md)).
- A fade of a full screen of 1920 x 1080 pixels needs about 8 MB for each
  group. Groups in groups each need their own picture.
- The comparison uses rectangles that are parallel to the axes. Two parts that
  only touch with the corners of these rectangles, such as two turned boxes,
  get a group that they do not need.
- `filter`, `backdrop-filter` and `mix-blend-mode` need pictures too. They can
  use the same groups later.

## Differences from Chrome

- An inline element with `opacity` is a group with its background and its text.
  An `inline-block`, an image or a positioned element in it fades as a part of
  its own, so the background of the inline element shows through it.
- The glyphs of one text count as one part. When they overlap, because of a
  negative `letter-spacing` or a small `line-height`, and nothing else in the
  element overlaps, the text is darker where they cross.
