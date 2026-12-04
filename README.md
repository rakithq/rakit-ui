# Rakit UI

A retained-mode game UI library in C++23 with a stable C API. A UI author
writes HTML and CSS; the game engine loads the files, binds game data and
functions by name, sends input, and draws the draw list that the library
returns.

Status: early work on milestone 1 (see
[docs/specs/m1-main-menu.md](docs/specs/m1-main-menu.md)). Today the C API
can make and destroy a context with a host allocator.

## Build

Needs CMake 3.28 or later, Ninja, and a C++23 compiler with `std::expected`
(MSVC 2022 17.3, GCC 13, Clang 19, Apple Clang 15, or later).

```sh
cmake --workflow --preset ci-sanitize       # Linux and macOS
cmake --workflow --preset ci-sanitize-msvc  # Windows, from a developer prompt
```

Other presets: `debug`, `release`, `sanitize`, `abi`. Use
`cmake --list-presets` to see all.

## Layout

- `include/rakit_ui.h`: the public C API. Rules: [docs/c-api-rules.md](docs/c-api-rules.md).
- The C++ code follows [docs/coding-conventions.md](docs/coding-conventions.md).
- `src/core/`: the core, in C++ (no exceptions, no RTTI, no OS calls).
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

It needs Linux and `abidiff` (package `abigail-tools`).

## License

zlib. See [LICENSE](LICENSE).
