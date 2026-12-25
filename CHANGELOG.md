# Changelog

The changes in each release. The rules for the version numbers are in
docs/adr/0013-semantic-versioning.md.

## 0.7.0 (2026-12-25)

Rakit UI now runs in a web page: try it at
<https://rakithq.github.io/rakit-ui/>. The text of a high button is now in its
middle, as in a browser, so some screens can look different. Read "Breaking
changes" before you update.

The source of a game needs no change, because the C API only has additions.
Before 1.0, a program works only with the minor version that it was compiled
with, so compile the game again with the new header.

### Breaking changes

- **ui:** a `<button>` that is higher than its content shows the content in the
  middle of its height, as a browser does. Before, the content was at the top
  ([#91](https://github.com/rakithq/rakit-ui/pull/91))
  - When you moved the text down by hand, for example with a larger
    `padding-top`, remove that space. It now adds to the centering.
  - Text next to a high button on the same line can move, because it follows the
    text of the button.
  - A button with `display: flex` or `display: grid` does not change. To keep
    the content at the top, put it in one element, and give the button
    `display: flex; justify-content: center; align-items: flex-start`.

### Features

- **web:** a [demo page](https://rakithq.github.io/rakit-ui/) where you change the
  HTML and the CSS of a game menu, a HUD or visual styles, and the library draws
  the result at once. It compares the visual styles with the drawing of your
  browser, and makes links that keep your changes. It also works on a phone and
  with a gamepad, but nobody tested it on Android or with a real gamepad yet.
  The code is in
  [web/](https://github.com/rakithq/rakit-ui/tree/v0.7.0/web)
  ([#93](https://github.com/rakithq/rakit-ui/pull/93),
  [#94](https://github.com/rakithq/rakit-ui/pull/94),
  [#95](https://github.com/rakithq/rakit-ui/pull/95),
  [#97](https://github.com/rakithq/rakit-ui/pull/97))
- **ui:** draw sharp and fast in WebGL 2 with the OpenGL backend
  ([#92](https://github.com/rakithq/rakit-ui/pull/92))
  - `rkui_opengl_renderer_set_pixel_ratio` makes a sharp picture on a screen
    with more than one device pixel for each CSS px.
  - `rkui_opengl_renderer_set_state_saving` turns off the save of the OpenGL
    state, which is slow in a browser. The default is on, as before.
  - See
    [In a web page](https://github.com/rakithq/rakit-ui/blob/v0.7.0/docs/getting-started.md#in-a-web-page).
  - It was tested in Chrome and Firefox on Windows, and in Safari on an iPhone.
    Nobody tested it on Android yet.

### Fixes

- **ui:** draw large text with no small light dots or thin lines next to its
  letters. When you have your own renderer, make sure that it copies the texture
  updates of a frame in the order of the calls, because they can now overlap.
  See [Draw with your own renderer](https://github.com/rakithq/rakit-ui/blob/v0.7.0/docs/custom-renderer.md)
  ([#96](https://github.com/rakithq/rakit-ui/pull/96))

## 0.6.0 (2026-12-24)

An engine that draws with OpenGL can use Rakit UI without writing a renderer.
Existing pages work and look the same as in 0.5.0, and `rakit_ui.h` has no
changes other than the version number. Before 1.0, a program works only with the
minor version that it was compiled with, so compile the game again with the new
header.

### Features

- **ui:** draw with OpenGL 3.3 core or later, and with OpenGL ES 3.0 or later
  ([#88](https://github.com/rakithq/rakit-ui/pull/88))
  - Link the new CMake target `rakit::ui_opengl`, and give the renderer the
    function that finds the OpenGL functions, for example
    `SDL_GL_GetProcAddress`. It needs no SDL, no OpenGL loader library and no
    shader compiler. See
    [Draw with OpenGL](https://github.com/rakithq/rakit-ui/blob/v0.6.0/docs/getting-started.md#draw-with-opengl).
  - It works in the OpenGL context of the engine, and puts back the OpenGL state
    that it changes.
  - It draws all that the SDL3 GPU renderer draws, also panels that fade as one
    picture.
  - The new sample `opengl_menu` shows the menu over a 3D scene in plain OpenGL.
  - It was tested on Linux with Mesa, and on Windows with an NVIDIA RTX 2060 and
    an Intel HD Graphics 4600. Nobody tested it on AMD, on Android or in a
    browser yet.

### Fixes

- **ui:** draw nothing with the SDL3 GPU renderer when the textures of a frame
  are gone, for example when the game destroys a context and draws a new one
  before its first `rkui_update`. Before, the renderer read memory that was free
  ([#88](https://github.com/rakithq/rakit-ui/pull/88))
- **ui:** draw the new frame with the SDL3 GPU renderer after an upload that got
  no memory for a texture. Before, the old frame could stay until the page
  changed again ([#88](https://github.com/rakithq/rakit-ui/pull/88))
- **ui:** draw box shadows without dark dots on an Intel HD Graphics 4600 with
  OpenGL on Windows. When your own OpenGL renderer has a copy of the shadow
  shader, copy
  [the new one](https://github.com/rakithq/rakit-ui/blob/v0.6.0/backends/opengl/shaders/shadow.frag)
  ([#88](https://github.com/rakithq/rakit-ui/pull/88))

## 0.5.0 (2026-12-24)

A page can call the game at the moment of the press, and a panel fades as one
picture, as in a browser. The source of a game needs no change, because the C
API only has additions. Before 1.0, a program works only with the minor version
that it was compiled with, so compile the game again with the new header.

A click on an item of a list can act in a different way. Read "Breaking
changes" before you update.

### Breaking changes

- **ui:** when a list (`data-for`) gets more or fewer items while the player
  holds the button down on something in one of its items, the release gives no
  click ([#85](https://github.com/rakithq/rakit-ui/pull/85)).
  - Before, the click went to the item that was in that place at the release.
    When an item before it was gone, that was the wrong item.
  - The click is lost also when the held item did not move, for example when
    the game adds an item at the end of the list during the press. Then the
    player must click again.
  - This is for the pointer and for the accept button. A checkbox in the list
    does not change its value either. A button that is not in the list keeps
    its click.
  - The number of items includes the ones that `data-if` hides. When `data-if`
    hides the held item and shows another one in its place, there is also no
    click.
  - If a list in your game changes often while the player clicks in it, use
    `data-on-press` in place of `data-on-click`: it does not wait for the
    release.

### Features

- **ui:** call a function at the press and at the release of a button, with
  `data-on-press` and `data-on-release`. A click comes only when the button goes
  up, and that feels late for a card or a fire button. See
  [Press, release or click](https://github.com/rakithq/rakit-ui/blob/v0.5.0/docs/web-developers.md#press-release-or-click)
  ([#85](https://github.com/rakithq/rakit-ui/pull/85))
- **ui:** fade a panel with `opacity` as one picture, so its parts do not show
  through each other ([#83](https://github.com/rakithq/rakit-ui/pull/83))
  - It is off until the game sets `group_memory_limit` in `rkui_context_desc`,
    for example to 64 MB.
  - The SDL3 GPU renderer draws these pictures. Your own renderer must draw
    them before you set the limit: see
    [Opacity groups](https://github.com/rakithq/rakit-ui/blob/v0.5.0/docs/custom-renderer.md#opacity-groups).

### Changes in existing pages

- `data-on-press` and `data-on-release` call their functions. 0.4.0 ignores
  them and gives a warning ([#85](https://github.com/rakithq/rakit-ui/pull/85)).

In the C API, `RKUI_EVENT_PRESS` and `RKUI_EVENT_RELEASE` are new events, and
`rkui_event` does not change ([#85](https://github.com/rakithq/rakit-ui/pull/85)).
`rkui_context_desc` has the new last field `group_memory_limit`, and
`rkui_draw_list` has the new last fields `groups` and `group_count`. A language
binding that has its own copy of these two structs needs the new fields.
`rkui_draw_group`, `RKUI_MATERIAL_GROUP` and `RKUI_GROUP_SIZE_STEP` are new
([#83](https://github.com/rakithq/rakit-ui/pull/83)).

### Fixes

- **ui:** fade an `inline-block` or an image in an inline element with
  `opacity`. Before, it stayed at full opacity ([#83](https://github.com/rakithq/rakit-ui/pull/83))
- **ui:** give a click the values of the item that the player sees, when
  `data-if` hides one item of a list and shows another one that looks the same.
  Before, the function got the values of the hidden item ([#85](https://github.com/rakithq/rakit-ui/pull/85))

## 0.4.0 (2026-12-22)

CSS animations run, the `background` shorthand works, and pages load faster.
The source of a game needs no change, because the C API only has additions.
Before 1.0, a program works only with the minor version that it was compiled
with, so compile the game again with the new header.

An existing page can look different or act in a different way. Read "Breaking
changes" and "Changes in existing pages" before you update.

### Breaking changes

- **ui:** `disabled="{{locked}}"` follows its value: the element is disabled
  only while the value is true. Before, it was always disabled, as in HTML
  ([#78](https://github.com/rakithq/rakit-ui/pull/78)).
  - Look for `disabled="{{` in your pages. While the value is false, the player
    can now focus and click such a button. The same is true when the name is not
    bound, and the log then has an error, as before.
  - To disable an element always, write `disabled` with no value.
  - `disabled="false"` and a value with other text, such as
    `disabled="x {{locked}}"`, still always disable.

### Features

- **ui:** run CSS keyframe animations: `@keyframes`, the `animation` properties,
  and `data-on-animationend` ([#79](https://github.com/rakithq/rakit-ui/pull/79))
- **ui:** hide passwords, let `disabled` follow a value, and give a warning for
  unknown `data-on-` names ([#78](https://github.com/rakithq/rakit-ui/pull/78))
- **ui:** read the `background` shorthand and up to 8 box shadows ([#77](https://github.com/rakithq/rakit-ui/pull/77))

### Changes in existing pages

CSS and HTML that 0.3.0 ignored or did in part now has its full effect. 0.3.0
gives a warning for each of these, so read its warnings to find the places in
your pages:

- `background` sets the color, the image, the position, the size and the
  repeat. A part that it does not name gets its initial value, so a
  `background` can also remove the `background-color` or the
  `background-image` of an earlier rule ([#77](https://github.com/rakithq/rakit-ui/pull/77)).
- `animation` moves the element. An animation with `infinite` makes the UI draw
  each frame, so take out the ones that the player does not see ([#79](https://github.com/rakithq/rakit-ui/pull/79)).
- A `box-shadow` shows its first 8 shadows. Before, it showed 4 ([#77](https://github.com/rakithq/rakit-ui/pull/77)).
- `<input type="password">` shows a bullet for each character, or `*` when its
  font has no bullet. Before, it showed the text. The bound value is still the
  text ([#78](https://github.com/rakithq/rakit-ui/pull/78)).

0.3.0 gives no warning for these:

- `@supports` is true for `background` and `animation`, so the rules in it
  apply, and the rules in `@supports not` do not ([#77](https://github.com/rakithq/rakit-ui/pull/77), [#79](https://github.com/rakithq/rakit-ui/pull/79)).
- `transition: background 0.2s` runs, so a change of the background color or
  position takes that time. Before, it changed at once ([#77](https://github.com/rakithq/rakit-ui/pull/77)).
- `background-position` and `transform-origin` with the words in an order that
  CSS does not permit, such as `10px left` or `top 10px`, have no effect and
  give a warning, as in Chrome. Write `left 10px` or `10px top` ([#77](https://github.com/rakithq/rakit-ui/pull/77)).
- `data-on-animationend` calls its function. Another unknown name, such as
  `data-on-hover`, still does nothing, but now gives a warning ([#78](https://github.com/rakithq/rakit-ui/pull/78), [#79](https://github.com/rakithq/rakit-ui/pull/79)).

In the C API, `RKUI_EVENT_ANIMATION_END` is a new event, and `rkui_event` has
the new last fields `animation_name` and `animation_name_length`. A language
binding that has its own copy of `rkui_event` needs these two fields.
`rkui_element_get_computed_style` accepts the `animation-` properties. No other
struct and no function changes ([#79](https://github.com/rakithq/rakit-ui/pull/79)).

### Fixes

- **ui:** make the style cascade and the CSS value check faster. The benchmark
  `parse`, which loads a page, takes about 15% less time than in 0.3.0 ([#75](https://github.com/rakithq/rakit-ui/pull/75))
- **ui:** do not read freed memory after a hover for which the host had no
  memory, on a page with `var()` in a `transition` ([#79](https://github.com/rakithq/rakit-ui/pull/79))

### Documentation

- add a section about animations to [Rakit UI for web developers](https://github.com/rakithq/rakit-ui/blob/v0.4.0/docs/web-developers.md#animations) ([#79](https://github.com/rakithq/rakit-ui/pull/79))

## 0.3.0 (2026-12-22)

Rakit UI reads much more of current CSS: grid, `calc()`, cascade layers,
nested rules, the new color functions and most selectors. The source of a
game needs no change, because the C API has no new and no removed functions.
Before 1.0, a program works only with the minor version that it was compiled
with, so compile the game again with the new header.

An existing page can look different, because CSS that gave a warning before
now applies. See "Changes in existing pages" below.

### Features

- **ui:** add CSS grid layout ([#70](https://github.com/rakithq/rakit-ui/pull/70))
- **ui:** add auto-fill, dense placement and inline-grid ([#71](https://github.com/rakithq/rakit-ui/pull/71))
- **ui:** add inline-flex, aspect-ratio and fit-content sizes ([#68](https://github.com/rakithq/rakit-ui/pull/68))
- **ui:** read `@layer`, `@supports`, nested rules and `@property` ([#67](https://github.com/rakithq/rakit-ui/pull/67))
- **ui:** read calc() and the other CSS math functions ([#58](https://github.com/rakithq/rakit-ui/pull/58))
- **ui:** read the lab(), lch(), oklab(), oklch(), color() and color-mix() color functions ([#57](https://github.com/rakithq/rakit-ui/pull/57))
- **ui:** read the logical names of sides, corners and sizes ([#64](https://github.com/rakithq/rakit-ui/pull/64))
- **ui:** match :not(), :nth-child(), sibling combinators and form states ([#63](https://github.com/rakithq/rakit-ui/pull/63))
- **ui:** read :root, :host and pseudo-elements in selectors ([#62](https://github.com/rakithq/rakit-ui/pull/62))

### Changes in existing pages

These changes bring the result closer to Chrome. To find most of the places in
your pages, read the warnings that 0.2.0 gives for them: a value, a selector or
a rule that 0.3.0 can read now has an effect.

- `display: grid` and `display: inline-flex` make a grid and an inline box.
  Before, the element was a block ([#68](https://github.com/rakithq/rakit-ui/pull/68), [#70](https://github.com/rakithq/rakit-ui/pull/70)).
- Rules in `@layer` and `@supports`, nested rules, and rules with `:root` or
  the new selectors apply. Before, the library skipped them ([#62](https://github.com/rakithq/rakit-ui/pull/62), [#63](https://github.com/rakithq/rakit-ui/pull/63), [#67](https://github.com/rakithq/rakit-ui/pull/67)).
- A list such as `a, b::before` applies to `a`. Before, the library skipped
  the full rule. It still does not draw pseudo-elements ([#62](https://github.com/rakithq/rakit-ui/pull/62)).
- Logical names such as `margin-inline-start` and `inline-size` apply ([#64](https://github.com/rakithq/rakit-ui/pull/64)).
- The declaration after a nested rule applies ([#65](https://github.com/rakithq/rakit-ui/pull/65)).
- A length over 16777216px becomes 16777216px. Before, the declaration had no
  effect, so `border-radius: 2147483647px` gave square corners ([#68](https://github.com/rakithq/rakit-ui/pull/68)).

0.2.0 gives no warning for these three:

- A flex item with a percentage of an auto height does not stretch, and an
  `inline-block` can use a percentage of the height of its container ([#68](https://github.com/rakithq/rakit-ui/pull/68)).
- A selector compares the values of HTML attributes such as `lang` in any
  case, and the `s` flag, as in `[title=x s]`, is not valid ([#63](https://github.com/rakithq/rakit-ui/pull/63)).
- A transition to or from a color with `none`, such as `rgb(none 200 0)`,
  mixes in oklab ([#57](https://github.com/rakithq/rakit-ui/pull/57)).

In the C API, `rkui_document_query_selector` and
`rkui_document_query_selector_all` accept the new selectors, and
`rkui_element_get_computed_style` accepts the logical names. Before, they gave
`RKUI_ERROR_INVALID_ARGUMENT` ([#62](https://github.com/rakithq/rakit-ui/pull/62), [#63](https://github.com/rakithq/rakit-ui/pull/63), [#64](https://github.com/rakithq/rakit-ui/pull/64)).

### Fixes

- **ui:** keep the declaration after a nested CSS rule ([#65](https://github.com/rakithq/rakit-ui/pull/65))
- **ui:** do not run the layout again after a hover that changes only a color ([#69](https://github.com/rakithq/rakit-ui/pull/69))
- **sdl3:** keep the scissor in the render target, so that a clip that is partly out of the target is correct ([#60](https://github.com/rakithq/rakit-ui/pull/60))
- **shaders:** make the HLSL reference shaders compile with dxc and fxc ([#60](https://github.com/rakithq/rakit-ui/pull/60))
- **samples:** scale the round clips with the content in `text --scale` ([#60](https://github.com/rakithq/rakit-ui/pull/60))
- **build:** download FreeType from a second address when the first one does not answer ([#66](https://github.com/rakithq/rakit-ui/pull/66))

### Documentation

- add [Getting started](https://github.com/rakithq/rakit-ui/blob/v0.3.0/docs/getting-started.md) and [Draw with your own renderer](https://github.com/rakithq/rakit-ui/blob/v0.3.0/docs/custom-renderer.md) ([#59](https://github.com/rakithq/rakit-ui/pull/59))
- add [Rakit UI for web developers](https://github.com/rakithq/rakit-ui/blob/v0.3.0/docs/web-developers.md) ([#72](https://github.com/rakithq/rakit-ui/pull/72))

## 0.2.0 (2026-12-21)

Controls can name their sounds in CSS, and the game plays each name with
its own audio library. A game that does not set `rkui_context_desc.sounds`
plays no sounds and needs no change to its code. Before 1.0, a program works
only with the minor version that it was compiled with, so compile the game
again with the new header.

### Features

- **ui:** give hover, focus, press, click, back and input sounds to the game ([#54](https://github.com/rakithq/rakit-ui/pull/54))
- make the text rasterizer a build option with a user config file ([#50](https://github.com/rakithq/rakit-ui/pull/50))

### Fixes

- **desktop:** reload all documents when a new document reads a changed style sheet ([#53](https://github.com/rakithq/rakit-ui/pull/53))
- **ui:** read the rgb(), rgba(), hsl(), hsla() and hwb() color functions ([#51](https://github.com/rakithq/rakit-ui/pull/51))
- **ui:** give the loaded document handle in listener events after a hot reload of the HTML file ([#54](https://github.com/rakithq/rakit-ui/pull/54))

## 0.1.1 (2026-12-20)

A fix release for Windows. The SDL3 GPU backend of 0.1.0 did not compile
with MSVC, so the backend and the samples did not build on Windows, and the
samples did not find the SDL3 DLL. The C API and the ABI do not change.

### Fixes

- **samples:** put the SDL3 DLL next to the samples on Windows ([#48](https://github.com/rakithq/rakit-ui/pull/48))
- **ui:** compile the SDL3 GPU backend with MSVC ([#48](https://github.com/rakithq/rakit-ui/pull/48))

## 0.1.0 (2026-12-09)

The first release, at the end of milestone 1. A game can show a main menu
and a settings screen in HTML and CSS through the C API. Before 1.0, each
minor version can break the C API and the ABI.

### Features

- **samples:** add a main menu and settings screen sample ([#34](https://github.com/rakithq/rakit-ui/pull/34))
- **ui:** add MSL shaders for Metal and run the samples in macOS CI ([#33](https://github.com/rakithq/rakit-ui/pull/33))
- **ui:** antialias shape edges like Chrome and snap box edges to device pixels ([#32](https://github.com/rakithq/rakit-ui/pull/32))
- **bench:** benchmark Rakit UI against RmlUi and a browser, and gate CI on speed ([#30](https://github.com/rakithq/rakit-ui/pull/30))
- **ui:** add debug overlay and memory report ([#28](https://github.com/rakithq/rakit-ui/pull/28))
- **ui:** reload changed HTML and CSS files while the game runs ([#27](https://github.com/rakithq/rakit-ui/pull/27))
- **ui:** position boxes with insets and z-index, and scroll overflow panels with the wheel ([#26](https://github.com/rakithq/rakit-ui/pull/26))
- **ui:** show data-l10n text from a host lookup function and change the language at run time ([#25](https://github.com/rakithq/rakit-ui/pull/25))
- **ui:** define widgets with templates and fill them with slots ([#24](https://github.com/rakithq/rakit-ui/pull/24))
- **ui:** hit tests follow CSS transforms ([#23](https://github.com/rakithq/rakit-ui/pull/23))
- **ui:** animate style changes with CSS transitions that move by the update time ([#22](https://github.com/rakithq/rakit-ui/pull/22))
- **ui:** round checkbox and range look like Chrome ([#21](https://github.com/rakithq/rakit-ui/pull/21))
- **ui:** add checkbox, range and text inputs with labels and two-way data-value binding ([#20](https://github.com/rakithq/rakit-ui/pull/20))
- **ui:** draw visual styles with material kinds and Slang reference shaders ([#19](https://github.com/rakithq/rakit-ui/pull/19))
- **ui:** draw small text with hinted coverage glyphs on whole device px ([#18](https://github.com/rakithq/rakit-ui/pull/18))
- **ui:** find, change and listen to elements from native code ([#17](https://github.com/rakithq/rakit-ui/pull/17))
- **ui:** bind data models to documents with {{ }}, data-if, data-for and data-class ([#16](https://github.com/rakithq/rakit-ui/pull/16))
- **ui:** move the focus with the keyboard and the gamepad, with spatial navigation as in Chrome ([#15](https://github.com/rakithq/rakit-ui/pull/15))
- **ui:** react to pointer input and call host functions from data-on-click ([#14](https://github.com/rakithq/rakit-ui/pull/14))
- **ui:** draw Latin text with HarfBuzz, FreeType and an SDF glyph atlas ([#12](https://github.com/rakithq/rakit-ui/pull/12))
- **ui:** lay out boxes with block flow, flexbox and @media ([#11](https://github.com/rakithq/rakit-ui/pull/11))
- **ui:** report more than one HTML error in one document load ([#10](https://github.com/rakithq/rakit-ui/pull/10))
- **ui:** load CSS files and compute styles with the cascade ([#9](https://github.com/rakithq/rakit-ui/pull/9))
- **ui:** load an HTML document and draw its first box ([#6](https://github.com/rakithq/rakit-ui/pull/6))
- **ui:** make and destroy a context through the C API

### Fixes

- **ui:** update only what changed, to meet the milestone 1 speed targets ([#31](https://github.com/rakithq/rakit-ui/pull/31))
