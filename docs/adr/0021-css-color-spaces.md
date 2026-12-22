# 21. CSS color spaces

Status: accepted (2026-12-21)

## Context

Current CSS tools write colors in newer forms than `rgb()` and `hsl()`. For
example, Tailwind CSS 4 gives its palette in `oklch()`, and its opacity
modifiers are `color-mix(in oklab, currentcolor 20%, transparent)`. The library
gave a warning for these colors and did not use them.

The library draws in sRGB with 8 bits per channel: the draw list has RGBA8
vertex colors, and most game swapchains have the sRGB gamut. The new forms can
name colors that such a screen cannot show, and they change how a browser mixes
colors in a transition. The screens of an author must look the same in Chrome
and in the library.

## Decision

1. The library reads `lab()`, `lch()`, `oklab()`, `oklch()`, `color()` with the
   nine predefined RGB and XYZ spaces of CSS Color 4 (`xyz` is another name of
   `xyz-d65`), and `color-mix()` in each of these spaces and in `hsl` and
   `hwb`, with the four hue methods. `calc()` in a color and relative colors
   (`oklch(from ...)`) are not part of this change
   ([ADR 0022](0022-css-math-functions.md) adds `calc()`).

2. A color outside sRGB: the library converts it to sRGB and then limits each
   channel to the range from 0 to 1. Chrome does the same. CSS Color 4,
   section 13, describes another way, which makes the chroma smaller until the
   color fits. It keeps the hue better, but the colors then look different
   from Chrome, and an author who checks a screen in a browser sees other
   colors in the game.

3. Transitions: two legacy colors (a name, a hex color, `rgb()`, `hsl()` or
   `hwb()`) mix in sRGB, as before ([ADR 0007](0007-transitions.md), point 5).
   When one of the two is in another form, or has a `none` component, they mix
   in oklab with premultiplied alpha (CSS Color 4, section 12.1). So `red` to `blue` goes through
   `rgb(128, 0, 128)`, and `oklch(0.628 0.2577 29.23)` to `blue` goes through
   `rgb(140, 83, 162)`. For this, each color has one flag: legacy or not.

4. A computed color stays an sRGB color with 8 bits per channel. The draw list
   needs no more, the styles stay small, and the inspect functions still give
   `rgb()` or `rgba()`. One declaration uses `double` values from its text to
   its result, so a `color-mix()` of two `oklch()` colors mixes the colors
   that the author wrote, also when they are outside sRGB, and rounds one time.

5. `currentcolor` in a `color-mix()` stays open until the element has its
   color. The cascade keeps such a mix as a short list of steps in a table of
   the computed styles, each different mix one time. A style has the number of
   the mix next to the resolved color, so the paint code does not change. An
   inherited mix uses the color of the child, and a mix follows a transition of
   `color` in each frame. A document without such a mix has an empty table and
   does no extra work.

   The number of a mix comes from its content, so that a transition can compare
   the values of two cascades. The style keeps no tokens, because a change of a
   `style` attribute can free them.

6. Limits that keep the work of one value small: at most 32 `color-mix()`
   functions one inside the other, and at most 32767 different mixes with
   `currentcolor` in one document: half of the 16-bit numbers, so that the
   search for a free number is short. A deeper value gives the warning for a value
   that is not valid. A mix past the second limit keeps the color of the element
   that has its declaration.

## Consequences

- The computed value of a color outside sRGB is its limited color. A later
  transition, or a mix with `currentcolor` where `color` is such a color, starts
  from the limited color. Chrome keeps the full color, so the values between
  can differ.
- A transition from a mix with `currentcolor` starts from the color that it has
  at the start, and does not follow `color` after that. The goal follows it. The
  same is true for a start value of `currentcolor` when the goal is such a mix.
- A gradient still mixes its colors in sRGB, also between colors in the new
  forms. Chrome mixes such a gradient in oklab.
- The tests compare the library with Chrome 158. These differences stay:
  - For a hue method other than `shorter`, Chrome does not bring the hue of a
    converted color into the range from 0 to 360 degrees, so it can take the
    other way around. The library follows CSS Color 4, section 12.4.
  - Chrome can give a gray that comes from a lab-type space a hue in `hsl` or
    `hwb`, from the rounding of its conversion. The library gives it no hue.
- `prophoto-rgb` uses the power 1.8 for all values, as Chrome does. The
  specification has a straight line near black.
- The new forms are a new feature: a new minor version
  ([ADR 0013](0013-semantic-versioning.md)).
