# Spec: Rakit UI milestone 1 — main menu and settings screen

Status: ready

## Problem Statement

A developer who writes a C++ game engine needs a UI for the shipped game: menus, settings, HUD. The options today do not fit well:

- Tools UIs (immediate-mode) are good for debug panels, but not for styled, animated game screens that artists and designers change often.
- Browser-based UI runtimes are large, use much memory and CPU, and bring a JavaScript runtime that the game does not want.
- Engine UI systems are locked to one engine.

UI authors already know HTML and CSS, but they cannot use these skills in a native engine without a browser runtime. Engine developers want a small library with no global state, their own allocator, their own renderer, and a stable C API that other languages can bind.

## Solution

Rakit UI milestone 1 delivers a C++23 library with a stable C API. A UI author writes one HTML file and one CSS file. The engine loads them, binds game data and functions by name, sends input, and calls `update` and `render` each frame. The library returns a draw list. The engine draws it with its own renderer, or with the free SDL3 GPU backend.

The proof is a sample program: a game main menu and a settings screen, made from one HTML file and one CSS file. It works with mouse and gamepad, and it reloads the files while it runs.

## User Stories

### UI author: HTML

1. As a UI author, I want to write a screen as an HTML file, so that I can use skills that I already have.
2. As a UI author, I want to use `div`, `span`, `p`, `h1` to `h6`, `img`, `button`, `label`, `ul`, `ol` and `li`, so that I can build normal menu layouts.
3. As a UI author, I want `input` elements of type text, checkbox and range, so that I can build a settings screen.
4. As a UI author, I want to link a CSS file with `<link rel="stylesheet">`, so that style stays separate from structure.
5. As a UI author, I want to use a `style` attribute on an element, so that I can make a quick one-off change.
6. As a UI author, I want to define a reusable widget with `<template id="...">` and use it as a custom tag, so that I do not copy the same markup many times.
7. As a UI author, I want `<slot>` in a template, so that each use of the widget can have its own content.
8. As a UI author, I want a clear error with file, line and column when my HTML is wrong, so that I can fix it fast.
9. As a UI author, I want a `<script>` tag to give a clear error, so that I know that scripts are not supported.
10. As a UI author, I want unknown elements and attributes to give a warning and not a crash, so that a small mistake does not stop the game.

### UI author: CSS

11. As a UI author, I want type, class, id, child and descendant selectors, so that I can target elements as in a browser.
12. As a UI author, I want `:hover`, `:active`, `:focus` and `:disabled`, so that buttons show their state.
13. As a UI author, I want the normal cascade and specificity rules, so that my CSS works as it does in a browser.
14. As a UI author, I want the box model (`width`, `height`, `min-*`, `max-*`, `margin`, `padding`, `border`, `box-sizing`), so that I control size and space.
15. As a UI author, I want `display: flex` with direction, wrap, grow, shrink, basis, gap, `align-items`, `align-self`, `justify-content` and `align-content`, so that I can make layouts that adapt to screen size.
16. As a UI author, I want `display: none`, so that I can hide elements.
17. As a UI author, I want `position: relative` and `absolute` with `top`, `right`, `bottom`, `left` and `z-index`, so that I can place overlays and badges.
18. As a UI author, I want `overflow: hidden` and `overflow: scroll`, so that long lists stay inside their panel.
19. As a UI author, I want lengths in `px`, `%`, `em`, `rem`, `vw` and `vh`, so that the UI scales with the screen.
20. As a UI author, I want colors, `background-color`, `background-image`, `opacity`, `border-radius` and `box-shadow`, so that the UI looks like the art direction.
21. As a UI author, I want linear and radial gradients, so that I can make modern buttons and panels with no extra images.
22. As a UI author, I want 2D `transform` (translate, scale, rotate), so that I can make small motion effects.
23. As a UI author, I want `transition` on color, length, opacity and transform properties, so that state changes are smooth.
24. As a UI author, I want CSS variables (`--name` and `var()`), so that I can keep one color palette for all screens.
25. As a UI author, I want `@media` queries for width, height, aspect ratio and resolution, so that one screen works on different displays.
26. As a UI author, I want `@font-face` and `font-family`, `font-size`, `font-weight`, `font-style`, `color`, `line-height`, `letter-spacing`, `text-align`, `white-space`, `text-overflow` and `text-shadow`, so that text looks correct.
27. As a UI author, I want `-rk-nav-up`, `-rk-nav-down`, `-rk-nav-left` and `-rk-nav-right`, so that I can change gamepad navigation where the automatic choice is wrong.
28. As a UI author, I want `-rk-nine-slice`, so that I can use scalable frame images.
29. As a UI author, I want a browser to ignore the `-rk-` properties, so that I can preview my files in a browser.
30. As a UI author, I want the layout and style of my HTML and CSS to look almost the same in a browser, so that I can check my work before the game build. (Templates used as custom tags and binding attributes are not expanded in a browser; the browser shows them as plain elements and text.)
31. As a UI author, I want a clear warning for unsupported CSS properties, so that I know why a style has no effect.

### UI author: binding

32. As a UI author, I want `data-model="name"`, so that an element and its children can use a model from the game.
33. As a UI author, I want `{{path}}` in text and attribute values, so that I can show game values.
34. As a UI author, I want `data-value` on inputs for two-way binding, so that a slider changes the game setting directly.
35. As a UI author, I want `data-if`, so that I can show an element only when a condition is true.
36. As a UI author, I want `data-for="item in list"`, so that I can repeat an element for each item.
37. As a UI author, I want `data-class-NAME="expression"`, so that I can add a class when a condition is true.
38. As a UI author, I want `data-on-EVENT="function(args)"`, so that a click calls game code.
39. As a UI author, I want small, safe expressions (names, numbers, strings, comparisons, `&&`, `||`, `!`, calls to registered functions), so that I can write conditions without a script language.
40. As a UI author, I want a clear error when a binding names a model, value or function that does not exist, so that I can find typos.
41. As a UI author, I want `data-l10n="key"`, so that text comes from the game's translations.

### UI author: tools

42. As a UI author, I want the game to reload my HTML and CSS when I save the file, so that I can work fast.
43. As a UI author, I want bound data and focus to stay the same after a reload, so that I do not need to go back to the same screen state.
44. As a UI author, I want the old screen to stay visible when the new file has an error, so that a mistake does not break the running game.
45. As a UI author, I want a debug overlay that shows element boxes, margins, padding and focus, so that I can understand the layout.

### Engine developer: integration

46. As an engine developer, I want to make a context with a description struct, so that I control all settings in one place.
47. As an engine developer, I want no global state, so that I can make more than one context, for example one per player screen.
48. As an engine developer, I want to give my own allocator, so that the library uses my memory system and budgets.
49. As an engine developer, I want memory use reported per tag, so that I can see where memory goes.
50. As an engine developer, I want to give a file interface, so that the library reads files from my package system.
51. As an engine developer, I want a default desktop file interface, so that a simple game works with no extra code.
52. As an engine developer, I want to give a texture interface, so that glyph atlases and images use my GPU code.
53. As an engine developer, I want to give the frame time to `update`, so that I control game time and pause.
54. As an engine developer, I want `render` to return a draw list with flat vertex, index and command arrays, so that I can copy it to GPU buffers with no conversion.
55. As an engine developer, I want each draw command to name a material kind (solid, textured, glyph, rounded box, shadow, gradient, nine-slice), so that I can draw it with a matching shader.
56. As an engine developer, I want `render` to tell me when nothing changed, so that I can skip the upload.
57. As an engine developer, I want reference shaders for each material kind, so that writing my own renderer is easy.
58. As an engine developer, I want a free SDL3 GPU backend, so that I can see the UI on screen in minutes.
59. As an engine developer, I want to send pointer move, pointer button, wheel, key and text input events, so that the UI reacts to the player.
60. As an engine developer, I want to send gamepad direction, accept and back events, so that the UI works on a gamepad.
61. As an engine developer, I want automatic spatial navigation, so that gamepad focus moves to the nearest element in that direction with no work from me.
62. As an engine developer, I want `tabindex` to control focus order and which elements can have focus, so that the UI author can fix special cases.
63. As an engine developer, I want to know if the UI used an input event, so that I do not also send it to the game.

### Engine developer: native code

64. As an engine developer, I want to register a named data model, so that HTML can use my game data.
65. As an engine developer, I want to bind numbers, booleans and strings by pointer, so that the library reads my data without copies.
66. As an engine developer, I want to bind a list with a function that binds each item, so that `data-for` works with my containers.
67. As an engine developer, I want to mark a value dirty myself, so that I can avoid the per-frame check for data that changes seldom.
68. As an engine developer, I want to register named functions with arguments, so that HTML events call my code.
69. As an engine developer, I want to load a document from a path and unload it, so that I control which screens exist.
70. As an engine developer, I want to find elements by id or selector, so that I can handle special cases from code.
71. As an engine developer, I want to set and remove classes, attributes and text from code, so that I can change the UI like the DOM in a browser.
72. As an engine developer, I want to add and remove event listeners from code, so that I can play a sound on focus, for example.
73. As an engine developer, I want element handles that are safe to use after the element is gone, so that a stale handle gives an error and not a crash.
74. As an engine developer, I want to give a localization lookup function and change the language at run time, so that the UI uses my translation tools.
75. As an engine developer, I want every call that can fail to return a result code, so that I can handle errors with no exceptions.
76. As an engine developer, I want the library to build with exceptions and RTTI turned off, so that it fits console build rules.

### Engine developer: stability and performance

77. As an engine developer, I want a C API with opaque handles, POD structs with a size field, and a version check, so that my code keeps working with new library versions.
78. As an engine developer, I want an update of a 1,000-element screen that changed to take less than 0.5 ms of CPU, so that the UI does not take my frame budget.
79. As an engine developer, I want an update with no changes to take close to 0 ms and make zero allocations, so that a static menu costs nothing.
80. As an engine developer, I want a 50 KB HTML and CSS screen to parse in less than 5 ms, so that screen changes have no visible delay.
81. As an engine developer, I want Latin text with one font plus fallback fonts, sharp at all sizes, so that menus look correct.

### Library maintainer

82. As a maintainer, I want CI on Windows (MSVC), Linux (GCC and Clang) and macOS (Apple Clang) with sanitizers, so that the library works on all three desktops.
83. As a maintainer, I want CMake presets, so that every developer builds the same way.
84. As a maintainer, I want an ABI check of the C API in CI, so that I do not break users by mistake.
85. As a maintainer, I want benchmarks for the performance targets in CI, so that a slow change is found in review.
86. As a maintainer, I want tests that compare element boxes with a browser, so that "looks almost the same in a browser" stays true.

## Implementation Decisions

- **Language and build:** C++23, CMake 3.28 or later with presets. No C++ modules in public headers. Builds with exceptions and RTTI off. No OS calls in the core.
- **Repository:** `rakithq/rakit-ui`. Milestone 1 also makes the first version of `rakithq/rakit-template` (CMake presets, CI workflow, C API rules, ABI check), and `rakit-ui` uses it.
- **Modules:**
  - **Core** (`rakit::ui`): context, HTML parser, CSS parser and cascade, DOM, flexbox layout, transitions, binding and expressions, input and spatial navigation, draw list. Depends only on the C++ standard library.
  - **Text** (`rakit::ui::text`): font loading, shaping with HarfBuzz, rasterizing with FreeType (stb_truetype as a build option), a glyph atlas (coverage glyphs for small text, SDF glyphs for large text), line breaking. Milestone 1 supports Latin script.
  - **C API** (`rakit::ui::c`, header `rakit_ui.h`, prefix `rkui_`): the stable contract. The C++ API is a convenience layer over the same core.
  - **SDL3 GPU backend**: draws a draw list. Includes reference shaders.
  - **Desktop helpers** (`rakit::ui::desktop`, optional): the default desktop file interface with file change watch for hot reload. This is the only module that makes OS calls.
  - **Debug overlay** (part of core): when turned on by an API call, it adds draw commands that show element boxes, margins, padding and focus, from the inspect data.
  - **Sample**: the main menu and settings screen program.
- **Context:** made from `rkui_context_desc` (allocator, files, textures, text, localization lookup). A context is used by one thread at a time; one thread can own many contexts. No global state.
- **C API contract** (owner: the core module; checked by ABI-diff in CI and by the C API tests):
  - Opaque `rkui_context*`. Documents, elements and models are 64-bit handles with a generation count.
  - Plain C types: fixed-width integers, `float`, UTF-8 strings with a length, POD structs.
  - Each struct that can grow starts with `uint32_t struct_size`.
  - Each call returns `rkui_result`. Output through pointer arguments.
  - Callbacks are a function pointer plus `void* user_data`.
  - `rkui_get_version()` and a version field in the context description.
- **Frame pipeline:** parse (on load or file change) → bind → cascade → layout → animate → draw list. Each stage after parse works only on dirty elements. `update(dt)` gives the frame time; the animate stage advances transitions by `dt` only, so the host controls time and pause.
- **DOM API:** find elements by id or by selector (the same selector engine as the CSS cascade); set and remove classes, attributes and text; add and remove event listeners with a callback and user data.
- **Localization:** the host gives `lookup(key, language)`. `rkui_set_language` updates all `data-l10n` text and marks its layout dirty.
- **Memory report:** `rkui_get_memory_stats` returns current and peak bytes per tag.
- **Inspect API:** a small part of the C API that returns an element's layout box and computed style values. The debug overlay and the tests use it.
- **Draw list:** vertex (position 2 floats, UV 2 floats, color RGBA8), 16-bit or 32-bit indices (host choice), commands (texture handle, scissor rectangle, index range, material kind). A `changed` flag.
- **Memory:** all allocation through the host allocator with tags. Per-frame data in a linear arena reset each frame. Zero allocations in a frame with no changes.
- **Input:** the host sends events; each event call returns whether the UI used it. Spatial navigation picks the nearest focusable element in the given direction; `-rk-nav-*` and `tabindex` override it.
- **Hot reload:** the file interface reports changes. The library parses the new file; on success it swaps the document and keeps bindings and focus: focus moves to the element with the same id, else the same path in the tree, else the first focusable element; on error it keeps the old document and reports the error.
- **Errors and warnings:** reported through a host callback with file, line, column and message.
- **License:** zlib.

## Testing Decisions

- **What a good test is:** a test checks behavior that a user of the C API can see: element boxes, computed styles, draw list content, events and callbacks. It does not check internal data structures. A test must stay valid when internals change.
- **Two levels of seams** (decided by the maintainer):
  - **Main seam: the public C API**, driven by a headless test host. The host gives files from memory, a fake texture interface that records calls, a test allocator that counts allocations, and scripted input. All user-visible behavior is tested here.
  - **Module seams: the C++ interfaces of these core modules**, for fast, detailed unit tests: the HTML parser (text in, DOM tree and errors out), the CSS parser and cascade (style sheets and DOM in, computed styles out), the flexbox layout engine (box tree with styles in, boxes out), the expression evaluator (expression and model values in, value or error out), and the spatial navigation picker (boxes and a direction in, the chosen element out). Tests use only the public interface of each module, not its internals. When a module interface changes, its unit tests change with it.
- **Checks:**
  - Layout and style: element boxes and computed values through the inspect API.
  - Rendering: the draw list, compared with stored golden files in a readable text form.
  - Browser match: for a set of HTML and CSS fixtures, element boxes are recorded once from headless Chrome and stored as expected values. The test compares Rakit UI boxes with them, with a small tolerance for text metrics.
  - Binding and events: registered functions are called with the expected arguments; bound values appear in text and attributes.
  - Errors: wrong HTML, CSS and bindings give the expected error callbacks and no crash.
  - Memory: the counting allocator shows zero allocations in an unchanged frame and no leaks at context destroy; the memory report matches the counting allocator.
  - Time and language: transitions advance only with `dt`; `rkui_set_language` changes the text of `data-l10n` elements.
  - DOM API: id and selector queries, class and text changes, and listeners are called.
  - Debug overlay: turning it on adds the expected overlay commands to the draw list.
- **Benchmarks:** the C API seam, measuring update time for a 1,000-element screen (changed and unchanged) and parse time for a 50 KB screen. CI runners are shared and noisy, so CI fails a change that is more than 10% slower than the stored baseline. The absolute targets are checked on the reference machine (the maintainer's laptop, named in the benchmark output) before the milestone ends. Code review reads the benchmark result.
- **Prior art:** none yet in this repository (first milestone).

## Out of Scope

- CJK, right-to-left and complex scripts (milestone 2 and later).
- Keyframe animation (`@keyframes`, `animation`); it is planned for milestone 2. Transitions are in scope.
- Text input editing beyond basic typing, sliders beyond `input type=range`, virtual scrolling lists.
- Language bindings (C#, Rust, Lua, Python).
- OpenGL, Vulkan, D3D12 and Metal backends.
- CSS grid, `filter`, `backdrop-filter`, `float`, tables.
- Native custom element types (registered from code); HTML templates are in scope.
- Accessibility hooks.
- Paid tools (live editor, inspector, profiler, visual designer).
- Consoles and mobile platforms (the code follows console rules, but no builds).

## Further Notes

- The CSS prefix for game-only features is `-rk-`.
- Basis for the technical choices (zlib, HarfBuzz and FreeType, own flexbox, handles with generation count, CMake version, draw list format): the design review of 2026-12-04. The decisions will be recorded as ADRs in `docs/adr/`.
- Unit tests at module seams were chosen by the maintainer for fast feedback on the parser, cascade and layout, in addition to the C API tests.
- The browser fixtures are recorded with headless Chrome once and stored in the repository, so CI needs no browser.
