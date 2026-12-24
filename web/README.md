# Web demo

One web page that shows Rakit UI in a browser: the HTML and the CSS of an example
in two editors, and the drawing of the library next to them. Each change shows at
once. The reasons for its design are in
[ADR 0030](../docs/adr/0030-web-demo.md).

The page has two examples:

- **Game menu:** the files of the menu sample (`samples/menu`).
- **HUD:** health, ammunition and score. Sliders below the drawing take the place
  of the game: they set the values of a data model through the C API.

## Build

It needs CMake, Ninja, Node.js 22 or later, and
[Emscripten](https://emscripten.org/docs/getting_started/downloads.html). CI uses
Emscripten 7.0.5. Run the commands in the root of the repository, in a shell with
the environment of Emscripten (`emsdk_env`):

```sh
cmake --preset web-demo
cmake --build --preset web-demo
cd web
npm ci
npm run build    # makes the page in web/dist
npm start        # shows it at http://localhost:8000
```

## Test

```sh
npx playwright-core install --only-shell chromium
npm test
```

The tests open the page in Chromium. They change the files, use the mouse and the
keyboard, move the sliders, and count the bytes of the full download, which must
be at most 1,000 KB compressed. To use a browser that you have already, set
`CHROMIUM` to its path.

## Files

- `demo.c`: the host of the library, with only the public C API, the OpenGL
  backend and the game sides of the examples. Emscripten makes WebAssembly from
  it.
- `examples/hud/`: the files of the HUD, and its game side (`hud_game.c`): the
  data model and the function `percent()`.
- `demo_library.js`: the functions of the page that `demo.c` calls.
- `src/drawing.js`: the canvas, the input and the frames.
- `src/editor.js`: an editor that shows one file at a time (CodeMirror).
- `src/problems.js`: the warnings and the errors of the files.
- `src/main.js`, `src/index.html`, `src/style.css`: the page.
- `build.mjs`: makes `dist/`, also the file with the licenses of all parts.
- `serve.mjs`: a small web server for the tests and for development.
