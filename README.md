<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/rakit-ui-wordmark-dark.svg">
  <img alt="Rakit UI" src="docs/images/logo/rakit-ui-wordmark-light.svg" height="72">
</picture>

# Rakit UI

**Game UI in HTML and CSS. No browser and no JavaScript.**

Rakit UI is a retained-mode UI library for game engines, in C++23 with a
stable C API. A UI author writes menus and HUDs in HTML and CSS. The engine
loads the files, binds game data and functions by name, sends input, and
draws the draw list that the library returns, with its own renderer.

**[Try it in your browser](https://rakithq.github.io/rakit-ui/)**: change the
HTML and the CSS of a game menu, a HUD or visual styles, and see how Rakit UI
draws it.

![The same HTML and CSS in Chrome (left) and in Rakit UI on the GPU (right)](docs/images/text-chrome-vs-rakit.png)

*The same HTML and CSS file in Chrome (left) and in the Rakit UI SDL3
sample (right).*

> **Status: 0.6.0.** Milestone 1 (a main menu and a settings screen) is
> done. Before 1.0, each minor version can break the API. See
> [CHANGELOG.md](CHANGELOG.md) for the changes in each release and
> [docs/specs/m1-main-menu.md](docs/specs/m1-main-menu.md) for milestone 1.

## Documentation

- [Getting started](docs/getting-started.md): add the library with CMake, and
  show a first menu in a window.
- [Rakit UI for web developers](docs/web-developers.md): what is the same as on
  the web, what is different, and what takes the place of JavaScript.
- [Draw with your own renderer](docs/custom-renderer.md): the draw list, the
  materials and the textures, for the renderer of your engine.
- [include/rakit_ui.h](include/rakit_ui.h): the full C API, with a comment on
  each function.
- [docs/adr](docs/adr): the reasons for the design.

## Why

- **Skills that UI authors have.** Screens are HTML and CSS files, so a
  browser can show a preview of the work.
- **Same layout as a browser.** Tests compare the boxes of each layout
  with headless Chrome.
- **No JavaScript.** Game code does the logic. The UI shows game values
  with bindings, for example `<p>Score: {{score}}</p>`, and calls game
  functions by name, for example `<button data-on-click="start_game()">`.
- **Fits into an engine.** No global state, all memory through your
  allocator, all files through your file interface, and no OS calls in the
  core.
- **Your renderer.** The library gives flat vertex, index and command
  arrays. Optional backends draw them for you: one for OpenGL 3.3,
  OpenGL ES 3.0 and WebGL 2, and one for the GPU API of SDL3.
- **C API.** Other languages can bind it. Structs tell their size, so a
  new field does not break an old program, and CI checks the ABI.

## What works today

- HTML: errors give the file, line and column, and the parser continues
  after an error, as a browser does.
- Templates: define a widget once with `<template id="menu-item">`, use
  it as `<menu-item>`, and put the content of each use in its `<slot>`
  elements, with names and fallback content.
- CSS files with the cascade, specificity, `!important`, custom
  properties and `var()`, and `@media`. The selectors include `:not()`,
  `:is()`, `:nth-child()`, `:empty`, form states such as `:invalid`, and the
  combinators `+` and `~`.
- CSS for current style sheets, such as the ones of Tailwind CSS 4: nested
  rules with `&`, cascade layers (`@layer`), `@supports`, and `@property`
  with a start value
  ([ADR 0023](docs/adr/0023-css-layers-supports-nesting-and-registered-properties.md)).
- Colors: names, hex, `rgb()`, `hsl()` and `hwb()`, and the newer
  `lab()`, `lch()`, `oklab()`, `oklch()`, `color()` and `color-mix()`,
  also with `currentcolor`
  ([ADR 0021](docs/adr/0021-css-color-spaces.md)).
- Math: `calc()`, `min()`, `max()`, `clamp()` and the other CSS math
  functions, such as `round()`, `sin()` and `pow()`, in all properties
  that take a number, with `var()` and in transitions
  ([ADR 0022](docs/adr/0022-css-math-functions.md)).
- Layout: the box model, block flow and flexbox, with `inline-flex` in a
  line of text, `aspect-ratio`, and the sizes `fit-content`, `min-content`
  and `max-content`. `position: relative` and `absolute` with insets and
  `z-index`, which also sets the order of hit tests. The logical names of
  sides and sizes, such as `margin-inline`, `padding-block-start` and
  `inline-size`, for text from left to right.
- CSS grid, also `inline-grid`: columns and rows with `fr`, `minmax()`,
  `fit-content()` and `repeat()` with a number, `auto-fill` or `auto-fit`,
  items with line numbers and spans, `grid-auto-flow` with `column` and
  `dense`, gaps, alignment and baselines, for inventories, hotbars and skill
  screens. A binding can give the place of an item, as in
  `style="grid-column: {{item.x}} / span {{item.width}}"`
  ([ADR 0024](docs/adr/0024-css-grid-layout.md)).
- Motion: `transition`, and `@keyframes` with `animation`, for colors,
  `opacity`, `transform`, sizes and more, with `steps()` for sprite sheets.
  The game gives the time, so it can pause them, and
  `data-on-animationend` calls it at the end of an animation
  ([ADR 0025](docs/adr/0025-css-keyframe-animations.md)).
- Fades: a panel with `opacity` fades as one picture, so its parts do not
  show through each other, when the host gives memory for it
  ([ADR 0026](docs/adr/0026-opacity-groups.md)).
- Scroll: `overflow: hidden`, `scroll` and `auto` clip to the padding box,
  also with round corners and transforms. Panels scroll with the mouse
  wheel, and a focus move scrolls the focused element into view.
- Text: `@font-face` with TTF and OTF fonts, HarfBuzz shaping, line
  breaks, `text-align: justify`, `text-overflow: ellipsis` and font
  fallback. Small text gets coverage glyphs at the size of device pixels
  (hinted with FreeType), and large text gets SDF glyphs, so text stays
  sharp at all sizes.
- Input: the pointer, the keyboard and the gamepad. `:hover`, `:active`,
  `:focus`, `:focus-visible` and `:disabled`, `data-on-click`,
  `data-on-press`, `data-on-release` and `data-on-back` calls
  ([ADR 0027](docs/adr/0027-press-and-release-events.md)), and spatial
  navigation that moves the focus as Chrome does with spatial navigation
  on. `tabindex` and `-rk-nav-up/down/left/right` change it.
- Sounds: `-rk-sound-hover`, `-focus`, `-press`, `-click`, `-back` and
  `-input` give a sound name to each event in CSS, and the UI gives the
  name to a sound callback of the game, which plays it with any audio
  library ([ADR 0020](docs/adr/0020-sound-hooks.md)). The UI has no audio
  code.
- Data binding: the game gives named data models by pointer, and the UI
  reads them with `{{ }}` in text and attributes, `data-if`, `data-for`
  and `data-class-NAME`. Expressions have comparisons, `&&`, `||`, `!` and
  calls of game functions. `disabled="{{locked}}"` disables a button only
  while the value is true.
- Localization: `data-l10n="key"` gets its text from a lookup function of
  the game, and `rkui_set_language` changes all texts at run time.
- Hot reload: a saved HTML or CSS file shows at once with the same bound
  values and focus, and a file with an error keeps the old screen. The
  desktop helpers watch the files.

![Flexbox layout in Rakit UI (left) and in Chrome (right)](docs/images/flex-rakit-vs-chrome.png)

## Example

A UI file:

```html
<link rel="stylesheet" href="menu.css">
<div class="menu" data-model="game">
  <p>Hello, {{player}}</p>
  <button class="item" data-on-click="start_game()">Play</button>
  <button class="item" data-for="slot in slots" data-on-click="load_game(slot.id)">
    {{slot.name}}
  </button>
  <p data-if="slot_count == 0">No saves yet</p>
</div>
```

The host, in C:

```c
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"

/* At start: one context holds all state of the library. */
rkui_context_desc desc = {0};
desc.struct_size = sizeof(desc);
desc.version = RKUI_VERSION;
desc.allocator.allocate = my_allocate;
desc.allocator.deallocate = my_deallocate;
rkui_desktop_get_file_interface(&desc.files);
my_get_texture_interface(&desc.textures); /* for the glyph atlas */

rkui_context* ui = NULL;
rkui_document menu = 0;
rkui_context_create(&desc, &ui);

/* Game values by pointer: the UI reads them at each update. */
rkui_model game = 0;
rkui_model_create(ui, "game", 4, &game);
rkui_binding player = {.struct_size = sizeof(player), .type = RKUI_BINDING_STRING,
                       .data = my_player_name};
rkui_model_bind(ui, game, "player", 6, &player);
/* The list "slots" and the value "slot_count" bind the same way. */
rkui_register_function(ui, "start_game", 10, my_start_game, NULL);

rkui_document_load(ui, "menu.html", 9, &menu);

/* Each frame: */
rkui_viewport viewport = {.struct_size = sizeof(viewport), .width = 1280.0f,
                          .height = 720.0f, .pixel_ratio = 1.0f};
rkui_draw_list draw_list = {.struct_size = sizeof(draw_list)};
rkui_set_viewport(ui, &viewport);
rkui_update(ui, delta_time);
rkui_render(ui, &draw_list);
my_draw(&draw_list); /* vertices, indices and draw commands */
```

Each function gives an `rkui_result`; the example does not check them. For
a full program, see [Getting started](docs/getting-started.md) and
[samples/text/main.c](samples/text/main.c).

## Build

Needs CMake 3.28 or later, Ninja, and a C++23 compiler with `std::expected`
(MSVC 2022 17.3, GCC 13, Clang 19, Apple Clang 15, or later).

The first configure downloads the pinned releases of HarfBuzz and FreeType
(`cmake/RakitTextDependencies.cmake`) and the pinned Wuffs file, which
decodes PNG images (`cmake/RakitImageDependencies.cmake`). For a build with
no network, set `FETCHCONTENT_SOURCE_DIR_RAKIT_UI_HARFBUZZ`,
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_FREETYPE` and
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_WUFFS` to folders with the same
releases. A program that ships Rakit UI also gives the notices in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

```sh
cmake --workflow --preset ci-sanitize       # Linux and macOS
cmake --workflow --preset ci-sanitize-msvc  # Windows, from a developer prompt
```

Other presets: `debug`, `release`, `sanitize`, `abi`, `samples`. Use
`cmake --list-presets` to see all.

### Build options

Build options change the compiled library, but never the public header or
the ABI ([docs/c-api-rules.md](docs/c-api-rules.md), section 10).
`rkui_get_build_options()` gives the options of a compiled library.

| Option | CMake option | Values |
| --- | --- | --- |
| `RKUI_TEXT_RASTERIZER` | `RAKIT_UI_TEXT_RASTERIZER` | `RKUI_TEXT_RASTERIZER_FREETYPE` (`freetype`, default), or `RKUI_TEXT_RASTERIZER_STB` (`stb`): stb_truetype in place of FreeType. stb_truetype needs no download, but it does not check font files, so use it only with fonts that ship with the game. |

With CMake, set the CMake option, for example
`-DRAKIT_UI_TEXT_RASTERIZER=stb`. With another build system, compile the
source files of the library with a user config file:
[config/rakit_ui_config_example.h](config/rakit_ui_config_example.h) tells
how, and [tests/foreign_build/CMakeLists.txt](tests/foreign_build/CMakeLists.txt)
shows such a build, with the settings of the third-party code.

## Samples

The `samples` preset also builds the SDL3 GPU backend and the sample
programs. It needs SDL3 3.2 or later (3.4 for PNG screenshots). The backend
uses SPIR-V shaders on Vulkan (Linux and Windows) and MSL shaders on Metal
(macOS). CI builds and runs the samples on macOS, and keeps a screenshot of
each sample; nobody tests on a Mac by hand
([ADR 0016](docs/adr/0016-macos-through-ci.md)). The build downloads the pinned Slang compiler,
which compiles the shaders in `backends/sdl3_gpu/shaders/slang`. The GLSL,
HLSL and MSL reference shaders next to them come from the same sources: after
a change to a Slang file, run `scripts/generate-reference-shaders.sh` with
that `slangc`.

```sh
cmake --preset samples
cmake --build build/samples
build/samples/samples/first_box                      # opens a window
build/samples/samples/styles                         # each visual style
build/samples/samples/first_box --screenshot box.png # saves one frame
build/samples/samples/first_box --frames 60          # draws 60 frames, stops
build/samples/samples/text                           # text and a bound menu, hot reload
build/samples/samples/menu                           # main menu and settings screen
build/samples/samples/opengl_menu                    # the menu over a 3D scene in OpenGL
```

The menu sample is the milestone 1 demo: a main menu and a settings screen
from one HTML file and one CSS file, with mouse, keyboard and gamepad, and
hot reload. Its game code (`samples/menu/menu_game.c`) has no SDL code, and
a C API test runs it with the same files. Its controls play sounds:
`menu.css` names them, and `samples/menu/menu_sounds.c` plays the WAV files
of those names with SDL3 audio. The sounds are from "Interface Sounds" by
Kenney (CC0, see `samples/menu/sounds/CREDITS.txt`).

The OpenGL menu sample is a game with its own OpenGL renderer: the same menu
over a 3D scene, drawn with the OpenGL backend. `--es` uses OpenGL ES 3.0. It
runs on Linux and Windows.

![The sounds of the menu sample: each caption is the event and the sound name that the game got](docs/images/menu-sounds.gif)

*The sounds of the menu sample. Each orange caption shows a sound that the
game got from the sound callback: the event and the sound name from
`menu.css`. The pointer is drawn on the frames.*

![The menu sample: main menu and settings screen](docs/images/menu-sample.png)

![Gamepad focus moves on the settings screen in Rakit UI (left) and in Chrome (right)](docs/images/menu-gamepad-rakit-vs-chrome.gif)

*Gamepad focus moves on the settings screen: Rakit UI (left) and the same
files in Chrome (right). The panel scrolls to the focused row, and the last
step changes the language. Chrome's focus outline on buttons is hidden in
this recording, because Rakit UI has no built-in focus ring for buttons.*

## Layout

- `include/rakit_ui.h`: the public C API. Rules: [docs/c-api-rules.md](docs/c-api-rules.md).
- `include/rakit_ui_debug.h`: the debug tools of the same library: the debug
  overlay of the element boxes and the memory report per memory tag.
- `include/rakit_ui_desktop.h` and `src/desktop/`: the optional desktop
  helpers (the default file interface and the file watch for hot reload).
  The only module with OS calls. The generic file code is shared with the
  other Rakit libraries
  ([ADR 0019](docs/adr/0019-desktop-helpers-as-family-files.md)).
- `backends/opengl/`: the OpenGL backend, for OpenGL 3.3 core and OpenGL ES
  3.0 ([docs/adr/0028-opengl-backend.md](docs/adr/0028-opengl-backend.md)).
- `backends/sdl3_gpu/`: the SDL3 GPU backend, with the reference shaders.
- `backends/common/`: the code of the backends that calls no graphics API.
- `samples/`: sample programs.
- `web/`: a web page that draws the menu sample, a HUD and the styles sample with
  WebAssembly and WebGL 2, with an editor for their HTML and CSS
  ([web/README.md](web/README.md)).
- The C++ code follows [docs/coding-conventions.md](docs/coding-conventions.md).
- `src/core/`: the core, in C++ (no exceptions, no RTTI, no OS calls).
- `src/text/`: fonts, shaping, and coverage and SDF glyph images, over
  HarfBuzz and FreeType or stb_truetype
  ([docs/adr/0003-text-stack.md](docs/adr/0003-text-stack.md),
  [docs/adr/0004-coverage-glyphs-for-small-text.md](docs/adr/0004-coverage-glyphs-for-small-text.md)).
- `third_party/`: stb_truetype.
- `src/capi/`: the C API over the core.
- `src/rkui_build_options.h` and `config/`: the build options, and an example
  user config file.
- `tests/capi/`: tests through the C API, with the headless test host in
  `tests/support/`.
- `tests/unit/`: unit tests at the C++ interfaces of core modules.
- `tests/foreign_build/`: the library built as another build system builds
  it, with a user config file.

## Code style

Read [docs/coding-conventions.md](docs/coding-conventions.md). To check the
format and run clang-tidy with the same tool versions as CI:

```sh
python3 -m venv .venv
.venv/bin/pip install -r scripts/tools-requirements.txt
export PATH="$PWD/.venv/bin:$PATH"
scripts/check-format.sh
CC=clang CXX=clang++ cmake --preset ci-sanitize -B build/clang
cmake --build build/clang
scripts/run-clang-tidy.sh build/clang
```

## ABI check

```sh
sh scripts/abi-check.sh develop
sh scripts/abi-check.sh --options
```

It needs Linux, Python 3, and `abidiff` and `abidw` (package
`abigail-tools`). The second command checks that the build options do not
change the ABI.

## Releases

Each release has a tag `vX.Y.Z` on `main`, and
[CHANGELOG.md](CHANGELOG.md) tells what changed. The steps to make a
release are in [docs/releasing.md](docs/releasing.md).

## License

zlib. See [LICENSE](LICENSE).
