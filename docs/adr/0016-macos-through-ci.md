# 16. macOS through CI only: Metal with generated MSL

Status: accepted (2026-12-09).

## Context

Nobody on the team has a Mac, so the samples and the SDL3 GPU backend ran
only on Linux and Windows (Vulkan with SPIR-V). On macOS, SDL3 GPU uses
Metal, and Metal accepts MSL or metallib shaders, not SPIR-V. So the backend
could not start on a Mac.

The repository is public, so GitHub-hosted macOS runners cost nothing. A
probe job on `macos-15` (Apple M1, virtual, macOS 15.8.2) with SDL 3.4.20
found that Metal works there: the device is "Apple Paravirtual device" and
accepts MSL and metallib; a window, its swapchain, MSL shaders from
`slangc -target metal`, a draw and a read back of the pixels all work.

Tools that run macOS on hardware that is not Apple are not an option: the
macOS license allows macOS only on Apple hardware.

## Decision

1. macOS is checked through GitHub-hosted macOS runners only. Nobody tests
   on a Mac by hand.
2. The build compiles each Slang shader to SPIR-V and to MSL, and the
   backend embeds both on all platforms (the MSL text of all shaders is
   about 55 KB). The renderer uses SPIR-V when the device accepts it, and
   else MSL. Slang 2026.23.1 is also pinned for macOS on Apple silicon.
3. Metal does not accept `main` as a function name, so slangc names the MSL
   entry point `main_0`.
4. `scripts/generate-reference-shaders.sh` also writes the MSL references to
   `backends/sdl3_gpu/shaders/msl/`. CI fails when a generated file is not
   what the script makes, or is not in the repository.
5. A host makes the device with
   `SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL`. The backend API
   does not change; the backend header tells the host this.
6. The CI job "macOS SDL3 backend and samples (Metal)" builds SDL3 (cached),
   the backend and the samples on `macos-15`. Each sample draws 60 frames in
   a window and saves a PNG of one frame; the job uploads the PNG files and
   GitHub keeps them for 30 days. The job is not a required check yet.

## Consequences

- The backend starts on Metal, and the macOS job finds a fault of the
  device, a shader, the window or the PNG file. It does not compare pixels:
  the screenshots of the macOS runner and of a Linux GPU differ in 1 % to
  5 % of the pixels, mostly by a few levels at soft edges and by up to about
  80 levels in a few pixels of turned text, so a golden compare on macOS
  needs a tolerance. That is a later change.
- A fault that shows only on a real Mac (another GPU, a Retina screen, a
  real display) is not found. The runner is a virtual machine.
- GL 3.3 on macOS is not planned: Apple deprecated OpenGL.
- To make the macOS job a required check is a separate change, after it is
  green and stable for some time. A script that makes every CI job required
  must leave it out until then.
- A metallib (compiled MSL) would let the device skip the compile of the
  MSL text at start. The MSL text needs no Apple tools in the build, so it
  stays for now.
