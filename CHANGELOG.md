# Changelog

The changes in each release. The rules for the version numbers are in
docs/adr/0013-semantic-versioning.md.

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
