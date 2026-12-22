# 7. Transitions

Status: accepted (2026-12-07).

## Context

Milestone 1 needs CSS `transition` on color, length, opacity and transform
properties (spec story 23), so that state changes such as a button hover are
smooth. The library has no clock: `rkui_update(dt)` gives the frame time, so
that the host controls game time and pause (spec: frame pipeline). The UI
author checks the screens in a browser, so the values must follow Chrome.

## Decision

1. Syntax: the `transition` shorthand and its four longhands, with comma
   lists, `all` and `none`, times in s and ms and negative delays. Timing
   functions: the keywords, `cubic-bezier()`, `steps()` with all step
   positions and `linear()` with up to 128 points. The computed values are
   the same text as in Chrome. A style keeps the tokens of each longhand and
   reads the items when it needs them, so that styles stay small.
2. Animated properties: all supported properties that a browser animates:
   colors, `opacity`, `transform`, `transform-origin`, lengths (sizes,
   margins, paddings, border widths, radii, gaps, `flex-basis`, `font-size`,
   `letter-spacing`, `line-height`), `flex-grow`, `flex-shrink`,
   `box-shadow`, `text-shadow` and `background-position`. Other properties
   change at once, as in Chrome.
3. Time: `rkui_update(dt)` first moves the running transitions forward by
   `dt`, then applies the changes of the frame. A change that the update
   finds starts its transition at time 0, so the frame shows the start
   value. `dt = 0` holds all values. A large `dt` goes to the end value.
4. Starting and stopping follow CSS Transitions 1, section 3: a new target
   starts from the current value; a transition back to its start is shorter
   by the part that it ran (reversing shortening, as Chrome); `display:
   none`, a removed element and a property that leaves `transition-property`
   stop transitions. The first style of a document or of a new element has
   no transition. A viewport or `@media` change starts transitions. A
   transition follows a data-for copy as hover does.
5. Mixing: colors with premultiplied alpha in sRGB (in oklab when one of them
   is not a legacy color, [ADR 0021](0021-css-color-spaces.md)); px with a
   percentage as a mixed length (px plus a percentage, as `calc()`), and
   other math functions with a percentage as a length formula
   ([ADR 0022](0022-css-math-functions.md)), which layout and paint resolve; `auto` and other keywords change at once. Transform lists mix
   function by function while the kinds are the same; from the first other
   kind, the rest of each list becomes one 2D matrix in parts (translate,
   rotate, shear, scale) that mix, as Chrome does. A percentage in a
   translate that goes into a matrix uses the border box of the last layout.
   Shadow lists get transparent shadows at the end of the shorter list.
   A color between currentcolor and another color keeps its part of
   currentcolor (CSS Color 5, color-mix()), so that it follows a transition
   of `color` in each frame; currentcolor on both sides has no transition of
   its own. A value past the end of a cubic-bezier() stays in the range of
   its property: lengths that cannot be negative, a padding or a gap of a
   mixed length, opacity from 0 to 1.
6. The document keeps the computed styles with no transitions (the
   after-change styles) and, while transitions run, the shown styles: a copy
   with the transition values. Color, `text-shadow` and `accent-color` go to
   the children that inherit them, by a bit per element that the cascade
   sets. `font-size`, `letter-spacing` and `line-height` change other values
   (em, text shape), so with them the cascade runs again each frame, with the
   transition values as overrides after the declarations of each element.
7. A frame with only paint properties (colors, opacity, transform, shadows,
   radii, positions) needs no new layout. A length gives a new layout of its
   document each frame. A frame with no running transition and `dt` of any
   value does no work.
8. Event: the listener event `RKUI_EVENT_TRANSITION_END` at the end of each
   transition, with the property name and the duration in new last fields of
   `rkui_event`. It goes up to the root as the other events. A transition
   that stops before its end gives no event (no transitionrun,
   transitionstart or transitioncancel). With no listener for the event,
   the library keeps no events. When the host has no memory for an event,
   the update gives RKUI_ERROR_OUT_OF_MEMORY and the next update gives it;
   time still moves, because each transition keeps room for its end record
   from its start.

## Consequences

- Hosts control time and pause with `dt` only. A host that wants to know when
  a fade-out ends listens for the transition end event.
- Each running transition keeps its start and end values (about 3 KB). A
  document with transitions keeps one more style array while they run.
- A style change with transitions costs about 4 times a style change with
  none (3000 elements with `transition: all`: about 130 ms to start in a
  release build). `docs/benchmarks.md` has the benchmarks.
- Lengths are 4 bytes larger, for the percentage of a mixed length.
- `font-size`, `letter-spacing` and `line-height` transitions run the full
  style step each frame, with allocations. The other properties need no
  allocation per frame after the first frame of a transition.
- The computed value of a transform between lists of other functions is
  `matrix()`, as in Chrome; other transform values keep their functions.
- Chrome decomposes a matrix in 3D with quaternions. For the 2D matrices of
  milestone 1 the parts give the same values, but a flip (a negative scale)
  can turn another way than in Chrome.
