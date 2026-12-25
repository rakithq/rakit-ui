# Web demo

One web page that shows Rakit UI in a browser: the HTML and the CSS of an example
in two editors, and the drawing of the library next to them. Each change shows at
once. The reasons for its design are in
[ADR 0030](../docs/adr/0030-web-demo.md).

The page is at <https://rakithq.github.io/rakit-ui/>. It always has the code of the
newest release: the workflow `.github/workflows/web-demo-page.yml` publishes it on
GitHub Pages with each release, never from a pull request or from `develop`.

The page has three examples:

- **Game menu:** the files of the menu sample (`samples/menu`).
- **HUD:** health, ammunition and score. Sliders below the drawing take the place
  of the game: they set the values of a data model through the C API.
- **Visual styles:** the files of the styles sample (`samples/styles`) without
  the tile with `-rk-nine-slice`, a property that only Rakit UI has. The switch
  "Compare with my browser" shows the drawing of the browser next to the one of
  Rakit UI, from the same text, fonts and images.

"Copy link" makes a link that keeps the example, the HTML and the CSS in the part
after `#`, which a browser does not send to a server. The reasons for the format
and for the limits of the browser drawing are in
[ADR 0031](../docs/adr/0031-web-demo-links-and-browser-drawing.md).

The page also works on a phone and with a gamepad, and it continues after the
browser took the WebGL context away. A browser with no WebGL 2 shows a video. The
reasons are in [ADR 0032](../docs/adr/0032-web-demo-on-all-devices.md).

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

`npm run film` makes the video `src/demo.mp4` from the page in `web/dist`. It needs
ffmpeg and the browser of the tests. Run it after a change that a visitor can see,
then build the page again.

## Test

```sh
npx playwright-core install --only-shell chromium
npm test
```

The tests open the page in Chromium. They change the files, use the mouse, the
keyboard, a finger and a gamepad, move the sliders, compare the two drawings of
the visual styles, open copied and damaged links, lose the WebGL context, and
count the bytes of the full download, which must be at most 1,000 KB compressed.
To use a browser that you have already, set `CHROMIUM` to its path.

## Files

- `demo.c`: the host of the library, with only the public C API, the OpenGL
  backend and the game sides of the examples. Emscripten makes WebAssembly from
  it.
- `examples/hud/`: the files of the HUD, and its game side (`hud_game.c`): the
  data model and the function `percent()`.
- `demo_library.js`: the functions of the page that `demo.c` calls.
- `src/drawing.js`: the canvas, the input, the frames and a lost WebGL context.
- `src/touch.js`: changes a finger into the pointer and the wheel.
- `src/screen_keyboard.js`: the keyboard of a phone for a text input in the
  drawing.
- `src/gamepad.js`: changes a gamepad into the input of the UI.
- `src/no_webgl2.js`: shows the video in a browser with no WebGL 2.
- `src/editor.js`: an editor that shows one file at a time (CodeMirror).
- `src/browser_drawing.js`: the drawing of the visitor's browser, in a closed
  iframe.
- `src/link.js`: the format of the links.
- `src/problems.js`: the warnings and the errors of the files.
- `src/main.js`, `src/index.html`, `src/style.css`: the page.
- `build.mjs`: makes `dist/`, also the file with the licenses of all parts.
- `film.mjs`: makes the video `src/demo.mp4`.
- `serve.mjs`: a small web server for the tests and for development.
