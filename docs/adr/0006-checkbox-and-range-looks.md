# 6. Checkbox and range looks

Status: accepted (2026-12-07).

## Context

Milestone 1 has `input` elements of type checkbox and range (spec story 3).
Their first look had square shapes only, because the library had no rounded
boxes. The materials of ADR 0005 can now draw rounded boxes, borders and
rotated shapes with sharp edges.

The library has no `appearance` property and no `outline` property. The
focus decision of milestone 1 is "no built-in focus ring": an author shows
the focus with `:focus` styles. But the look of a checkbox covers all of its
box, so a `:focus` background does not show on it.

## Decision

1. Checkbox and range get the look of Chrome 158 on Linux, measured from
   headless Chrome screenshots at 8 device px for each CSS px, over a white
   and a black page. All shapes are ROUNDED_BOX commands.
2. Checkbox: the largest square in the middle of the border box, outer
   radius 2.5 px. Not checked: a white fill and a gray (#767676) border of
   1 px. Checked: a fill in the accent color and Chrome's check mark: the
   path (0.2, 0.5), (0.4, 0.7), (0.8, 0.2) of the square, with a stroke of
   0.16 of the square. One box makes the path: its local axes go along the
   two segments, so that its left border is the first segment and its bottom
   border the second. The corner is then exact, and no part of the mark is
   painted two times, which shows when the mark is not opaque (disabled).
   The ends are cut along the other segment, about 6 degrees off Chrome's
   square ends. The top and right borders of that box have a negative width
   (minus the size of the square), so that the inner shape goes out of the
   box on those sides and its soft edge leaves no line there.
   The radius and the border do not change with the size of the box. The
   check mark does.
3. Range: a track 8 px high with round ends in the middle of the box, filled
   with #efefef, with a border of 1 px of #767676 at alpha 0.5. The part up
   to the center of the thumb has the accent color and the same border. The
   thumb is a circle of 16 px in the accent color.
4. Accent color: an accent color that is not opaque is put over white, as in
   Chrome. When the contrast of the accent color with white is below 3, the
   check mark is dark (#3b3b3b). When its contrast with the light track
   (#efefef) is below 3, the track is dark (#3b3b3b) with a border of
   #858585, as in Chrome.
5. Disabled: Chrome's colors with alpha 0.3 over a light fill. Pressed
   (`:active`): Chrome's lighter blue (#3793ff), a darker border (#8d8d8d)
   and a lighter track (#f5f5f5), only with `accent-color: auto`. Chrome
   also changes a custom accent color when it is pressed, but with a formula
   that the library does not copy. Hover does not change the look, as in
   Chrome.
6. Focus: a checkbox or a range with the focus shows Chrome's focus ring: a
   dark (#101010) ring of 2 px and a white ring of 1 px out of it. On a
   checkbox, the dark ring goes from 3 px to 1 px out of the box, with an
   outer radius of 3 px. On a range, it goes from 1 px out of the box to 1 px
   in it, with an outer radius of 4 px. The ring shows only when the focus
   move came after input from a key or the gamepad (`rkui_navigate`,
   `rkui_accept`, `rkui_back`, `rkui_key`, `rkui_text_input`), or before any
   input, as `:focus-visible` in Chrome. A focus move after a pointer press
   shows no ring. A click on a control that has the focus already keeps its
   ring, and input from a key shows the ring of the control that has the
   focus, as in Chrome. Other elements keep the rule of milestone 1: no
   built-in focus ring.
7. The background and the border of the box still paint below the look, so
   an author can change them, the size of the box and `accent-color`.

## Consequences

- A checkbox or a range looks like Chrome's in the same document, also on a
  dark page.
- The look covers the author's background of a checkbox. Chrome does not
  paint that background at all. Without `appearance: none`, an author cannot
  remove the look yet.
- A pressed control with a custom accent color does not change its look.
- A host with its own ROUNDED_BOX shader must accept negative border widths
  as the reference shader does: a width of 0 or less paints no border, and
  the inner shape moves out by that width.
- Each shape of a look is its own draw command (ADR 0005, decision 4): a
  checked checkbox is 2 commands, a range 3, and a focus ring 2 more.
