# Rakit UI

A retained-mode game UI library in C++23 with a stable C API. A UI author
writes HTML and CSS; the game engine loads the files, binds game data and
functions by name, sends input, and draws the draw list that the library
returns.

Status: early work on milestone 1 (see
[docs/specs/m1-main-menu.md](docs/specs/m1-main-menu.md)). Today the C API
can make and destroy a context with a host allocator.

## Build

Needs CMake 3.28 or later, Ninja, and a C++23 compiler (MSVC 2022, GCC 13,
Clang 17, Apple Clang 15, or later).

```sh
cmake --workflow --preset ci-sanitize       # Linux and macOS
cmake --workflow --preset ci-sanitize-msvc  # Windows, from a developer prompt
```

Other presets: `debug`, `release`, `sanitize`, `abi`. Use
`cmake --list-presets` to see all.

## Layout

- `include/rakit_ui.h`: the public C API. Rules: [docs/c-api-rules.md](docs/c-api-rules.md).
- `src/core/`: the core, in C++ (no exceptions, no RTTI, no OS calls).
- `src/capi/`: the C API over the core.
- `tests/capi/`: tests through the C API, with the headless test host in
  `tests/support/`.
- `tests/unit/`: unit tests at the C++ interfaces of core modules.

## ABI check

```sh
sh scripts/abi-check.sh develop
```

It needs Linux and `abidiff` (package `abigail-tools`).

## License

zlib. See [LICENSE](LICENSE).
