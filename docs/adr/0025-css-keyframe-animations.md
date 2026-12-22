# 25. CSS keyframe animations

Status: accepted (2026-12-22)

## Context

A loading spinner, a damage number, a "press start" text that pulses and an
icon from a sprite sheet move with no change of the state of the game.
Transitions ([ADR 0007](0007-transitions.md)) cannot do this: they need a new
value, run one time, and have no steps between the start and the end. The
milestone 1 specification put `@keyframes` out of its scope. The library gave
a warning for it and for `animation`, also in the style sheets of Tailwind
CSS, Bootstrap, Bulma and Pico.

A game also needs to know when an animation ends, for example to remove a
damage number after it faded out.

## Decision

1. Syntax: `@keyframes` with `from`, `to` and percentages, the `animation`
   shorthand and its eight longhands, with comma lists, as in CSS
   Animations 1. The rules can be in `@media`, `@supports` and `@layer`. The
   last rule with a name wins, and layers count as for style rules.

2. Properties: the ones that a transition can animate, with the same mixing of
   values. Another property in a keyframe, such as `display` or
   `background-image`, has no effect and gives a warning. The same is true for
   an image in `background` and an `italic` in `font`; the family of `font` and
   the style of `border` have no effect and no warning, because the shorthand
   always has them. A sprite sheet moves with `background-position` and
   `steps()`.

3. Values: a keyframe computes its values for each element, with its `em`,
   `var()` and `inherit`. A property with no value at 0% or 100% uses the
   value that the element has with no animation, or the one of the animation
   before it in the list. `!important` in a keyframe makes the declaration
   invalid, and an important declaration of the element wins over the
   animation.

4. Time: `rkui_update(dt)` moves the animations as it moves transitions, so a
   game pauses all of them with `dt` = 0, and one with
   `animation-play-state: paused`. An animation that an update finds starts at
   time 0 in that update. The animations of a new document start at its first
   update, which moves no time for them, so that the time to load a screen
   does not skip the start of its animations.
   The sum of the frame times is never exact: a time that is less than a
   millionth of an iteration away from a step, a keyframe or the end of an
   iteration counts as that place. Without this, a sprite sheet that repeats
   can show the empty place after its last image for one frame. A reversed one
   starts at that place, as in a browser: `steps(8, jump-none)` to the last
   image has no empty place.

5. Identity: an animation continues while its name stays in `animation-name`
   of its element. A change of its duration, delay, count, direction or timing
   function applies at the current time, as in a browser. A hot reload of the
   CSS also keeps the time, so an author can tune a running animation. An
   element with `display: none` has no animations, and they start again when
   it shows. To start an animation again from code, take its class away, call
   `rkui_update` with 0, and add the class.

6. Lists: a `data-for` copy keeps its animations by its position in the list,
   as it keeps its hover state and its transitions. When a game removes an
   item from the middle of a list, the items after it take over the animations
   of the positions before them. A list of short effects, such as damage
   numbers, needs a fixed number of places, each with `data-if`. A key for the
   items can come later with no change to existing pages.

7. End: the listener event `RKUI_EVENT_ANIMATION_END` has the name of the
   animation and the time of all its iterations, in new last fields of
   `rkui_event`. `data-on-animationend` calls a function of the game with
   values of the page, such as `remove_hit(hit.id)`. The event goes up to the
   root as in a browser. It comes in the update that reaches the end, before
   the library reads the data models: when the function removes the element, no
   frame shows it after its end. When the host has no memory for the event,
   the update gives `RKUI_ERROR_OUT_OF_MEMORY` and the next update gives it.

8. Transitions: a transition does not start for a property that an animation
   sets. A transition that runs already shows its value until its end, and the
   animation shows after it, as in a browser.

9. Work for each frame: the values go into the style as the values of
   transitions do. Paint properties, such as `transform`, `opacity` and
   colors, need no new layout and no memory allocation. `font-size`,
   `letter-spacing` and `line-height` run the full style step each frame. A
   paused animation, and one that waits for its delay or that ended, do not
   draw the screen again.

## Consequences

- `@supports (animation-name: spin)` becomes true.
- A page with `@keyframes` and `animation` now moves. Before, it stood still
  with a warning, so this is a new minor version
  ([ADR 0013](0013-semantic-versioning.md)).
- An endless animation makes a new draw list in each frame, also when nothing
  else changes. The cost grows with the size of the document, because the
  library copies the styles of the document each frame. Faster endless
  animations can come later with no change to pages.
- The library does not have start, iteration and cancel events,
  `animation-composition`, and animations that follow the scroll position.
  They can come later.

## Differences from Chrome

- `animation-timing-function: var(--name)` in a keyframe works. Chrome ignores
  it.
- Two keyframes of a rule at the same place: the later one wins for each
  property. When they have different timing functions, Chrome uses the first
  one for the way to that place.
- A property with `em` that has no value at 0% or 100%, together with an
  animation of `font-size`: the library uses the animated font size for the
  missing value, and Chrome the font size with no animation.
- `border` in a keyframe gives a border only when the element has a
  `border-style`, because the style cannot animate.
- `color: currentcolor` in a keyframe of a child is the color of its parent
  with no animation.
- At a time that is exactly a step of `steps()`, the library always shows the
  new step. Chrome can show the old one, because its numbers are not exact.
- Two animations of the same color, in which the second one has no value at 0%
  or 100%: the library mixes the colors, and Chrome adds them.
