# Spec: SDL3 GPU backend on Metal, checked in macOS CI

Status: ready

## Problem Statement

Nobody on the team has a Mac. CI already builds the core and runs its tests
on macOS, but the SDL3 GPU backend has only SPIR-V shaders, and Metal (the
SDL3 GPU driver on macOS) does not accept SPIR-V. So the backend cannot
start on a Mac, and no check shows that the samples work there.

## Solution

The backend gets MSL shaders from the same Slang sources and uses them when
the device does not accept SPIR-V. A new CI job on a GitHub-hosted macOS
runner builds the backend and the samples, runs each sample on Metal, and
keeps a PNG screenshot of each as a CI artifact. ADR 0016 records the
decision.

## User Stories

1. As an engine developer on macOS, I want the SDL3 GPU backend to start on
   Metal, so that I can use the samples and the backend on a Mac.
2. As an engine developer, I want the MSL references next to the GLSL and
   HLSL references, so that I can read and copy them into my own renderer.
3. As a maintainer without a Mac, I want CI to run the samples on macOS and
   show me their screenshots, so that I know that macOS works.
4. As a maintainer, I want CI to fail when a committed MSL reference is out
   of date, so that the references stay the same as the Slang sources.
5. As a maintainer, I want the SPIR-V path on Linux and Windows to stay the
   same, so that this change breaks nothing there.

## Implementation Decisions

- `scripts/generate-reference-shaders.sh` runs `slangc -target metal` for
  each shader and writes `backends/sdl3_gpu/shaders/msl/NAME.metal`. The
  entry point of each MSL shader is `main_0` (Metal does not accept `main`);
  the script turns off the slangc warning about the new name.
- `cmake/RakitSlang.cmake` pins the Slang 2026.23.1 package for macOS on
  Apple silicon, with its SHA-256.
- `backends/sdl3_gpu/CMakeLists.txt` compiles each Slang shader to SPIR-V
  and to MSL and embeds both (`NAME_spv.h`, `NAME_msl.h`) on all platforms.
- `renderer.c` asks the device for its shader formats: SPIR-V if the device
  accepts it, else MSL. A device that accepts neither gives
  `RKUI_ERROR_INVALID_ARGUMENT`, as a device without SPIR-V did before. The
  backend API does not change; `rakit_ui_sdl3_gpu.h` tells the host to make
  the device with `SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL`.
- The samples (first_box, text, styles) ask for a device with SPIR-V or MSL.
  `--screenshot FILE` writes PNG when FILE ends in `.png` (SDL 3.4 or later)
  and BMP else. `--frames N` (digits only, 1 to 100000) opens the window,
  draws N frames and stops; it logs the GPU driver. If the window does not
  get N frames in 10 s plus 0.1 s for each frame, the sample stops with an
  error.
- The CI job "macOS SDL3 backend and samples (Metal)" on `macos-15` builds
  SDL3 (the same pinned tag as the Linux job, cached), configures with the
  `ci-samples` preset, runs each sample with `--frames 60`, saves a PNG of
  each sample and of the text sample at `--scale 2`, and uploads the PNG
  files as the artifact `macos-screenshots` (kept 30 days). The job is not a
  required check.
- The SDL3 cache folder moves to `$RUNNER_TEMP/sdl3` in both SDL3 jobs:
  actions/cache does not accept a path with `..`, so the old path saved
  nothing.

## Testing Decisions

- The macOS job is the test of the Metal path: it fails when the device, a
  shader, a pipeline, the window, the swapchain or the PNG file fails. It
  does not compare pixels.
- The Linux SDL3 job runs the shader script and fails when a generated file
  changes or is not in the repository.
- CTest checks that each sample stops with an error for a bad `--frames`
  value (0, 100001, 5x, 3.9, +2, " 2", -4294967295, empty). The samples
  check the value before they start SDL, so these tests need no GPU.
- On a Linux machine with a GPU (Vulkan), the screenshots of each sample
  must be byte for byte the same before and after the change, so the SPIR-V
  path does not change.
- The existing macOS core job, the ABI check and the other jobs must stay
  green.

## Out of Scope

- A golden image compare on macOS (it needs a tolerance for GPU
  differences).
- Making the macOS job a required check.
- GL 3.3 on macOS, metallib shaders, and tests on a real Mac.
- The benchmark harness, which stays on Vulkan.
