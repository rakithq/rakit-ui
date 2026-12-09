# 15. Shape edges

Status: accepted (2026-12-09).

## Context

Rakit draws edges with coverage in the shaders, not with MSAA: MSAA needs
changes to the render target of the host, uses more GPU memory and is often
off on consoles. The materials of ADR 0005 already gave round corners,
circles, borders and turned boxes a coverage from the signed distance to the
shape over one screen pixel. A comparison with Chrome at 8x zoom showed
three places where Rakit still had hard steps:

- a box with a scale or a move by a part of a pixel used the solid material,
  so its edges had hard steps at part pixels;
- the quad of a shape ended at the shape, so an edge at a part pixel lost
  the outer half of its soft edge (the bottom row of a checkbox);
- the line where two border sides of different colors meet had hard steps.

Chrome also does not draw a box at its layout place: it moves the edges of
each box to whole device pixels first. A box at x = 10.5 px is drawn at
11 px with a sharp edge.

## Decision

1. The edges of each box and of each overflow clip move to the nearest
   whole device pixel (the pixel ratio of the viewport) in the space of the
   box, before its transform, as Chrome does. Halves go up. A size above
   1/16 device pixel that would snap to 0 keeps one device pixel, as in
   Chrome, so a thin line stays. A box with no transform, or with a
   transform that moves it by whole device pixels only, then has sharp
   straight edges at each pixel ratio. The layout values (`rkui_element_get_layout`) do not
   change.
2. The look of a checkbox or a range (ADR 0006) moves its top left corner
   to a whole device pixel and keeps its size, as Chrome places the look of
   a form control.
3. A box under another transform draws with the rounded box material and
   no radius, so its edges get coverage. The quad of each material with a
   shape gets 1 px more on each side when a side is not on a whole device
   pixel after the transform, so the soft edge outside the shape is in the
   quad. The SDL3 GPU renderer rounds
   each edge of a scissor to the nearest pixel; a cast cut the last column
   and row.
4. An overflow clip whose edges can be at part pixels after the transform
   (a round clip, or a transform that is not a move by whole device pixels)
   uses the shape clip, so its children get the soft edge of the clip, and
   its scissor keeps one device pixel more on each side for that edge. A
   command has only one shape clip: in nested clips, an outer shape clip
   that is inside the inner clip stays, and else the inner one takes its
   place and the outer one cuts with its scissor only, inside its soft
   edge.
5. Near a square corner, the coverage is the part of the pixel inside each
   of the two edges multiplied, as the area of a pixel at a corner is. The
   distance to the corner gave that pixel too much coverage. Round corners
   keep the distance.
6. The border color of a pixel blends the colors of the two nearest sides by
   the screen distance to the line from the outer corner to the inner
   corner, over one pixel. The parts of the sides are linear in the local
   point, so the shader gets their screen derivatives from the derivatives
   of the point, not from `ddx` of the blend.
7. The CPU copy of the shaders in the test support draws each triangle as a
   GPU does (positions on a grid of 1/256 pixel, the top-left rule, scissors
   rounded as the renderer rounds them), and image tests compare boxes,
   borders, turned boxes, clips, thin lines, checkboxes and ranges with
   Chrome at pixel ratios 1, 1.25, 1.5, 2 and 2.5
   (`scripts/record-browser-images.py NAME@SCALE`).

## Consequences

- Straight edges on whole device pixels stay sharp, and edges at part
  pixels are soft over one device pixel, at each pixel ratio. The width of
  the soft edge comes from the screen derivatives, so it stays one device
  pixel when the host scales the draw list.
- A box with a transform that is not a move by whole device pixels is one
  command with material data, so it does not share a command with the boxes
  next to it. This holds for each box under such a transform: a dialog
  centered with `translateX(-50%)` and an odd width draws one command for
  each of its boxes. A later change can let these boxes share commands with
  shape data for each vertex in a new array at the end of the draw list.
- The snap uses `rkui_viewport.pixel_ratio`. A host that scales the draw
  list by another amount (for example in an animation) gets soft straight
  edges at part pixels.
- Known differences from Chrome: Chrome draws an elliptical edge about
  0.25 px inside the exact ellipse, and Rakit draws the exact ellipse.
  Chrome draws the radius and the check mark of its control looks with other
  rounding at pixel ratios other than 1. Chrome snaps the content of a box
  with a transform from the origin of its layer, and Rakit from the origin
  of the page, so their edges can be up to 1 device pixel apart. Rakit draws
  the background of a box with a soft overflow clip and its clipped
  children one after the other, so a thin line of the background shows at
  the soft edge of the clip; Chrome masks them together. At pixel ratios
  that are not whole numbers, Chrome also lays out text and draws its small
  checkbox look in other ways, so the image tests do not compare those
  there.
- The image tests check the renderer through the CPU copy of the shaders.
  No test runs the SDL3 GPU renderer itself: a change to its scissor rule
  must change the CPU copy too.
- There is no GL 3.3 backend yet. The coverage needs only `ddx`, `ddy` and
  arithmetic, so a GL backend can use the same shaders.
