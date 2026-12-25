# Getting started

Rakit UI draws game menus and HUDs from HTML and CSS files, with no browser
and no JavaScript. The game loads the files, binds its values and functions
by name, sends input, and gets a draw list for each frame. The game draws
this list with its own renderer, or with one of the backends of the library:
OpenGL (3.3 core and ES 3.0) or SDL3 GPU.

This page adds Rakit UI to a game with CMake and shows a first menu in a
window with the SDL3 GPU backend. When your engine draws with OpenGL, also read
[Draw with OpenGL](#draw-with-opengl). For another graphics API, read
[Draw with your own renderer](custom-renderer.md) after this page.

## What you need

- CMake 3.28 or later and Ninja.
- A C++23 compiler with `std::expected`: MSVC 2022 17.3, GCC 13, Clang 19,
  Apple Clang 15, or later. The game itself can be in C: the API is C11.
- Git and a network connection for the first configure. CMake downloads pinned
  releases of HarfBuzz (text shaping), FreeType (glyph outlines) and one
  Wuffs file (PNG images), and checks their SHA-256.
- For the SDL3 GPU backend only: SDL3 3.2 or later, and a GPU driver with
  Vulkan (Windows and Linux) or Metal (macOS). The build also downloads the
  Slang shader compiler. The core library and the OpenGL backend need none of
  these.

## Add the library to your project

Make a folder with these files:

```text
my_game/
  CMakeLists.txt
  main.c
  menu.html
  menu.css
  fonts/NotoSans-Regular.ttf
```

The library has no built-in font and does not use the fonts of the system,
so the game ships its own TTF or OTF files. For a first try, copy
[NotoSans-Regular.ttf](../tests/browser/fonts/NotoSans-Regular.ttf) from this
repository ([license](../tests/browser/fonts/OFL.txt)).

**CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.28)
project(my_game LANGUAGES C CXX)

find_package(SDL3 3.2 REQUIRED CONFIG COMPONENTS SDL3)

include(FetchContent)
# This option builds the SDL3 GPU backend.
set(RAKIT_UI_BUILD_SAMPLES ON)
FetchContent_Declare(rakit_ui
    GIT_REPOSITORY https://github.com/rakithq/rakit-ui.git
    GIT_TAG v0.6.0
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(rakit_ui)

add_executable(my_game main.c)
target_link_libraries(my_game PRIVATE
    rakit::ui rakit::ui_desktop rakit::ui_sdl3_gpu SDL3::SDL3)

# The program reads its UI files from its own folder.
add_custom_command(TARGET my_game POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/menu.html" "${CMAKE_CURRENT_SOURCE_DIR}/menu.css"
        "$<TARGET_FILE_DIR:my_game>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/fonts" "$<TARGET_FILE_DIR:my_game>/fonts"
    VERBATIM)
if(WIN32)
    add_custom_command(TARGET my_game POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:SDL3::SDL3>" "$<TARGET_FILE_DIR:my_game>"
        VERBATIM)
endif()
```

Some points of this file:

- Keep `CXX` in `project()`: the library is C++, also when the game is C.
- Call `find_package(SDL3)` in your own file, because your target uses
  `SDL3::SDL3` too. Set `SDL3_DIR` or `SDL3_ROOT` when CMake cannot find
  SDL3.
- The option `RAKIT_UI_BUILD_SAMPLES` adds the backend together with the
  sample programs. With `EXCLUDE_FROM_ALL`, the build makes only the targets
  that your program uses, so it does not build the samples.
- A copy of the repository in your own source tree works in the same way:
  replace the `FetchContent` lines with
  `add_subdirectory(rakit-ui EXCLUDE_FROM_ALL)`.
- `find_package(rakit_ui)` does not work yet. The install step copies the
  libraries and the headers, but no CMake package file.

The libraries are:

| Target | Header | What it does |
| --- | --- | --- |
| `rakit::ui` | `rakit_ui.h`, `rakit_ui_debug.h` | The library: HTML, CSS, layout, text, input, bindings and the draw list. It calls no function of the operating system. |
| `rakit::ui_desktop` | `rakit_ui_desktop.h` | Optional helpers for Windows, Linux and macOS: a file interface on the file system, and a file watch for hot reload. |
| `rakit::ui_opengl` | `rakit_ui_opengl.h` | Optional: draws the draw list with OpenGL 3.3 core or later, or OpenGL ES 3.0 or later. |
| `rakit::ui_sdl3_gpu` | `rakit_ui_sdl3_gpu.h` | Optional: draws the draw list with the GPU API of SDL3. |

### Build options

| CMake option | Default | What it does |
| --- | --- | --- |
| `RAKIT_UI_BUILD_SAMPLES` | `OFF` | Builds the SDL3 GPU backend and the samples. Leave it `OFF` when you have your own renderer or use the OpenGL backend: then the build needs no SDL3 and no Slang. |
| `RAKIT_UI_TEXT_RASTERIZER` | `freetype` | The code that reads glyph outlines. `stb` uses stb_truetype, which needs no download. It does not check font files, so use it only with fonts that ship with the game. |
| `RAKIT_UI_BUILD_TESTS` | `OFF` in your project | Builds the tests of the library. |
| `BUILD_SHARED_LIBS` | `OFF` | `ON` builds shared libraries. This is a standard CMake option. |

For a build with no network, set `FETCHCONTENT_SOURCE_DIR_RAKIT_UI_HARFBUZZ`,
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_FREETYPE` and
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_WUFFS` to folders with the same releases.
The SDL3 GPU backend also needs `RAKIT_SLANGC`, the path of a `slangc` program of the
pinned version. For a build system other than CMake, see
[config/rakit_ui_config_example.h](../config/rakit_ui_config_example.h).

A program that ships Rakit UI also gives the notices in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

## The HTML and CSS files

The menu has a title, a text with a value of the game, and two buttons. A
click on a button calls a function of the game by its name.

**menu.html**

```html
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <title>My game</title>
  <link rel="stylesheet" href="menu.css">
</head>
<body>
  <div class="menu" data-model="game">
    <h1>My game</h1>
    <p>Games started: {{games}}</p>
    <button data-on-click="start_game()">Play</button>
    <button data-on-click="quit_game()">Quit</button>
  </div>
</body>
</html>
```

**menu.css**

```css
@font-face { font-family: "Noto Sans"; src: url(fonts/NotoSans-Regular.ttf); }

body { margin: 0; height: 100vh; display: flex; align-items: center; justify-content: center;
       font-family: "Noto Sans"; font-size: 18px; color: #e5e7eb;
       background-image: linear-gradient(to bottom, #1b2f52, #0b1220); }
.menu { display: flex; flex-direction: column; gap: 12px; width: 320px; padding: 32px;
        border-radius: 16px; background-color: #111827; box-shadow: 0 8px 24px #00000080; }
h1 { margin: 0; font-size: 40px; font-weight: normal; }
p { margin: 0 0 12px 0; color: #94a3b8; }
button { font-size: 20px; padding: 12px; color: #e5e7eb; background-color: #1e293b;
         border: 2px solid #334155; border-radius: 8px; transition: background-color 0.15s; }
button:hover { background-color: #334155; }
button:focus { border-color: #f97316; }
button:active { background-color: #f97316; }
```

The names in the files connect them to the game:

- `data-model="game"` names a data model. In this element, `{{games}}` shows
  the value `games` of the model.
- `data-on-click="start_game()"` names a function that the game registers.
- `url(...)` and `href` are relative to the file that they are in.

## The first program

The program makes a window and a GPU device with SDL3. Then it makes the
Rakit UI context, loads `menu.html`, and runs its frame loop.

**main.c**

```c
/* A menu from menu.html and menu.css, drawn with the SDL3 GPU backend. */
#include "rakit_ui.h"
#include "rakit_ui_desktop.h"
#include "rakit_ui_sdl3_gpu.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

/* The values of the game. The UI reads `games` at each update. */
typedef struct game_state {
    int32_t games;
    bool running;
} game_state;

/* The library gets all of its memory from these two functions. */
static void* allocate(void* user_data, size_t size, size_t alignment, rkui_memory_tag tag) {
    (void)user_data;
    (void)tag;
    return SDL_aligned_alloc(alignment, size);
}

static void deallocate(void* user_data, void* memory, size_t size, size_t alignment,
                       rkui_memory_tag tag) {
    (void)user_data;
    (void)size;
    (void)alignment;
    (void)tag;
    SDL_aligned_free(memory);
}

/* Gets the warnings and the errors in the HTML and CSS files. */
static void report(void* user_data, const rkui_diagnostic* diagnostic) {
    (void)user_data;
    SDL_Log("%s: %.*s:%u:%u: %.*s",
            diagnostic->severity == RKUI_SEVERITY_ERROR ? "error" : "warning",
            (int)diagnostic->file_length, diagnostic->file, (unsigned)diagnostic->line,
            (unsigned)diagnostic->column, (int)diagnostic->message_length, diagnostic->message);
}

/* data-on-click="start_game()" */
static void start_game(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    (void)call;
    ++game->games;
}

/* data-on-click="quit_game()" */
static void quit_game(void* user_data, const rkui_call* call) {
    game_state* game = (game_state*)user_data;
    (void)call;
    game->running = false;
}

/* Registers the functions and binds the values of the game. */
static bool bind_game(rkui_context* ui, game_state* game) {
    rkui_model model = 0;
    rkui_binding games;
    SDL_zero(games);
    games.struct_size = sizeof(games);
    games.type = RKUI_BINDING_INT32;
    games.data = &game->games;
    return rkui_register_function(ui, "start_game", 10, start_game, game) == RKUI_OK &&
           rkui_register_function(ui, "quit_game", 9, quit_game, game) == RKUI_OK &&
           rkui_model_create(ui, "game", 4, &model) == RKUI_OK &&
           rkui_model_bind(ui, model, "games", 5, &games) == RKUI_OK;
}

/* Loads menu.html from the folder of the program. */
static bool load_menu(rkui_context* ui) {
    rkui_document menu = 0;
    char* path = NULL;
    bool ok;
    if (SDL_asprintf(&path, "%smenu.html", SDL_GetBasePath()) < 0) {
        return false;
    }
    ok = rkui_document_load(ui, path, SDL_strlen(path), &menu) == RKUI_OK;
    SDL_free(path);
    return ok;
}

/* Makes the context. Gives null when it cannot make it or load the menu. */
static rkui_context* create_ui(rkui_sdl3_gpu_renderer* renderer, game_state* game) {
    rkui_context* ui = NULL;
    rkui_context_desc desc;
    SDL_zero(desc);
    desc.struct_size = sizeof(desc);
    desc.version = RKUI_VERSION;
    desc.allocator.allocate = allocate;
    desc.allocator.deallocate = deallocate;
    desc.diagnostics.report = report;
    /* The most memory for panels that fade as one picture. */
    desc.group_memory_limit = (size_t)64 * 1024 * 1024;
    if (rkui_desktop_get_file_interface(&desc.files) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_get_texture_interface(renderer, &desc.textures) != RKUI_OK ||
        rkui_context_create(&desc, &ui) != RKUI_OK) {
        SDL_Log("cannot make the Rakit UI context");
        return NULL;
    }
    if (!bind_game(ui, game) || !load_menu(ui)) {
        SDL_Log("cannot load the menu");
        rkui_context_destroy(ui);
        return NULL;
    }
    return ui;
}

/* Gives one event to the UI. */
static void send_event(rkui_context* ui, SDL_Window* window, const SDL_Event* event) {
    /* The UI uses the pixels of the window; SDL gives the mouse in points. */
    const float density = SDL_GetWindowPixelDensity(window);
    switch (event->type) {
    case SDL_EVENT_MOUSE_MOTION:
        rkui_pointer_move(ui, event->motion.x * density, event->motion.y * density, NULL);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button == SDL_BUTTON_LEFT) {
            rkui_pointer_move(ui, event->button.x * density, event->button.y * density, NULL);
            rkui_pointer_button(ui, RKUI_POINTER_BUTTON_PRIMARY, event->button.down ? 1 : 0, NULL);
        }
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        rkui_pointer_leave(ui, NULL);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (event->key.key == SDLK_RETURN || event->key.key == SDLK_SPACE) {
            if (!event->key.repeat) {
                rkui_accept(ui, event->key.down ? 1 : 0, NULL);
            }
        } else if (event->key.down && event->key.key == SDLK_UP) {
            rkui_navigate(ui, RKUI_NAV_UP, NULL);
        } else if (event->key.down && event->key.key == SDLK_DOWN) {
            rkui_navigate(ui, RKUI_NAV_DOWN, NULL);
        }
        break;
    default:
        break;
    }
}

/* Updates the UI and draws it to `target`. */
static bool draw_ui(rkui_context* ui, rkui_sdl3_gpu_renderer* renderer,
                    SDL_GPUCommandBuffer* commands, SDL_GPUTexture* target, Uint32 width,
                    Uint32 height, float delta_time) {
    rkui_viewport viewport;
    rkui_draw_list draw_list;
    SDL_GPUColorTargetInfo color_target;
    SDL_GPURenderPass* pass;

    SDL_zero(viewport);
    viewport.struct_size = sizeof(viewport);
    viewport.width = (float)width;
    viewport.height = (float)height;
    SDL_zero(draw_list);
    draw_list.struct_size = sizeof(draw_list);
    if (rkui_set_viewport(ui, &viewport) != RKUI_OK || rkui_update(ui, delta_time) != RKUI_OK ||
        rkui_render(ui, &draw_list) != RKUI_OK ||
        rkui_sdl3_gpu_renderer_upload(renderer, commands, &draw_list) != RKUI_OK) {
        return false;
    }

    /* A game draws its scene first, and the UI on top of it. */
    SDL_zero(color_target);
    color_target.texture = target;
    color_target.load_op = SDL_GPU_LOADOP_CLEAR;
    color_target.store_op = SDL_GPU_STOREOP_STORE;
    pass = SDL_BeginGPURenderPass(commands, &color_target, 1, NULL);
    rkui_sdl3_gpu_renderer_draw(renderer, commands, pass, width, height);
    SDL_EndGPURenderPass(pass);
    return true;
}

static void run(SDL_GPUDevice* device, SDL_Window* window, rkui_context* ui,
                rkui_sdl3_gpu_renderer* renderer, game_state* game) {
    Uint64 last_time = SDL_GetTicksNS();
    while (game->running) {
        const Uint64 time = SDL_GetTicksNS();
        const float delta_time = (float)(time - last_time) / (float)SDL_NS_PER_SECOND;
        SDL_GPUCommandBuffer* commands;
        SDL_GPUTexture* target = NULL;
        Uint32 width = 0;
        Uint32 height = 0;
        SDL_Event event;
        last_time = time;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                game->running = false;
            }
            send_event(ui, window, &event);
        }
        commands = SDL_AcquireGPUCommandBuffer(device);
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, window, &target, &width, &height)) {
            SDL_Log("cannot get the window texture: %s", SDL_GetError());
            SDL_CancelGPUCommandBuffer(commands);
            return;
        }
        /* A window that is not visible has no texture. */
        if (target != NULL &&
            !draw_ui(ui, renderer, commands, target, width, height, delta_time)) {
            SDL_Log("cannot draw the UI");
            game->running = false;
        }
        SDL_SubmitGPUCommandBuffer(commands);
    }
}

int main(int argc, char** argv) {
    game_state game = {0, true};
    SDL_GPUDevice* device = NULL;
    SDL_Window* window = NULL;
    rkui_sdl3_gpu_renderer* renderer = NULL;
    rkui_context* ui = NULL;
    (void)argc;
    (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO)) {
        device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL, false,
                                     NULL);
        window = SDL_CreateWindow("My game", 960, 540, SDL_WINDOW_RESIZABLE);
    }
    if (device == NULL || window == NULL || !SDL_ClaimWindowForGPUDevice(device, window) ||
        rkui_sdl3_gpu_renderer_create(device, SDL_GetGPUSwapchainTextureFormat(device, window),
                                      &renderer) != RKUI_OK) {
        SDL_Log("cannot start the renderer: %s", SDL_GetError());
        return 1;
    }

    ui = create_ui(renderer, &game);
    if (ui != NULL) {
        run(device, window, ui, renderer, &game);
    }

    /* The context destroys its textures through the renderer, so it goes
     * first. */
    rkui_context_destroy(ui);
    rkui_sdl3_gpu_renderer_destroy(renderer);
    SDL_ReleaseWindowFromGPUDevice(device, window);
    SDL_DestroyWindow(window);
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return ui != NULL ? 0 : 1;
}
```

Build and run it. On Windows, use a developer prompt of Visual Studio:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build/my_game
```

Click **Play**, or press the down arrow key and Enter: the number in the menu
goes up. **Quit** closes the program.

Some points of the program:

- Set all fields of a struct with a `struct_size` field to zero first. Then
  set `struct_size`, and `version` in `rkui_context_desc`. A field that stays
  zero gets its default.
- Text arguments have a pointer and a length. They need no zero at the end.
- The order in each frame is input, `rkui_set_viewport`, `rkui_update`,
  `rkui_render`, then the draw. The library has no clock:
  the game gives the time in seconds since the last update, and the CSS
  transitions use it.
- The arrays of the draw list belong to the context. They are valid until
  the next `rkui_update`, document load or unload.
- One thread uses a context at a time.

## Draw with OpenGL

An engine that draws with OpenGL uses the OpenGL backend. It works in the
context of the engine: OpenGL 3.3 core or later, or OpenGL ES 3.0 or later. It
needs no CMake option, no SDL3 and no OpenGL loader library. Link
`rakit::ui_opengl`, and leave out `RAKIT_UI_BUILD_SAMPLES` and SDL3.

At the start, with your OpenGL context current:

```c
#include "rakit_ui_opengl.h"

/* my_engine_get_gl_function finds an OpenGL function by its name, as
 * SDL_GL_GetProcAddress and glfwGetProcAddress do. */
rkui_opengl_renderer* renderer = NULL;
if (rkui_opengl_renderer_create(my_engine_get_gl_function, &renderer) != RKUI_OK) {
    /* The context is too old, or no context is current. */
}
rkui_opengl_renderer_get_texture_interface(renderer, &desc.textures);
/* Now make the context of the library with desc. */
```

In each frame, after the scene:

```c
rkui_viewport viewport = {.struct_size = sizeof(viewport)};
rkui_draw_list draw_list = {.struct_size = sizeof(draw_list)};
viewport.width = (float)width / pixel_ratio; /* The framebuffer has width x height pixels. */
viewport.height = (float)height / pixel_ratio;
viewport.pixel_ratio = pixel_ratio; /* For example 2 on a dense screen, or 1. */
rkui_set_viewport(ui, &viewport);
rkui_update(ui, delta_time);
rkui_render(ui, &draw_list);
rkui_opengl_renderer_set_pixel_ratio(renderer, pixel_ratio);
rkui_opengl_renderer_upload(renderer, &draw_list);
rkui_opengl_renderer_draw(renderer, width, height);
```

- The UI goes to the framebuffer that is bound for drawing. Bind your own one
  to put the UI on a screen in the 3D world.
- With a pixel ratio, the page is as large as with a ratio of 1, and its text,
  its edges and its faded panels have all the pixels of the screen. Pointer
  positions are in CSS px: divide pixels by the ratio.
- The renderer sets the OpenGL state that it needs and puts yours back. You do
  not have to turn off your depth test or your culling. In a compatibility
  profile, turn off the alpha test and the polygon stipple, and use one polygon
  mode for both sides.
- When `upload` gives `RKUI_ERROR_OUT_OF_MEMORY`, `draw` draws nothing. The next
  frame uploads all again.
- The colors need no sRGB conversion. On desktop OpenGL, the renderer turns
  `GL_FRAMEBUFFER_SRGB` off for its draws. OpenGL ES cannot turn it off: bind a
  framebuffer there that is not sRGB.
- Your OpenGL context must be current only for `create`, `upload`, `draw` and
  `destroy`. `rkui_update` calls no OpenGL function.
- At the end, destroy the context of the library first, then the renderer.
- On a Windows PC with two GPUs, a program can get the slower one. The drivers
  of NVIDIA and AMD use the fast one when the program (not a library) exports
  `NvOptimusEnablement` and `AmdPowerXpressRequestHighPerformance` with the
  value 1, as the sample below does.
- CI tests the backend with the Mesa drivers on Linux. It was also tested by
  hand on Windows, with an NVIDIA RTX 2060 (driver 617.14) and an Intel HD
  Graphics 4600 (driver 20.19.15.4624). Nobody tested it on AMD yet.

The [OpenGL menu sample](../samples/opengl_menu/main.c) shows most of this: a 3D
scene in plain OpenGL with a menu on top.

### In a web page

With [Emscripten](https://emscripten.org), the library and the OpenGL backend
also run in a web page, as WebAssembly with WebGL 2. CI builds them with
Emscripten 7.0.5:

```sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DRAKIT_UI_BUILD_TESTS=OFF
cmake --build build/web --target rakit_ui rakit_ui_opengl
```

[web/demo.c](../web/demo.c) is a full host for a web page. The steps are:
make a WebGL 2 context, and give the function of Emscripten that finds the
OpenGL functions:

```c
#include <emscripten/html5.h>

static rkui_opengl_function get_gl_function(const char* name) {
    return (rkui_opengl_function)emscripten_webgl_get_proc_address(name);
}

EmscriptenWebGLContextAttributes attributes;
emscripten_webgl_init_context_attributes(&attributes);
attributes.majorVersion = 2;
emscripten_webgl_make_context_current(emscripten_webgl_create_context("#canvas", &attributes));

rkui_opengl_renderer_create(get_gl_function, &renderer);
rkui_opengl_renderer_set_state_saving(renderer, 0);
desc.index_size = 4;
```

- Link with `-sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2` and
  `-sGL_ENABLE_GET_PROC_ADDRESS=1`.
- Link with `-sSTACK_SIZE=1MB`. A page can have 256 levels of elements, and they
  do not fit in the 64 KB stack that Emscripten gives. A stack that is too small
  damages other memory with no error.
- The library is C++. When your own files are all C, also link with
  `-sDEFAULT_TO_CXX`, so that the program gets the C++ library.
- Set `index_size` in `rkui_context_desc` to 4. In WebGL 2, the index 65535
  always starts a new shape, and the draw list can use it with 16-bit indices.
- `rkui_opengl_renderer_set_state_saving(renderer, 0)` makes each frame faster:
  a question about the OpenGL state is slow in a browser. The renderer then does
  not put your state back, so set the state that your own draws need after it.
  When you draw the UI into your own framebuffer, bind it between `upload` and
  `draw`. When you draw with a JavaScript library that remembers the state,
  tell it to forget it, or leave the state saving on.
- The pixel ratio is `emscripten_get_device_pixel_ratio()`. Give the canvas its
  size in CSS px multiplied by the ratio.
- A browser can take the WebGL context away, and phones do this more often. All
  textures are then gone. In the event `webglcontextlost`, call
  `preventDefault()`, and destroy the context of the library, the renderer and the
  WebGL context. In `webglcontextrestored`, make them again and load your
  documents. The values of your data models are in your program, so they stay.
- The library has no touch input. [web/src/touch.js](../web/src/touch.js) changes a
  finger into calls of `rkui_pointer_move`, `rkui_pointer_button` and
  `rkui_pointer_wheel`: a tap is a click, and a drag scrolls.
- The backend was tested on Windows in Chrome 159, with the two GPUs above, and
  in Firefox 162, with only the Intel GPU. It was also tested in Safari on an
  iPhone. Nobody tested it on Android yet.

## Give your own files and memory

The library reads each file through `rkui_context_desc.files`. The desktop
helpers read from the file system. A game with its own package files gives
two functions in place of them:

```c
static rkui_result load_file(void* user_data, const char* path, size_t path_length,
                             const void** out_data, size_t* out_size) {
    const package_file* file = find_in_package((const package*)user_data, path, path_length);
    if (file == NULL) {
        return RKUI_ERROR_FILE_READ;
    }
    *out_data = file->data;
    *out_size = file->size;
    return RKUI_OK;
}

static void release_file(void* user_data, const void* data, size_t size) {
    /* The package stays in memory, so there is nothing to free. */
    (void)user_data;
    (void)data;
    (void)size;
}
```

```c
desc.files.user_data = my_package;
desc.files.load = load_file;
desc.files.release = release_file;
```

The bytes must stay valid until the library calls `release`. The library asks
for the HTML file with the path that you give to `rkui_document_load`. For
style sheets, fonts and images, it puts the folder of the file with the link
in front of the relative path.

The allocator gets the size, the alignment and a tag for each block, for
example `RKUI_MEMORY_TAG_TEXT`, so a game can count the memory of each part
of the UI. When it gives null, the function that needs the memory returns
`RKUI_ERROR_OUT_OF_MEMORY`.

## Handle events

`data-on-click` calls a registered function by its name, as in the first
program. The call can have arguments, for example
`data-on-click="load_game(slot.id)"`, and the function reads them from
`call->arguments`.

A game can also add a listener to an element from code:

```c
static void on_play_focus(void* user_data, const rkui_event* event) {
    (void)user_data;
    (void)event;
    SDL_Log("the play button has the focus");
}
```

```c
rkui_element play = 0;
rkui_listener listener = 0;
if (rkui_document_query_selector(ui, menu, "button", 6, &play) == RKUI_OK && play != 0) {
    rkui_element_add_listener(ui, play, RKUI_EVENT_FOCUS, on_play_focus, NULL, &listener);
}
```

Both kinds of function run during the input call that causes the event, for
example `rkui_pointer_button`. They can call other functions of the library,
but not `rkui_context_destroy`.

Each input function gives 1 in `out_used` when the UI used the event. Then
the game does not use the same event for its own controls:

```c
uint32_t used = 0;
rkui_pointer_button(ui, RKUI_POINTER_BUTTON_PRIMARY, 1, &used);
if (!used) {
    fire_weapon();
}
```

For text inputs, the mouse wheel, the back button and gamepads, see
`rkui_key`, `rkui_text_input`, `rkui_pointer_wheel`, `rkui_back` and
`rkui_navigate` in [rakit_ui.h](../include/rakit_ui.h). The
[menu sample](../samples/menu/main.c) uses all of them.

## Hot reload

With a file watch, a saved HTML or CSS file shows in the game at once. The
bound values and the focus stay, and a file with an error keeps the old
screen. Use the file interface of the watch in place of
`rkui_desktop_get_file_interface`:

```c
rkui_desktop_watch* watch = NULL;
if (rkui_desktop_watch_create(&watch) != RKUI_OK ||
    rkui_desktop_watch_get_file_interface(watch, &desc.files) != RKUI_OK) {
    SDL_Log("cannot make the file watch");
}
```

Then poll the watch in each frame, before `rkui_update`, and destroy it after
the context:

```c
rkui_desktop_watch_poll(watch, ui, NULL);
```

The watch sees the files that the program reads. The first program reads the
copies next to the executable, so change those, or load the menu from your
source folder. Images and fonts do not reload. A reload of an HTML file makes
new elements, so find the elements and add the listeners again. A game with its
own file watch calls `rkui_file_changed`. See
[ADR 0011](adr/0011-hot-reload.md).

## Debug overlay

The debug overlay shows the boxes of the elements on top of the UI: an
outline for each element, the margin, border, padding and content of the
element under the pointer, and the focused element. The call is in
`rakit_ui_debug.h`, and the overlay shows at the next update:

```c
rkui_set_debug_overlay(ui, RKUI_DEBUG_OVERLAY_ALL); /* 0 turns it off */
```

The same header has `rkui_get_memory_stats`, which gives the current and the
largest memory use for each memory tag. See
[ADR 0012](adr/0012-debug-overlay-and-memory-report.md).

## Errors and warnings

- Each function that can fail returns an `rkui_result`. `RKUI_OK` is 0. The
  comment of each function in the header names the errors that it can give.
- The diagnostics callback gets the problems in the files, with the file, the
  line, the column and a message. Always set it while you develop: without
  it, a wrong CSS value gives no sign.
- A warning does not stop the load, for example for a CSS property that the
  library does not know. An error does: `rkui_document_load` then returns
  `RKUI_ERROR_PARSE` or `RKUI_ERROR_FILE_READ`.
- `RKUI_ERROR_BUSY` tells that a host function that may only read, for
  example a function in a `{{ }}` binding, tried to change the context.
- `RKUI_ERROR_VERSION_MISMATCH` from `rkui_context_create` tells that the
  header and the compiled library do not match. Before 1.0, both need the
  same minor version.

When the text does not show, look for a warning about `@font-face` first:
text with no font is not drawn.

## Next steps

- [Rakit UI for web developers](web-developers.md): the page for the person
  who writes the HTML and CSS files.
- [Draw with your own renderer](custom-renderer.md): the draw list, the
  materials and the textures.
- [rakit_ui.h](../include/rakit_ui.h): the full C API, with a comment on each
  function.
- [The list of features](../README.md#what-works-today): the HTML and CSS
  that works now.
- [The specification of milestone 1](specs/m1-main-menu.md).
- [Decisions](adr): the reasons for the design, one file for each decision.
- [Samples](../README.md#samples): `samples/text` shows lists, languages,
  templates and hot reload, and `samples/menu` is a full main menu with a
  settings screen.
- [CHANGELOG.md](../CHANGELOG.md): the changes in each release.
