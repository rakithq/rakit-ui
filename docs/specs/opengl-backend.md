# Spec: OpenGL backend

Status: ready

## Problem Statement

A game engine that draws with OpenGL cannot use the SDL3 GPU backend. Its
developer must write a renderer for the draw list first: 8 shaders, the
uniform blocks, the scissor rules, the textures and the opacity groups. That
is days of work before the first menu is on the screen.

## Solution

A second backend, `backends/opengl`, draws a draw list in the OpenGL context
of the engine. It works with desktop OpenGL 3.3 core or later and with OpenGL
ES 3.0 or later. The engine gives one function that finds the OpenGL
functions, for example `SDL_GL_GetProcAddress`, and calls the renderer once
before and once in its frame. The backend needs no SDL, no window library, no
OpenGL loader library and no shader compiler. A new sample shows a 3D scene
drawn with OpenGL and the game menu on top. ADR 0028 records the decision.

## User Stories

1. As an engine developer, I want to draw the UI in my OpenGL context, so that
   I do not write a renderer.
2. As an engine developer, I want to give the function of my window library
   that finds OpenGL functions, so that I add no loader library.
3. As an engine developer, I want my OpenGL state to be the same after the UI
   as before it, so that my scene does not break.
4. As an engine developer, I want the UI to look right whatever state my
   engine left, so that I do not search for a wrong blend mode.
5. As an engine developer, I want the same code to work with OpenGL ES 3.0, so
   that my game can run on devices that have no desktop OpenGL.
6. As an engine developer, I want a clear error when the context is too old,
   so that I know why the UI does not start.
7. As an engine developer, I want to call `rkui_update` with no OpenGL context,
   so that I can update the UI on another thread than the one that draws.
8. As an engine developer, I want to draw the UI into my own framebuffer, so
   that I can use it on a screen in the 3D world.
9. As a player, I want each style (text, round boxes, shadows, gradients,
   images, faded panels) to look the same as with the SDL3 GPU backend.
10. As a developer of another renderer, I want to read the OpenGL shaders in
    the repository, so that I can copy them.
11. As a maintainer, I want CI to draw with OpenGL and OpenGL ES and to compare
    the pixels with Chrome, so that a change cannot break the backend.
12. As a maintainer, I want CI to fail when a generated shader is out of date,
    so that the look of each style comes from the same Slang sources.
13. As a maintainer, I want the backends to share the code that no graphics
    API changes, so that a Vulkan backend can use it later.

## Implementation Decisions

### Interface

- The header `rakit_ui_opengl.h` compiles as C11 and as C++, and includes no
  OpenGL header. The CMake target is `rakit::ui_opengl`. It exists in each
  build, and compiles only when something links it. It has no build option.
- `rkui_opengl_get_function` is `rkui_opengl_function (*)(const char* name)`,
  and `rkui_opengl_function` is `void (*)(void)`. `SDL_GL_GetProcAddress` and
  `glfwGetProcAddress` fit with no cast.
- The functions follow the SDL3 GPU backend: `rkui_opengl_renderer_create`
  (get function, out renderer), `_destroy`, `_get_texture_interface`,
  `_upload` (renderer, draw list) and `_draw` (renderer, width, height).
- `_create` gives `RKUI_ERROR_VERSION_MISMATCH` for a context below OpenGL 3.3
  or OpenGL ES 3.0, `RKUI_ERROR_INVALID_ARGUMENT` when a function is missing
  or no context is current, and `RKUI_ERROR_OUT_OF_MEMORY` when the driver
  cannot make an object, as the SDL3 GPU backend does.
- The context must be current during `_create`, `_upload`, `_draw` and
  `_destroy` only. The texture functions keep the pixels until the next
  `_upload`, so the library can call them with no context, also to make and to
  destroy a texture. The host must not call the library and the renderer at the
  same time from two threads.
- `_draw` draws into the framebuffer that is bound for drawing, from its lower
  left corner, with `width` x `height` pixels. The framebuffer has one color
  buffer, as the render pass of the SDL3 GPU backend.

### OpenGL

- The backend draws only with what OpenGL 3.3 core and OpenGL ES 3.0 both have,
  with the same code for both. So it moves the start of the vertex attributes in
  place of `glDrawElementsBaseVertex`, and maps no buffer.
- `_upload` and `_draw` save each state that they change and put it back. They
  also set each state that can change their pixels, for example the color
  mask, the culling, the depth and stencil tests, the sampler object, the
  unpack settings and, on desktop OpenGL, the polygon mode and
  `GL_FRAMEBUFFER_SRGB`. Where the context can have blend settings and color
  masks for each draw buffer, the backend saves those of each one, also when an
  extension gives them. An extension with a missing function is as no extension.
- The colors go to the framebuffer with no sRGB conversion, as in the SDL3 GPU
  backend. OpenGL ES cannot turn the conversion off, so the guide tells the
  host to bind a framebuffer that is not sRGB there.
- The material data and the clips of a draw list go into one uniform buffer
  during `_upload`. Each command binds its part.
- An opacity group draws into a texture of its own through a framebuffer
  object. The first row of an OpenGL texture is the lowest one, so the
  renderer draws the pictures upside down. All textures then have their top
  row first.

### Web pages and dense screens

[ADR 0029](../adr/0029-opengl-backend-in-a-browser.md) records these decisions.

- `rkui_opengl_renderer_set_state_saving` with 0 is for a host that owns the
  context. The renderer then asks OpenGL for no state, and leaves the state of a
  new context.
- `rkui_opengl_renderer_set_pixel_ratio` gives the device pixels in one px of
  the draw list. The pictures of the opacity groups get the size of device
  pixels too.
- In WebGL 2, the renderer does not use `GL_PRIMITIVE_RESTART_FIXED_INDEX`. The
  index 65535 always starts a new shape there, so the guide tells a host to use
  32-bit indices.
- WebGL has two unpack settings that OpenGL does not have:
  `UNPACK_FLIP_Y_WEBGL` and `UNPACK_PREMULTIPLY_ALPHA_WEBGL`. The renderer
  handles them as the other unpack settings.

### Shaders

- The fragment shaders come from the same Slang sources as those of the SDL3
  GPU backend. The script `generate-reference-shaders.sh` makes the OpenGL
  files from the GLSL output of slangc: slangc writes GLSL 450 with descriptor
  sets, also for an older GLSL profile. The files are in the repository, and
  the build embeds them, so a build of the backend does not need slangc.
- OpenGL 3.3 and OpenGL ES 3.0 use the same files. A file starts with
  `#version 330 core`, so it compiles when somebody copies it. For OpenGL ES,
  the renderer puts another version and the precision in place of that line.
- The size of the image in the shader of images becomes a signed integer:
  GLSL 330 and GLSL ES 300 do not change `int` to `uint`.
- The vertex shader of the OpenGL backend is written by hand, because only
  OpenGL needs the direction of the y axis. It has no part in the look of a
  style: it moves pixels to the coordinates of OpenGL.
- The guide for custom renderers names the OpenGL shaders and gets notes for
  OpenGL ES.

### Shared code

- `backends/common` gets the code that calls no graphics API: the scissor rules
  and the picture sizes, the uniform blocks, the copy of the draw list with its
  groups, the queue of texture updates, and the choice of the pictures of the
  groups. The SDL3 GPU backend uses it too, and its public interface and its
  pixels do not change. One error in it goes: it could draw with a texture that
  the library had destroyed. Now it draws nothing until the next upload.

### Sample

- `samples/opengl_menu` opens an SDL3 window with an OpenGL context, draws a
  small moving 3D scene with plain OpenGL (with depth test and culling), and
  shows the page of the menu sample on top with a transparent background. It
  uses the input code of the menu sample (`menu_input.c`). It has
  `--frames N` and `--screenshot FILE` as the other samples, `--es` for an
  OpenGL ES 3.0 context, and `--time SECONDS` for the time of the screenshot.

## Testing Decisions

- A good test draws a draw list of the library through the public interface of
  the backend and reads the pixels back. It does not look at the calls.
- The seam is `rakit_ui_opengl.h`. The tests make a context with no window
  (EGL on Mesa, software) and run each case with OpenGL 3.3 core and with
  OpenGL ES 3.0.
- The pixels are compared with Chrome: the fixtures that the image tests of the
  C API have already, with the same limits, and a new fixture for the styles
  that they do not have: gradients, shadows, repeated images, sliced borders
  and a faded panel. The test support gets a way to draw a fixture with a
  renderer, in place of the copy of the shaders on the CPU, and the recording
  script also copies the images of the fixtures.
- The Chrome images are gray, so a test with known colors checks the order of
  the color channels of the vertices, the images and the uniform data.
- State: a test gives each state an unusual value, draws, and finds the same
  pixels as before and the same state after.
- The tests run three times: with the oldest versions, with the newest versions
  of Mesa, and with the oldest versions and no extensions.
- No context: a test takes the context away during `rkui_update` and the
  destruction of a document, and gives it back for the renderer.
- Dense screens: the fixtures with a pixel ratio are drawn two times, with a
  draw list that the host scaled and with the pixel ratio of the renderer.
- With no state saving, a test counts the questions of a frame to OpenGL (none),
  and another one compares the state after it with the state of a new context.
- A job of CI builds the library and the backend with Emscripten, with warnings
  as errors.
- Other cases: a second frame with `changed` 0, a texture that changes between
  frames, a draw into a framebuffer of the host, and the errors of `_create`
  with a get function that finds nothing or an old version.
- The unit tests of the scissor rules stay, with the new names. The images of
  the samples with the SDL3 GPU backend must be the same, byte for byte, before
  and after the move of the shared code.
- The tests build on Linux when the EGL files are there. The three Linux build
  jobs of CI install EGL and Mesa, so the tests also run with the address and
  the undefined behavior sanitizer, and each job fails when the test program was
  not built.
- The Linux samples job runs the new sample with both contexts and no display
  (the offscreen video driver of SDL3), and checks the generated OpenGL
  shaders. The Windows samples job compiles the backend and the sample with
  MSVC.
- CI has no picture of the SDL3 GPU backend on Linux. A person compares the
  menu sample of both backends on a computer with a GPU before the merge.

## Out of Scope

- A Vulkan backend.
- OpenGL on macOS ([ADR 0016](../adr/0016-macos-through-ci.md)). The OpenGL
  sample is not built there.
- Tests on Android and on a Raspberry Pi, and tests in a browser that run in CI.
  The guide names the drivers of the tests.
- Depth in the 3D world: the UI has no depth. An engine draws it into a texture
  for that.
- OpenGL ES 2.0 and OpenGL before 3.3.
- The benchmark program, which stays on SDL3 GPU.
