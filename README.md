# Rakit UI

A retained-mode game UI library in C++23 with a stable C API. A UI author
writes HTML and CSS; the game engine loads the files, binds game data and
functions by name, sends input, and draws the draw list that the library
returns.

Status: early work on milestone 1 (see
[docs/specs/m1-main-menu.md](docs/specs/m1-main-menu.md)). Today a host can
load an HTML document with its CSS files and fonts, lay out blocks, flexbox
and lines of text, and get a draw list of solid rectangles and SDF glyphs.

## Build

Needs CMake 3.28 or later, Ninja, and a C++23 compiler with `std::expected`
(MSVC 2022 17.3, GCC 13, Clang 19, Apple Clang 15, or later).

The first configure downloads the pinned releases of HarfBuzz and FreeType
(`cmake/RakitTextDependencies.cmake`). For a build with no network, set
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_HARFBUZZ` and
`FETCHCONTENT_SOURCE_DIR_RAKIT_UI_FREETYPE` to folders with the same
releases. `-DRAKIT_UI_TEXT_RASTERIZER=stb` uses stb_truetype in place of
FreeType; stb_truetype does not check font files, so use it only with fonts
that ship with the game. A program that ships Rakit UI also gives the notices in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

```sh
cmake --workflow --preset ci-sanitize       # Linux and macOS
cmake --workflow --preset ci-sanitize-msvc  # Windows, from a developer prompt
```

Other presets: `debug`, `release`, `sanitize`, `abi`, `samples`. Use
`cmake --list-presets` to see all.

## Samples

The `samples` preset also builds the SDL3 GPU backend and the sample
programs. It needs SDL3 3.2 or later and `glslangValidator`, and the GPU
device must accept SPIR-V (Vulkan on Linux and Windows).

```sh
cmake --preset samples
cmake --build build/samples
build/samples/samples/first_box                      # opens a window
build/samples/samples/first_box --screenshot box.bmp # saves one frame
build/samples/samples/text                           # text at three sizes
```

## Layout

- `include/rakit_ui.h`: the public C API. Rules: [docs/c-api-rules.md](docs/c-api-rules.md).
- `include/rakit_ui_desktop.h` and `src/desktop/`: the optional desktop
  helpers (the default file interface). The only module with OS calls.
- `backends/sdl3_gpu/`: the SDL3 GPU backend, with the reference shaders.
- `samples/`: sample programs.
- The C++ code follows [docs/coding-conventions.md](docs/coding-conventions.md).
- `src/core/`: the core, in C++ (no exceptions, no RTTI, no OS calls).
- `src/text/`: fonts, shaping and SDF glyph images, over HarfBuzz and
  FreeType or stb_truetype ([docs/adr/0003-text-stack.md](docs/adr/0003-text-stack.md)).
- `third_party/`: stb_truetype.
- `src/capi/`: the C API over the core.
- `tests/capi/`: tests through the C API, with the headless test host in
  `tests/support/`.
- `tests/unit/`: unit tests at the C++ interfaces of core modules.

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
```

It needs Linux, Python 3, and `abidiff` and `abidw` (package
`abigail-tools`).

## License

zlib. See [LICENSE](LICENSE).
