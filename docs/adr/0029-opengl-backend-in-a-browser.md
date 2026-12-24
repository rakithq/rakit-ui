# 29. The OpenGL backend in a browser and on dense screens

Status: accepted (2026-12-24)

## Context

With Emscripten, a web page can use the library and its OpenGL backend
([ADR 0028](0028-opengl-backend.md)) through WebGL 2. The pictures are right, but
three things are not good enough:

- The backend saves the OpenGL state of the host with about 40 questions in each
  call that copies or draws. A browser answers a question about the state only
  after the process that draws has done all work before it. In Chrome on Windows,
  the questions took most of the time of the backend in a frame: 2 to 5 ms with
  them, 0.2 ms without them.
- Most phones and many laptops have 2 or more device pixels in one CSS px. The
  library gives glyphs and edges for this ratio, but the backend draws one px of
  the draw list as one pixel. A host can scale the draw list itself, but then it
  needs a copy of the draw list in each frame.
- OpenGL ES 3.0 has the switch `GL_PRIMITIVE_RESTART_FIXED_INDEX`, and WebGL 2
  does not. Each use gives an error.

## Decision

1. `rkui_opengl_renderer_set_state_saving(renderer, 0)` turns the save and the
   restore off. The default stays: the backend is a guest that puts all back. A
   guest that does not is an error that is hard to find, so the host must ask for
   it.

2. With no state saving, the backend still sets each state that it needs. After
   its calls, the states that it changed have the values of a new OpenGL context,
   not the values of its last draw. So the host gets the same state after each
   call, and a state such as a blend function does not stay by accident. The
   calls that set the state wait for nothing. Two states have no such value: the
   viewport and the scissor rectangle of a new context depend on its window. The
   backend also binds framebuffer 0 after the pictures of the opacity groups.

3. `rkui_opengl_renderer_set_pixel_ratio` gives the device pixels in one px of
   the draw list. The default is 1, so a host that scales the draw list itself
   sees no change. The backend does not take the ratio from the draw list: such
   a host would get a scale of 4 in place of 2, with no error.

4. Both are functions that a host calls when it needs them, not fields of a
   description for `rkui_opengl_renderer_create`. The ratio changes when a window
   moves to another screen, and the create function keeps its two arguments.

5. The backend changes its copy of the commands to device pixels during the
   upload. The vertices, the clips and the material data stay in px of the draw
   list: the vertex shader divides by the size of the target in px, and the
   fragment shaders find the size of a pixel from their derivatives. So the
   shaders do not change. A new ratio applies from the next upload, because the
   pictures of the opacity groups have the size of device pixels.

6. The backend knows WebGL from the text of `GL_VERSION`, not from the compiler.
   So the tests on a desktop can check that path. In WebGL, it does not use the
   switch above, and it also sets `UNPACK_FLIP_Y_WEBGL` and
   `UNPACK_PREMULTIPLY_ALPHA_WEBGL`: many pages turn them on for their own
   images, and then the letters are upside down.

7. The backend asks if OpenGL can draw in the picture of an opacity group only
   when it makes the texture. The answer does not change after that.

8. The SDL3 GPU backend does not get the pixel ratio now. It does not run in a
   browser. The scale of the copied commands is in `backends/common`, so
   it can use the same code later.

## Consequences

- Two new functions in `rakit_ui_opengl.h`, and no change for a host that does
  not call them: a new minor version ([ADR 0013](0013-semantic-versioning.md)).
- A web page needs no copy of the draw list and no changed OpenGL functions.
- A host with no state saving must set the state of its own draws after the UI,
  and bind its framebuffer between the upload and the draw.
- CI builds the library for a 32-bit target, with warnings as errors. It does not
  draw in a browser.
