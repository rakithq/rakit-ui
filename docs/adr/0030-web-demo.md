# 30. A web demo in this repository

Status: accepted (2026-12-24)

## Context

A developer who finds Rakit UI must build a sample to see what it does. That
needs a compiler, CMake and SDL3. With the OpenGL backend in a browser
([ADR 0029](0029-opengl-backend-in-a-browser.md)), one web page can show the
library: the visitor changes HTML and CSS, and the library draws the result at
once, with no installation.

The page needs a code editor, a place for its code, and a rule for the version
of the library that it uses.

## Decision

1. The page is in the folder `web/` of this repository. Its program
   (`web/demo.c`) is a host with only the public C API and the OpenGL backend,
   and it uses the game code and the files of the menu sample. Only an example
   that has no sample, such as the HUD, is in `web/examples/`. So a change of
   the API, the backend or the sample that breaks the page fails in the pull
   request that makes it. A repository of its own would find it only later.

2. The program is behind the CMake option `RAKIT_UI_BUILD_WEB_DEMO`, which is
   off. Only `web/` uses npm, with a lock file and with no install scripts. A
   game that builds the library gets nothing of this.

3. The page is plain HTML, CSS and JavaScript with no framework. It has two
   editors, a canvas and a list of problems, so a framework gives a larger
   download and no less code.

4. The editor is CodeMirror 6 (MIT license). It has the parts that the page
   needs: syntax colors, line numbers, undo, and marks for problems. It is made
   of small packages, so the page contains only the parts that it uses, about
   130 KB compressed. The alternatives were:
   - Monaco, the editor of Visual Studio Code: about 720 KB compressed before
     its languages, which is more than the library itself.
   - A `<textarea>`: no download, but no syntax colors and no marks in the text.

5. The page uses the HTML parser of CodeMirror (`@lezer/html`) without the
   package `@codemirror/lang-html`. That package adds a parser for JavaScript,
   which is about 40 KB compressed, and Rakit UI has no JavaScript.

6. The full download of the first visit is at most 1,000 KB compressed. A test
   counts the bytes that the browser gets, and CI fails above the limit. A game
   developer also reads this number as the size of the library.

7. The page that visitors get always has a released version of the library,
   never the code of `develop`. A visitor who likes a feature then finds it in
   the release that "Getting started" tells them to use. The page shows its
   version.

8. A change goes through `rkui_file_changed`, the hot reload of the library
   ([ADR 0011](0011-hot-reload.md)). So the page keeps the last good drawing
   when a file has an error, as a game does.

9. The page loads only its own files and sends nothing. A
   Content-Security-Policy makes the browser check that.

## Consequences

- CI needs Node.js and Chromium in one job. The job builds the page, opens it,
  changes the CSS, and checks the drawing, an error message and the size. It
  draws in software, so it does not test real graphics cards.
- The versions of the npm packages are exact. Somebody must update them by hand.
- The size limit leaves about 175 KB for more examples.
- The build collects the licenses of all parts in one file, from the packages
  that are really in the page.
