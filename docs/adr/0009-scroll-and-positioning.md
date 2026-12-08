# 9. Scroll and positioning

Status: accepted (2026-12-08).

## Context

Milestone 1 needs `position: relative` and `absolute` with `top`, `right`,
`bottom`, `left` and `z-index`, so that a UI author can place overlays and
badges, and `overflow: hidden` and `scroll`, so that long lists stay inside
their panel (spec stories 17 and 18). A player scrolls with the mouse wheel,
and gamepad focus must not go to an element that the player cannot see.
The draw list has a scissor rectangle for each command, but an author also
gives panels round corners and transforms. The UI author checks the
screens in Chrome, so boxes, scroll sizes, paint order and hit tests follow
Chrome.

## Decision

1. Positioning: `position: static | relative | absolute` and the four
   insets with the `inset` shorthand. A relative box moves by its insets
   after layout, with its children and the glyphs of its inline content. An
   absolute box is out of the flow: it is laid out after the flow, in the
   padding box of the nearest positioned parent, or of the viewport, with
   the rules of CSS 2, sections 10.3.7 and 10.6.4 (fill between two insets,
   shrink to fit, auto margins, static place in block flow and as the only
   item of a flex container). An absolute box is block-level. `fixed` and
   `sticky` are not supported. Insets animate with transitions.
2. Scroll containers: an element with `overflow` hidden, scroll or auto on
   an axis. It is the root of a block formatting context, and as a flex
   item it has no automatic minimum size. Its scroll size is the scrollable
   overflow as Chrome gives it: the padding box, the margin boxes of the
   children in the flow and its lines with the end padding after them, and
   the border boxes of the boxes that it scrolls. Transforms do not add to
   it. The offset stays between 0 and the scroll size less the padding box.
   No scrollbar is drawn, and none takes space, as Chrome with
   `--hide-scrollbars` (the browser fixtures use it).
3. Input: `rkui_pointer_wheel(context, x_delta, y_delta, &used)` with deltas
   in CSS px; the host changes wheel notches or a stick to px. The nearest
   scroll container under the pointer that can still move in the direction
   of a delta takes it (scroll chaining); with no pointer in the viewport,
   the scroll containers around the focused element. Only an axis with
   overflow scroll or auto takes the wheel. `rkui_element_set_scroll` sets
   an offset from code (also on overflow hidden). Offsets show at the next
   update, which finds the hover again under a pointer that did not move.
   There is no smooth scroll.
4. Focus: a focus move from `rkui_navigate` or `rkui_set_focus` scrolls each
   scroll container around the element, from the nearest out, by the least
   amount that shows the whole element (its top left corner when it is
   larger). The scroll comes at the next update, after the layout of the
   focus style, so that an element that grows with `:focus` shows whole; a
   wheel or `rkui_element_set_scroll` after the focus move wins over it.
   Spatial navigation takes a candidate out of the viewport when a scroll
   container around it is in the viewport, so that a gamepad reaches the
   next row of a panel at the edge of the screen. Chrome's `focus()` centers an element that is out of view and
   does not move one that shows in part; a gamepad list needs the next item
   to show whole, so the library differs here. A focus from a pointer press
   does not scroll.
5. Paint order: CSS 2, Appendix E with no floats. A layer is a positioned
   box or a box that makes a stacking context (a positioned box or a flex
   item with a z-index, opacity under 1, a transform). Each stacking context
   paints its own box, its layers with a negative z-index, its flow, its
   layers with z-index auto or 0 in tree order, then the positive ones.
   `z-index` sorts only a positioned box or a flex item. An inline box that
   is not atomic is never a layer: it paints in its line.
   One walk (`PaintWalk`, src/core/paint_order.hpp) gives the order to
   paint and to hit tests, so that the pointer always gets the box that is
   drawn on top. A transformed box now paints over a later sibling in the
   flow, as in Chrome (M1-20 kept document order).
6. Clips: a scroll container and `overflow: clip` clip their content to the
   padding box, on each axis that does not show the overflow. Overflow has
   no effect on an inline box that is not atomic, as in Chrome. An absolute
   box is in the clip of a box only when that box is on its chain of
   containing blocks. The scissor gets the bounding box of the clip after
   the transforms. When the padding box has round corners (the border radii
   less the borders) or a transform turns it, the command also gets a shape
   clip in the new `rkui_draw_list.clips` array: a rounded rectangle and the
   2D matrix from draw list px to its space. The reference shaders multiply
   the alpha by its coverage, so a host that does not read the array gets
   square corners. Hit tests use the same clips.

## Consequences

- When shape clips nest, a command gets only the nearest one; an outer one
  clips as its bounding box. A child that reaches into a round corner of an
  outer panel through a round inner panel can show there.
- `z-index` does not animate, and the computed value of an inset is the
  specified value, not the used px that Chrome gives for a positioned box.
- An absolute box inside a run of inline content gets the static place of a
  block after the lines, not its place on the line.
- Each layer finds its transform, opacity and clips from its parents, so a
  page with many layers deep in the tree costs more paint time (the
  benchmarks ticket measures it).
- A scroll offset change runs the layout again.
- Spatial navigation does not give positioned boxes the priority of their
  own paint layers, as Chrome does.
- A relative inline box that goes over more than one line holds absolute
  boxes in the bounding box of its parts, not in its first and last parts.
