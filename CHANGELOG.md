# Changelog

The changes in each release. The rules for the version numbers are in
docs/adr/0013-semantic-versioning.md.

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
