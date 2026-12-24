# Spec: menu sample (main menu and settings screen)

Status: ready

## Problem Statement

Milestone 1 ([m1-main-menu.md](m1-main-menu.md)) promises a game main menu
and a settings screen, made from one HTML file and one CSS file, that work
with mouse and gamepad and reload while the game runs. Each part exists
(templates, binding, transitions, scroll, localization, settings inputs, hot
reload), but only in separate samples and tests. No program shows them
together as a game uses them, and no test proves that the full flow works
with the pointer only or with the gamepad only.

## Solution

A new sample program `samples/menu` shows the main menu and the settings
screen of a game from `menu.html` and `menu.css`, through the C API only.
The game side of the program (`menu_game.c`) has no SDL code, so a test of
the C API runs the same code with the same files. The same files are also a
browser fixture: the Chrome recorder fills in the bindings from a data file,
and the browser test binds the same values.

## User Stories

1. As an engine developer, I want one sample that shows a full main menu and
   settings screen, so that I can see how the parts of the library work
   together in a game.
2. As an engine developer, I want the sample to use only the C API, so that
   I can copy its host code into my engine.
3. As a player with a mouse, I want to open the settings, change each
   setting, scroll the panel and go back, so that the menu works with the
   mouse only.
4. As a player with a gamepad, I want to do the same with the d-pad or the
   stick, A and B, so that the menu works with the gamepad only.
5. As a UI author, I want to edit `menu.html` or `menu.css` while the sample
   runs and see the change at once, so that I can work fast.
6. As a UI author, I want the screens to look the same in Chrome, so that I
   can check my work in a browser.
7. As a maintainer, I want tests that run the full flow and compare the
   boxes with Chrome, so that a change that breaks the sample fails in CI.

## Implementation Decisions

- **Files.** `samples/menu/menu.html` and `menu.css` (look of the benchmark
  screens: dark blue, orange, round buttons that move on hover and focus
  with transitions). `menu_game.c` and `menu_game.h`: the "game" model, the
  functions, the texts in English, Indonesian and German, and the focus
  after a screen change. `menu_input.c` and `menu_input.h`: the mouse, the
  keyboard, the typed text and the gamepads of SDL3, and the window of the
  Fullscreen setting. `main.c`: the window, the frame loop, the file watch
  and the screenshot steps. The fonts come from the browser fixtures.
- **Screens.** Both screens are in `menu.html`. The bound value `screen`
  (`'main'` or `'settings'`) and `data-if` show one screen. The screen
  changes at once.
- **Main menu.** Play (`play()`) shows the bound status text "Starting a
  new game..."; Settings (`open_settings()`) shows the settings screen; Quit
  (`quit()`) stops the program. The menu shows the bound player name and
  the version text "Rakit UI X.Y.Z" from `rkui_get_version()`. Two news
  cards show at a width over 900 px (`@media`).
- **Settings.** A panel that scrolls (`overflow-y: auto`) with sections and
  rows from the `setting-row` template: Volume, Music, Effects and
  Brightness ranges, Fullscreen, Vertical sync, Subtitles and Vibration
  checkboxes, the player name text input, and three language buttons. Each
  input has `data-value` with a writable binding; `data-on-change` logs the
  settings. The language buttons call `set_language(...)`, which sets the
  bound `language` value and calls `rkui_set_language`; `data-class-selected`
  marks the button of the current language. Fullscreen changes the window,
  and the checkbox follows the window when the window manager changes it.
  The Back button and `data-on-back` call `close_settings()`; Escape,
  Backspace and gamepad B send back (a focused text input uses Backspace
  first). Vertical sync and Brightness are extra rows, so that the panel
  scrolls also at 1280 x 720.
- **Focus.** After a screen change, `menu_game_after_update()` gives the
  focus to the first control of the new screen (the Volume range, or the
  Settings button after Back) with `rkui_set_focus`, then updates again so
  that the draw list shows it. Back with no focus on the settings screen
  (the UI does not use it) closes the settings.
  The buttons show the focus with `:focus-visible`: after a mouse click on
  Back, the Settings button has the focus, but it looks as before.
- **Text on a gamepad.** The name input can get the focus with the gamepad,
  but typing needs a keyboard: there is no on-screen keyboard in milestone 1.
- **Hot reload.** The program reads its files through a desktop file watch,
  as the text sample does.
- **Screenshot steps.** `menu --screenshot FILE [STEP]...` runs steps with no
  window: `move X Y`, `press`, `release`, `click X Y`, `wheel DY`,
  `key KEY`, `type TEXT`, `wait SECONDS` (UI time, as fast as it can),
  `sleep SECONDS` (real time, so that a file saved meanwhile reloads) and
  `shot FILE`, each followed by an update. `--size W H` sets the size of the screenshots; `--language L`
  sets the first language.
- **Browser fixtures with bindings.** A fixture can have
  `tests/browser/NAME.data.txt` with a `page` line (a page from the root of
  the repository), a `window W H` line (the Chrome window), a `model` line, `value NAME JSON` lines and
  `text KEY TEXT` lines. `scripts/record-browser-boxes.sh` fills in the
  bindings in Chrome after the template expansion: `data-if`, `data-l10n`,
  `data-class-NAME`, `{{ }}` in text and attributes, and `data-value`.
  Expressions run as JavaScript (the expressions of the sample give the same
  result). Function calls and `data-for` are not supported. The browser
  test loads the page, binds the values and gives the texts of the same
  file. `menu_main` (English, 1280 x 720 with the news cards) and
  `menu_settings` (German, 800 x 513, with a panel that scrolls) use
  `samples/menu/menu.html`. The data files have their own values and texts,
  so they do not follow a change of the defaults in `menu_game.c`.
- **Gamepad stick.** A flip of the stick from one side to the other changes
  the direction at once. The text sample had the same fault in the same
  code and gets the same fix.
- **CI.** The macOS samples job runs the menu sample and keeps a screenshot
  of the main menu and of the settings screen.

## Testing Decisions

- `tests/capi/menu_sample_tests.cpp` loads the sample files with the test
  host and links `menu_game.c`. It drives the flow with pointer events only
  (Play, Settings, a range click, a checkbox, a label, the wheel, a language,
  Back, Quit) and with navigate, accept and back only (the same flow, with
  the focus moves and the scroll to a focused row). It checks the host
  values, the bound texts, the focus, the scroll offset and the
  `setting_changed()` log line. A keyboard test types into the name input.
  A test checks that the draw list right after a screen change already
  shows the new focus.
- `tests/samples/menu_input_tests.c` gives events of SDL3 to `menu_input.c`
  and `menu.html`, with the video driver of SDL3 that needs no display: mouse
  clicks, the wheel, typed text, the edit keys and the Fullscreen setting.
- The browser test compares the boxes of both screens with Chrome, with the
  text tolerance.
- The sample rejects bad `--frames` values (CTest, no GPU needed).
- Hot reload of the library has its own tests (ADR 0011); in the sample it is
  checked by hand.

## Out of Scope

- An on-screen keyboard.
- Slide or fade transitions between the screens (a hidden screen that stays
  in the tree would still take the focus).
- Gamepad button glyphs in the key hints.
