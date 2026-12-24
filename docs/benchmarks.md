# Benchmarks

Rakit UI has two kinds of benchmarks. Both are for development only: the
library never links to them, the build makes them only when you turn on
their option, and the install and the release package do not contain them.

- **C API benchmarks** (`RAKIT_UI_BUILD_BENCHMARKS`): the performance targets
  of milestone 1, through the public C API, with no GPU.
- **Comparison benchmark** (`RAKIT_UI_BUILD_COMPARISON`): the same screens
  in Rakit UI and in other open UI libraries, in a window, with a GPU.

## C API benchmarks

```sh
cmake --preset release -DRAKIT_UI_BUILD_BENCHMARKS=ON
cmake --build build/release --target rakit_ui_benchmarks
build/release/benchmarks/rakit_ui_benchmarks
```

Each benchmark prints one JSON line with the median, the 99th percentile
(p99) and the minimum time in milliseconds, the allocations of the library
in all timed samples, and the peak of the memory that the library holds
(`peak_kb`). The time of `parse` includes the load of the two fonts of the
screen (about 3 ms on the laptop). With fewer than 100 samples, the p99 is
one of the largest samples, and with 3 samples (`list_load`) it is the
median.

| Benchmark | What it measures | Target (spec) |
| --- | --- | --- |
| `update_changed` | `rkui_update` and `rkui_render` of a 1,000-element screen in which one bound value changed | less than 0.5 ms |
| `update_unchanged` | The same with no change, and the allocations in it | close to 0 ms, no allocation |
| `layout_flex` | An update of the same screen after the width of the inventory changed: all boxes get their layout again, with flex layout | (comparison) |
| `layout_grid` | The same with a CSS grid for the slots and one in each slot | (comparison) |
| `layout_unchanged` | An update of the screen with the grids with no change | close to 0 ms, no allocation |
| `parse` | `rkui_document_load` of a 50 KB HTML and CSS screen | less than 5 ms |
| `list_load` | Load and first frame of a data-for list of 2,000 rows (10,000 elements) | (slow spot) |
| `list_change` | An update after one value of the list changed | (slow spot) |
| `list_hover` | An update after the pointer moved to another row | (slow spot) |
| `list_read` | An update with no change, when the list binding is not manual | (slow spot) |

`--filter TEXT` runs only the benchmarks whose name has TEXT. `--repeat N`
makes the load benchmarks take N times more samples.

CI runs these benchmarks for each pull request and compares them with two
older builds, on the same runner and in turns
(`scripts/compare-benchmarks.py`):

- **the base** of the pull request, to find one slow change;
- **the last release** (the last version tag that the branch contains), to
  find many small slow changes that together are too much. When the files are
  the same as in that release, CI takes the release before it.

Each comparison is a job of its own, and it fails when a benchmark is more
than 10% (and more than 0.01 ms) slower. A failure against the last release
only does not have to come from the pull request itself: look at the
changes since that release too. A new benchmark has nothing to compare with
until the next release. A benchmark that was renamed or removed after the
last release fails that job until the next release.

## Comparison benchmark

### What it compares

| Library | Version | Why | Notes |
| --- | --- | --- | --- |
| Rakit UI | this commit | The library that we test | Release build, C API, SDL3 GPU backend |
| RmlUi | 6.3 | Main peer: retained mode with HTML and CSS | Its SDL GPU renderer, its data bindings |
| Chrome | the installed browser | Full browser | Laptop: headless Chromium, through the DevTools protocol |
| CEF | binary distribution | A browser as a game embeds it | Windows PC: offscreen paint into a CPU buffer, copied to a GPU texture |
| Dear ImGui | 1.93.1 | Reference point only | Immediate mode: the screens are code. Not in the ranking |

litehtml is not in the comparison: it needs a drawing back end of its own.
Closed libraries (NoesisGUI, Coherent Gameface, Ultralight) are not in it,
because their licenses often do not let you publish benchmark results.

### The screens

The screens are in `benchmarks/screens`:

- `html/`: the Rakit UI screens. Chrome shows the same files.
- `chrome/`: the screens with bindings, for Chrome and CEF: the bound values
  are in the HTML, and a small script makes the list.
- `rmlui/`: the same screens in RML and RCSS, with RmlUi data bindings.

`generate.py` writes the long screens and `screen_data.h` (the bound values
for the native programs). The menu is written by hand.

| Screen | Content |
| --- | --- |
| `menu` | A game main menu: 7 buttons with hover transitions, 3 cards, gradients, shadows |
| `settings` | 50 settings rows (checkboxes, ranges, text fields) bound to a data model, in a scroll panel |
| `list` | A high score list: data-for over 2,000 rows, 5 elements in each row, in a scroll panel |
| `nested` | A scroll panel with 20 inner scroll panels of 30 lines each |

All libraries show almost the same image. The differences:

- The RmlUi SDL GPU renderer cannot draw gradients and box shadows (they need
  render layers and shaders). The RmlUi menu has the nearest solid colors
  there and no box shadows, so RmlUi draws a bit less on that screen. Also
  on hover, the primary button of RmlUi gets a solid color, where the others
  keep a gradient.
- RmlUi draws less in other places too:
  - its text shadow (a font effect) has no blur, so the menu title shadow is
    sharp,
  - its checkboxes have no check mark and its ranges no blue fill (these
    need images, and the benchmark loads none),
  - RCSS has no `cubic-bezier`, so its transitions use `quadratic-out`, the
    RmlUi tween nearest to the CSS default (`ease`).
- Dear ImGui has no CSS: its screens copy the look in code, with
  approximately the same boxes. Its text is about a quarter smaller: an
  ImGui font size is the line height, not the em size of CSS.

### Phases and measurements

Each program run measures one screen of one library:

1. **Load**: the time from the load call to the first frame on the screen
   (after the GPU finished it).
2. **Idle**: 1,000 frames with no input.
3. **Animate**: 1,000 frames in which the pointer goes to the next item of a
   fixed path each 15 frames, so that a 0.2 s hover transition always runs.
4. **Scroll**: 1,000 frames in which the wheel turns 8 px each frame over a
   scroll panel, and turns back each 120 frames.

Before each phase, 120 frames warm up. For each frame the benchmark records:

- **Library CPU time**: the time of the update call and of the draw call of
  the library (RmlUi makes its geometry in the draw call, Rakit UI in the
  update).
- **Full frame time**: the time from the start of one frame to the start of
  the next, with the GPU draw, the copy to the window and the present.

It reports the median and the 99th percentile of each. Memory is the
resident memory of the process: before the load, after the idle phase
(steady state), at the end, and its peak (read after each frame, and on
Windows also from the system). The tables show the steady state and the
peak, each minus the memory before the load.

### Rules for a fair test

- The same window size (1280 x 720), pixel ratio 1, GPU API (Vulkan through
  SDL3 GPU for the native libraries) and present mode (immediate, so no
  vsync) for all libraries. Release builds.
- Each frame advances the native libraries by 1/60 s, so that all of them
  show the same animation at any speed.
- Each library draws into a color texture of the same format. The harness
  copies it to the window: this copy is the same for all.
- Bindings tell the library when a value changed (RmlUi dirty variables,
  Rakit UI manual bindings), so that no library reads the values at each
  frame.
- 120 warm-up frames before each phase, 3 program runs for each library and
  screen, and the median of the runs.
- Close other programs, and keep the machine on mains power.

Chrome and CEF are different, and the results must be read with this:

- Chrome runs on its own clock: each phase runs for the same time as the
  native phases at 60 frames each second, with the same input at the same
  times, and Chrome draws as many frames as it can. With nothing to draw,
  Chrome draws only at the display rate (about 60 frames each second), so
  its idle frame time is about 17 ms.
- The Chrome CPU time is the CPU time of its renderer process (all threads)
  in a phase, divided by the frames: a mean, not a median, and no p99. The
  GPU process is not in it.
- Chrome memory is the proportional resident memory (PSS) of all its
  processes: each shared page counts once, divided between the processes
  that use it. Its peak is the larger of two readings (after the idle
  phase and at the end), not a reading after each frame as for the native
  libraries: a short peak between them does not show.
- CEF: each update sends one begin frame and waits for its paint, and the
  draw copies the paint into a GPU texture. A 1 px element changes each frame,
  so that each begin frame gives a paint. CEF runs transitions on its own
  clock, and paints with software compositing (see the results).
- CEF memory is the memory of the main process only: the CEF renderer and
  GPU processes are not in it, so the CEF memory is too low.

### How to run it

```sh
cmake --preset release -DRAKIT_UI_BUILD_COMPARISON=ON -DRAKIT_UI_BUILD_TESTS=OFF
cmake --build build/release
python3 benchmarks/comparison/run_all.py --bin build/release/benchmarks --runs 3 --out bench-results
python3 benchmarks/comparison/charts.py bench-results/summary.jsonl bench-results
```

The comparison option needs SDL3 (as the samples) and FreeType (for RmlUi),
and downloads RmlUi and Dear ImGui (pinned by hash). For CEF, download a
binary distribution and add `-DRAKIT_UI_BENCH_CEF_ROOT=<folder>`.

One program runs one screen: for example
`rakit_bench_rmlui --screen list --folder screens/rmlui`.
`--screenshot FILE.bmp` saves the first frame and stops.
`benchmarks/comparison/chrome_runner.py --screen list` runs headless Chrome
(`--window` shows a window).

`run_all.py` exits with 1 when a run failed: its summary then has fewer
runs for that library and screen. `--libraries` and `--screens` choose
what runs (on Windows, use `cef` and not `chrome`), and `--frames` and
`--warmup` set the frames of each phase. `run_all.py --summarize
bench-results/raw.jsonl` makes the summary again from stored runs.

## Results

Each cell with two numbers is "median / p99". Chrome gives no CPU p99 (see
above). Dear ImGui is a reference point only.

### Windows PC (reference numbers)

Intel Core i5-4670 (4 cores, 3.4 GHz), 16 GB, NVIDIA GeForce RTX 2060
(driver 617.14), Vulkan, Windows 11 Pro 25H2 (build 26200), MSVC 19.51,
SDL3 3.4.22. Rakit UI at commit d9f67fa (before the speed work), RmlUi 6.3,
CEF 156.0.34 (Chromium 156.0.8078.129, minimal distribution), Dear ImGui
1.93.1. 3 runs, 1,000 frames for each phase. 2026-12-08. A remote desktop
program ran during the runs.

In these runs, the Rakit UI load time includes the creation of its GPU
renderer (about 3 ms), which the runner now does before the load timer, as
the other runners do. The Windows memory includes the memory of the GPU
driver in the process, so it is larger than on the laptop.

| Screen | Library | Load ms | Memory MB | Peak MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 26.4 | 26.9 | 27.9 | 0.085 / 0.134 | 0.180 / 1.275 | 0.077 / 0.147 | 0.83 / 1.07 | 0.85 / 1.70 | 0.84 / 1.20 |
| menu | rmlui | 19.9 | 22.4 | 24.0 | 0.137 / 0.237 | 0.173 / 0.547 | 0.119 / 0.201 | 0.84 / 1.16 | 0.84 / 1.25 | 0.83 / 1.08 |
| menu | cef | 223.2 | 80.9 | 91.6 | 2.444 / 3.217 | 2.579 / 3.149 | 1.867 / 7.561 | 2.64 / 3.41 | 2.77 / 3.40 | 2.29 / 7.99 |
| menu | imgui | 6.4 | 21.9 | 23.2 | 0.074 / 0.149 | 0.075 / 0.132 | 0.075 / 0.175 | 0.83 / 1.13 | 0.81 / 1.08 | 0.81 / 1.19 |
| settings | rakit | 24.7 | 28.0 | 30.0 | 0.202 / 0.275 | 0.629 / 4.434 | 1.310 / 3.432 | 0.82 / 1.10 | 0.86 / 4.80 | 1.54 / 3.64 |
| settings | rmlui | 37.5 | 24.9 | 26.4 | 0.453 / 0.993 | 0.627 / 1.272 | 0.653 / 1.500 | 0.85 / 1.37 | 0.85 / 1.57 | 0.88 / 1.73 |
| settings | cef | 225.1 | 52.7 | 90.1 | 2.812 / 3.198 | 2.994 / 3.809 | 3.255 / 3.562 | 2.99 / 3.39 | 3.17 / 5.90 | 3.56 / 3.89 |
| settings | imgui | 6.0 | 22.0 | 23.3 | 0.113 / 0.191 | 0.113 / 0.222 | 0.117 / 0.496 | 0.79 / 1.15 | 0.81 / 1.68 | 0.81 / 1.38 |
| list | rakit | 2099.3 | 86.2 | 173.8 | 0.093 / 0.249 | 14.231 / 869.326 | 39.154 / 942.024 | 0.72 / 1.87 | 14.45 / 873.19 | 42.49 / 944.75 |
| list | rmlui | 174.3 | 66.8 | 68.9 | 12.452 / 13.504 | 12.256 / 14.387 | 12.998 / 15.466 | 12.61 / 13.69 | 12.43 / 15.85 | 14.94 / 17.65 |
| list | cef | 1282.9 | 113.6 | 121.4 | 3.717 / 4.422 | 3.777 / 1000.082 | 3.089 / 3.685 | 3.89 / 4.60 | 4.95 / 1000.30 | 3.41 / 4.00 |
| list | imgui | 8.7 | 22.1 | 22.8 | 3.003 / 3.382 | 3.007 / 3.402 | 3.005 / 3.391 | 3.11 / 3.52 | 3.11 / 3.51 | 3.11 / 4.10 |
| nested | rakit | 62.6 | 35.4 | 49.0 | 0.093 / 0.186 | 2.888 / 24.605 | 4.947 / 25.993 | 0.82 / 1.28 | 3.04 / 25.18 | 5.28 / 26.37 |
| nested | rmlui | 41.9 | 27.1 | 28.5 | 1.249 / 1.535 | 1.263 / 1.615 | 1.237 / 1.906 | 1.38 / 1.74 | 1.39 / 1.84 | 1.44 / 2.15 |
| nested | cef | 1219.6 | 56.1 | 121.5 | 2.264 / 2.961 | 4.233 / 5.775 | 4.461 / 9.950 | 2.48 / 3.17 | 4.43 / 6.05 | 4.77 / 10.26 |
| nested | imgui | 6.0 | 22.0 | 23.4 | 0.339 / 0.584 | 0.336 / 0.610 | 0.344 / 0.785 | 0.83 / 1.13 | 0.80 / 1.10 | 0.82 / 1.57 |

![Library CPU time per frame on the Windows PC, median, log scale](images/benchmarks-cpu-windows.png)

CEF frames: each update sends a begin frame and waits for its paint, and
the draw copies the paint (1280 x 720 BGRA) into a GPU texture. CEF uses
software compositing, as the CEF sample client does for offscreen paints:
with GPU compositing the paints followed a 60 Hz clock, and some begin
frames gave no paint. The 1000 ms animate p99 of the list is such a paint
that did not come in time.

### Windows PC, after the speed work

The same PC and programs, with Rakit UI at commit e6953c0 (the speed work
of ADR 0014). 3 runs, 1,000 frames for each phase. 2026-12-09. The remote
desktop program ran during the runs.

| Screen | Library | Load ms | Memory MB | Peak MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 18.4 | 24.5 | 25.8 | 0.059 / 0.114 | 0.138 / 0.438 | 0.060 / 0.123 | 0.82 / 1.12 | 0.85 / 1.19 | 0.82 / 1.13 |
| menu | rmlui | 18.0 | 22.4 | 23.9 | 0.114 / 0.241 | 0.144 / 0.487 | 0.101 / 0.193 | 0.83 / 1.15 | 0.82 / 1.10 | 0.81 / 1.15 |
| menu | cef | 232.7 | 111.0 | 120.0 | 2.477 / 3.217 | 2.533 / 2.949 | 1.885 / 7.817 | 2.68 / 3.41 | 2.72 / 3.16 | 2.29 / 8.24 |
| menu | imgui | 6.7 | 22.0 | 23.3 | 0.072 / 0.145 | 0.073 / 0.124 | 0.072 / 0.148 | 0.81 / 1.16 | 0.77 / 1.03 | 0.81 / 1.12 |
| settings | rakit | 20.3 | 25.7 | 27.1 | 0.196 / 0.282 | 0.743 / 1.501 | 0.979 / 1.609 | 0.82 / 1.13 | 0.95 / 1.92 | 1.17 / 1.88 |
| settings | rmlui | 50.4 | 24.9 | 26.2 | 0.426 / 1.050 | 0.646 / 1.319 | 0.657 / 1.555 | 0.84 / 1.42 | 0.85 / 1.59 | 0.87 / 1.80 |
| settings | cef | 230.0 | 55.0 | 118.5 | 2.819 / 3.205 | 2.956 / 3.567 | 3.256 / 3.653 | 3.00 / 3.41 | 3.14 / 5.44 | 3.55 / 3.98 |
| settings | imgui | 6.1 | 21.9 | 23.2 | 0.108 / 0.179 | 0.118 / 0.233 | 0.118 / 0.429 | 0.81 / 1.10 | 0.81 / 1.22 | 0.80 / 1.25 |
| list | rakit | 164.9 | 86.5 | 136.3 | 0.134 / 0.269 | 14.848 / 17.208 | 31.682 / 55.650 | 0.82 / 1.16 | 15.03 / 21.73 | 34.43 / 58.44 |
| list | rmlui | 175.4 | 66.8 | 68.9 | 12.470 / 13.208 | 12.373 / 14.569 | 13.000 / 15.371 | 12.64 / 13.42 | 12.54 / 15.91 | 14.95 / 17.53 |
| list | cef | 1278.7 | 120.9 | 121.4 | 3.669 / 4.264 | 3.056 / 1000.085 | 3.083 / 3.630 | 3.84 / 4.46 | 4.98 / 1000.30 | 3.40 / 3.94 |
| list | imgui | 8.9 | 22.0 | 23.3 | 2.837 / 3.216 | 2.841 / 3.106 | 2.839 / 3.216 | 2.94 / 3.33 | 2.94 / 3.24 | 2.94 / 3.89 |
| nested | rakit | 37.5 | 34.0 | 42.2 | 0.090 / 0.145 | 2.836 / 5.468 | 4.732 / 8.100 | 0.81 / 1.08 | 2.97 / 6.02 | 5.06 / 8.43 |
| nested | rmlui | 40.1 | 27.1 | 28.6 | 1.236 / 1.468 | 1.297 / 1.627 | 1.261 / 1.983 | 1.36 / 1.64 | 1.43 / 1.92 | 1.47 / 2.21 |
| nested | cef | 216.5 | 108.7 | 115.4 | 3.365 / 3.924 | 4.251 / 5.318 | 4.367 / 9.341 | 3.54 / 4.12 | 4.51 / 5.57 | 4.66 / 9.68 |
| nested | imgui | 6.3 | 22.0 | 23.3 | 0.333 / 0.517 | 0.334 / 0.585 | 0.336 / 0.860 | 0.79 / 1.12 | 0.80 / 1.06 | 0.79 / 1.45 |

C API benchmarks on the PC, the median of 3 program runs, before (develop
544f4e8) and after (e6953c0):

| Benchmark | Before ms | After ms | After p99 ms |
| --- | ---: | ---: | ---: |
| `update_changed` | 6.20 | 0.43 | 0.63 |
| `update_unchanged` | 0.0014 | 0.0014 | 0.0015 |
| `parse` (51,349 bytes) | 11.45 | 5.17 | 5.46 |
| `list_load` | 2102 | 134 | |
| `list_change` | 1030 | 45.2 | 46.1 |
| `list_hover` | 1077 | 10.3 | 35.1 |
| `list_read` | 7.17 | 6.74 | 6.95 |

The targets are for the reference machine, the laptop (below). On the PC,
`parse` is 5.2 ms, above the 5 ms of the target.

![Library CPU time per frame on the Windows PC after the speed work, median, log scale](images/benchmarks-cpu-windows-after.png)

### Laptop, before the speed work (quick check)

Intel Core Ultra 5 225U with its integrated GPU (Intel Graphics, Arrow Lake),
Mesa 26.2.7, Vulkan, Manjaro Linux (kernel 7.1.9), 16 GB. Rakit UI at commit
9b0e20c (develop 1cb5d00 with the round-edge fix, before the speed work),
RmlUi 6.3, Chromium 158.0.8127.36 headless with the GPU (ANGLE on Vulkan),
Dear ImGui 1.93.1. 3 runs, 1,000 frames for each phase. 2026-12-08.

The full frame times of the laptop are not stable: the same program gives
an animate frame median of 1.5 ms in one run and 16.5 ms in another, on
Wayland and on X11, although the present mode is immediate. Use the CPU
columns of the laptop, and the frame columns of the Windows PC.

| Screen | Library | Load ms | Memory MB | Peak MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 35.8 | 5.6 | 6.0 | 0.116 / 0.277 | 0.191 / 0.812 | 0.114 / 0.271 | 1.20 / 31.05 | 1.15 / 11.04 | 1.08 / 8.93 |
| menu | rmlui | 28.2 | 4.5 | 4.5 | 0.130 / 0.367 | 0.157 / 0.367 | 0.125 / 0.323 | 0.56 / 16.85 | 0.60 / 12.40 | 0.56 / 10.47 |
| menu | chrome | 65.0 | 24.1 | 24.1 | 0.355 / n/a | 1.020 / n/a | 1.157 / n/a | 17.40 / 17.60 | 0.70 / 17.00 | 17.40 / 17.80 |
| menu | imgui | 9.2 | 1.9 | 2.5 | 0.038 / 0.134 | 0.037 / 0.121 | 0.041 / 0.124 | 0.61 / 16.89 | 0.65 / 12.59 | 0.63 / 10.41 |
| settings | rakit | 37.5 | 6.8 | 8.2 | 0.408 / 0.750 | 0.740 / 3.083 | 1.662 / 4.418 | 0.82 / 16.82 | 0.92 / 11.48 | 2.98 / 9.11 |
| settings | rmlui | 38.3 | 5.8 | 6.0 | 0.502 / 0.936 | 0.519 / 1.008 | 0.558 / 0.978 | 0.88 / 16.90 | 0.90 / 11.61 | 0.99 / 9.48 |
| settings | chrome | 73.8 | 24.2 | 48.1 | 0.418 / n/a | 0.896 / n/a | 0.407 / n/a | 17.40 / 17.70 | 0.60 / 17.40 | 0.20 / 0.90 |
| settings | imgui | 8.2 | 1.9 | 2.5 | 0.055 / 0.161 | 0.101 / 0.207 | 0.050 / 0.167 | 0.42 / 16.75 | 0.58 / 12.74 | 0.53 / 10.35 |
| list | rakit | 2163.1 | 68.1 | 140.9 | 0.080 / 0.187 | 15.892 / 537.834 | 46.201 / 578.464 | 0.91 / 16.63 | 16.61 / 541.24 | 49.37 / 582.07 |
| list | rmlui | 164.4 | 46.1 | 46.5 | 9.340 / 11.546 | 9.283 / 12.580 | 9.858 / 14.133 | 10.01 / 17.67 | 9.97 / 15.48 | 12.44 / 18.13 |
| list | chrome | 262.0 | 56.7 | 76.6 | 0.416 / n/a | 1.167 / n/a | 0.652 / n/a | 17.30 / 17.70 | 0.80 / 17.40 | 0.20 / 2.90 |
| list | imgui | 8.5 | 1.9 | 2.4 | 1.370 / 2.103 | 1.350 / 2.066 | 1.342 / 2.058 | 2.25 / 17.51 | 1.61 / 10.03 | 1.60 / 7.75 |
| nested | rakit | 76.6 | 17.9 | 23.0 | 0.170 / 0.362 | 3.109 / 20.962 | 4.188 / 27.503 | 0.99 / 16.83 | 3.63 / 22.29 | 4.92 / 28.28 |
| nested | rmlui | 39.3 | 8.6 | 8.7 | 0.946 / 1.601 | 0.956 / 1.507 | 0.983 / 1.640 | 1.40 / 16.96 | 1.35 / 10.43 | 1.49 / 8.58 |
| nested | chrome | 97.3 | 28.0 | 43.2 | 0.397 / n/a | 1.182 / n/a | 0.682 / n/a | 17.40 / 17.70 | 0.90 / 17.40 | 0.30 / 3.00 |
| nested | imgui | 7.4 | 2.0 | 2.6 | 0.179 / 0.358 | 0.173 / 0.333 | 0.173 / 0.331 | 0.63 / 16.74 | 0.63 / 12.22 | 0.62 / 10.19 |

C API benchmarks on the same laptop (release build, no GPU):

| Benchmark | Median ms | p99 ms | Allocations | Target |
| --- | ---: | ---: | ---: | --- |
| `update_changed` | 6.04 | 7.93 | 598 in each update | less than 0.5 ms: not met |
| `update_unchanged` | 0.002 | 0.002 | 0 in 2,000 updates | close to 0 ms, no allocation: met |
| `parse` (51,349 bytes) | 14.4 | 14.5 | 783 in each load | less than 5 ms: not met |
| `list_load` | 1198 | | 16,796 in each load | |
| `list_change` | 555 | 593 | 8,171 in each update | |
| `list_hover` | 533 | 568 | 8,047 in each update | |
| `list_read` | 11.7 | 13.4 | 0 | |

### Laptop, after the speed work

The same laptop and programs, with Rakit UI at commit e6953c0 (the speed
work of ADR 0014). 3 runs, 1,000 frames for each phase. 2026-12-09.

| Screen | Library | Load ms | Memory MB | Peak MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 35.2 | 5.7 | 6.0 | 0.145 / 0.357 | 0.201 / 0.586 | 0.120 / 0.286 | 1.18 / 17.08 | 1.12 / 11.23 | 1.08 / 9.06 |
| menu | rmlui | 26.5 | 4.6 | 4.6 | 0.143 / 0.418 | 0.173 / 0.408 | 0.129 / 0.317 | 0.57 / 16.92 | 0.62 / 12.42 | 0.56 / 10.19 |
| menu | chrome | 74.5 | 22.1 | 22.1 | 0.557 / n/a | 1.141 / n/a | 1.363 / n/a | 17.50 / 17.80 | 0.70 / 17.10 | 17.60 / 17.90 |
| menu | imgui | 7.6 | 1.9 | 2.6 | 0.059 / 0.157 | 0.063 / 0.162 | 0.053 / 0.130 | 0.62 / 17.22 | 0.67 / 12.70 | 0.65 / 10.30 |
| settings | rakit | 36.5 | 6.6 | 7.5 | 0.416 / 0.891 | 0.741 / 1.538 | 1.141 / 1.977 | 0.83 / 16.85 | 0.95 / 11.56 | 1.45 / 9.39 |
| settings | rmlui | 38.0 | 6.0 | 6.2 | 0.520 / 1.268 | 0.748 / 1.609 | 0.561 / 1.004 | 0.91 / 17.12 | 1.35 / 11.47 | 0.97 / 8.98 |
| settings | chrome | 80.3 | 23.5 | 41.1 | 0.547 / n/a | 1.010 / n/a | 0.453 / n/a | 17.50 / 17.80 | 0.70 / 17.50 | 0.20 / 1.00 |
| settings | imgui | 9.1 | 2.0 | 2.7 | 0.088 / 0.218 | 0.075 / 0.182 | 0.071 / 0.188 | 0.56 / 17.65 | 0.60 / 12.76 | 0.57 / 10.58 |
| list | rakit | 253.3 | 67.8 | 109.5 | 0.108 / 0.238 | 15.366 / 21.287 | 32.847 / 56.549 | 0.96 / 17.05 | 15.88 / 24.57 | 35.86 / 60.41 |
| list | rmlui | 169.6 | 46.2 | 46.6 | 9.561 / 14.790 | 9.515 / 15.557 | 10.080 / 18.221 | 10.25 / 17.01 | 10.19 / 16.72 | 12.74 / 21.65 |
| list | chrome | 283.4 | 55.5 | 62.0 | 0.609 / n/a | 1.242 / n/a | 0.807 / n/a | 17.50 / 17.80 | 0.80 / 17.50 | 0.30 / 3.90 |
| list | imgui | 8.4 | 2.0 | 2.4 | 1.377 / 2.160 | 1.338 / 2.091 | 1.337 / 2.110 | 1.88 / 17.14 | 1.57 / 10.12 | 1.61 / 7.78 |
| nested | rakit | 59.2 | 14.8 | 19.7 | 0.191 / 0.448 | 2.962 / 5.184 | 4.067 / 7.065 | 0.98 / 16.92 | 3.50 / 11.60 | 4.96 / 7.99 |
| nested | rmlui | 36.2 | 8.3 | 8.5 | 0.994 / 2.061 | 0.987 / 1.762 | 0.996 / 1.802 | 1.54 / 17.45 | 1.39 / 10.77 | 1.48 / 8.42 |
| nested | chrome | 89.0 | 27.0 | 51.3 | 0.515 / n/a | 1.345 / n/a | 0.702 / n/a | 17.50 / 17.80 | 1.00 / 17.60 | 0.30 / 3.10 |
| nested | imgui | 7.0 | 2.1 | 2.8 | 0.203 / 0.384 | 0.184 / 0.391 | 0.181 / 0.350 | 0.63 / 16.90 | 0.63 / 12.30 | 0.62 / 10.02 |

C API benchmarks, the median of 3 program runs:

| Benchmark | Before ms | After ms | After p99 ms | Allocations after | Target |
| --- | ---: | ---: | ---: | ---: | --- |
| `update_changed` | 6.04 | 0.45 | 0.49 | 100 in each update | less than 0.5 ms: met |
| `update_unchanged` | 0.002 | 0.002 | 0.002 | 0 in 2,000 updates | close to 0 ms, no allocation: met |
| `parse` (51,349 bytes) | 14.4 | 4.9 | 5.3 | 432 in each load | less than 5 ms: met, with a small margin |
| `list_load` | 1198 | 212 | | 927 in each load | |
| `list_change` | 555 | 50 | 52 | 172 in each update | |
| `list_hover` | 533 | 11.3 | 11.7 | 16 in each update | |
| `list_read` | 11.7 | 11.9 | 12.1 | 0 | |

The time of `parse` changes with the heat of the laptop: a run after the
other benchmarks gave 5.4 ms.

## Slow spots

What the results show after the speed work, slowest first, and the next
step for each. ADR 0014 tells what the speed work changed.

1. **Hover and scroll in a large list.** In the 2,000-row list, a hover
   takes 11 ms (C API) and a scroll step 33 ms of CPU time (RmlUi about
   10 ms for both). A hover restyles only the rows whose state changed and
   keeps the boxes, but the update still builds the whole draw list again;
   a scroll restyles and lays out all. Next: patch the draw list after a
   change of only looks, as after a change of only text, and move the boxes
   of a scroll panel without a new layout.
2. **A change in a list.** One changed value in the 2,000-row list takes
   50 ms: the binding expands all copies of the list again (a quarter of
   the time), and the change is not a change of only text for the steps of
   ADR 0014. Next: compare the items of a list and bind only the changed
   copies.
3. **Load time of large documents.** The 2,000-row list loads in 253 ms
   with its first frame on the GPU (RmlUi 170 ms, Chrome 283 ms on the
   laptop), and in 212 ms in the C API benchmark. Next: share the computed
   styles of copies of the same template.
4. **Nested scroll panels.** Scroll and hover in the nested screen take 3 to
   4 ms (RmlUi and Chrome about 1 ms): each scroll step restyles and lays
   out the whole document (slow spot 1).
5. **List bindings read each item at each update.** A list binding that is
   not manual reads all items at each update, also when no document uses it:
   11.9 ms for 2,000 rows of 4 values. Next: compare the items faster, or
   read a list only when a document shows it.
6. **Many data-for elements.** 2,000 elements that each have a data-for of
   50 rows (100,000 copies) loaded in 195 s before the speed work; this case
   is not measured again. The copy count grows faster than linear. Next:
   find the quadratic step in the expansion and the restyle of the copies.

Where Rakit UI is good now: a frame with no change costs almost nothing
(0.002 ms, no allocation); a change of one text in a large screen paints
only that text again (0.45 ms for 1,000 elements); and memory stays below a
browser, except for the 2,000-row list (68 MB steady and 110 MB peak;
Chrome 56 MB and 62 MB).
