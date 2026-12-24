# 28. OpenGL backend

Status: accepted (2026-12-24)

## Context

The library gives a draw list, and a backend draws it. The only backend uses
the SDL3 GPU API. An engine that draws with OpenGL cannot mix the two: SDL3 GPU
has no OpenGL driver. So its developer must write a renderer from the
[guide](../custom-renderer.md) before the first menu shows.

A renderer in the OpenGL context of an engine is a guest there. The engine has
its own state, its own library that loads the OpenGL functions, and its own
window library.

## Decision

1. A second backend, `backends/opengl`, for desktop OpenGL 3.3 core and later
   and for OpenGL ES 3.0 and later. It draws only with what both have, so
   there is one path in the code of the draws. Only the code that saves the
   state of the engine looks at the version and the extensions. OpenGL ES brings the backend to devices that have no
   desktop OpenGL. OpenGL on macOS stays out
   ([ADR 0016](0016-macos-through-ci.md)).

2. The host gives one function that finds OpenGL functions by name. Window
   libraries have such a function (`SDL_GL_GetProcAddress`,
   `glfwGetProcAddress`). So the backend includes no OpenGL header, links no
   OpenGL library and needs no loader library.

3. The backend saves each state that it changes and puts it back. It also sets
   each state that can change its pixels, whatever the engine left. This costs
   some queries in each frame, but the other way, a list of states that the
   engine must repair, gives errors that are hard to find.

4. OpenGL calls happen only when the host calls the renderer. The texture
   functions, which the library calls during `rkui_update`, only keep the
   pixels. So the UI can update with no current context.

5. The fragment shaders come from the Slang sources of the SDL3 GPU backend.
   slangc has no output for OpenGL: with each GLSL profile that we tried, it
   writes GLSL 450 with the descriptor sets of Vulkan. So
   `scripts/generate-reference-shaders.sh` changes that text: it removes the
   sets and gives the varyings the same names in both stages. The files are in
   the repository, and CI checks them. The build of the backend needs no
   slangc.

6. OpenGL and OpenGL ES get the same shader text with other first lines.

7. The pictures of opacity groups are drawn upside down. The first row of an
   OpenGL texture is the lowest row of a framebuffer. The shader of the images
   expects the top row first, as the library gives images. So the vertex
   shader has a direction for the y axis. It is the only shader that is
   written by hand for OpenGL.

8. The code that calls no graphics API moves to `backends/common`: the scissor
   rules, the uniform blocks, the copy of the draw list, the queue of texture
   updates and the choice of the pictures of the opacity groups. A Vulkan backend will need the same code.

9. CI draws with Mesa in software, with no window, and compares the pixels with
   the Chrome images that the CPU copy of the shaders is compared with.

## Consequences

- A new target and a new header, and no change of the library: a new minor
  version ([ADR 0013](0013-semantic-versioning.md)).
- The reference shader of the images reads the size of the image as a signed
  integer now, because GLSL 330 does not change `int` to `uint`.
- CI tests the backend with Mesa only. Other drivers, Android and browsers are
  not tested.
- OpenGL ES cannot turn off the sRGB conversion of a framebuffer. There, the
  host must bind a framebuffer that is not sRGB.
- In WebGL 2, the index 65535 always starts a new shape. A host there sets
  `index_size` to 4.
- The pictures of the two backends are the same, but for some pixels at the
  edges of large, turned or scaled letters. The glyph shader uses the
  derivatives of the GPU, which has them for blocks of 2 x 2 pixels. OpenGL
  counts the rows from the bottom, so it can take the value from the other row
  of a block.
- The SDL3 GPU backend draws nothing after the library destroyed a texture,
  until the next upload. Before, it could use the texture that was gone.
