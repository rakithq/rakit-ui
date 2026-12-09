# 16. macOS through CI only: Metal with generated MSL

Status: accepted (2026-12-09).

## Context

Nobody on the team has a Mac, so the samples and the SDL3 GPU backend ran
only on Linux and Windows (Vulkan with SPIR-V). On macOS, SDL3 GPU uses
Metal, and Metal accepts MSL or metallib shaders, not SPIR-V. So the backend
could not start on a Mac.

The repository is public, so GitHub-hosted macOS runners cost nothing. A
probe job ran on `macos-15` (Apple M1, virtual, macOS 15.8.2) with SDL
3.4.20. Metal works there. The device is "Apple Paravirtual device", and it
accepts MSL and metallib. The probe opened a window and got its swapchain.
It compiled MSL shaders from `slangc -target metal`, drew a triangle and
read the pixels back.

Tools that run macOS on hardware that is not Apple are not an option: the
macOS license allows macOS only on Apple hardware.

## Decision

1. Only GitHub-hosted macOS runners check macOS. Nobody tests on a Mac by
   hand.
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
   a window. A second run of each sample draws one frame to a texture and
   saves it as a PNG file. The job uploads the PNG files, and GitHub keeps
   them for 30 days. The job is not a required check yet.

## Consequences

- The backend starts on Metal. The macOS job finds a fault of the device, a
  shader, the window or the PNG file. It does not compare pixels. The
  screenshots of the macOS runner and of a Linux GPU differ in 1 % to 5 % of
  the pixels. Most differences are a few levels at soft edges. A few pixels
  of turned text differ by up to about 80 levels. Thus a test that compares
  macOS screenshots with golden images needs a tolerance. That is a later
  change.
- A fault that shows only on a real Mac (another GPU, a Retina screen, a
  real display) is not found. The runner is a virtual machine.
- GL 3.3 on macOS is not planned: Apple deprecated OpenGL.
- To make the macOS job a required check is a separate change, after it is
  green and stable for some time. A script that makes every CI job required
  must leave it out until then.
- With a metallib (compiled MSL), the device does not compile the MSL text
  at start. The build makes MSL text because it needs no Apple tools, so the
  backend keeps MSL text for now.
