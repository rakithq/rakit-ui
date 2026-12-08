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
(p99) and the minimum time in milliseconds, and the allocations.

| Benchmark | What it measures | Target (spec) |
| --- | --- | --- |
| `update_changed` | `rkui_update` and `rkui_render` of a 1,000-element screen in which one bound value changed | less than 0.5 ms |
| `update_unchanged` | The same with no change, and the allocations in it | close to 0 ms, no allocation |
| `parse` | `rkui_document_load` of a 50 KB HTML and CSS screen | less than 5 ms |
| `list_load` | Load and first frame of a data-for list of 2,000 rows (10,000 elements) | (slow spot) |
| `list_change` | An update after one value of the list changed | (slow spot) |
| `list_hover` | An update after the pointer moved to another row | (slow spot) |
| `list_read` | An update with no change, when the list binding is not manual | (slow spot) |

`--filter TEXT` runs only the benchmarks whose name has TEXT. `--repeat N`
makes the load benchmarks take N times more samples.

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
  there and no box shadows, so RmlUi draws a bit less on that screen.
- Dear ImGui has no CSS: its screens copy the look in code, with
  approximately the same boxes and text.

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
(steady state) and its peak. The tables show the steady state minus the
memory before the load.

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
- Chrome memory is the resident memory of all its processes.
- CEF: each update sends one begin frame and waits for its paint, and the
  draw copies the paint into a GPU texture. A 1 px element changes each frame,
  so that each begin frame gives a paint. CEF runs transitions on its own
  clock, and paints with software compositing (see the results).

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

| Screen | Library | Load ms | Memory MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 26.4 | 26.9 | 0.085 / 0.134 | 0.180 / 1.275 | 0.077 / 0.147 | 0.83 / 1.07 | 0.85 / 1.70 | 0.84 / 1.20 |
| menu | rmlui | 19.9 | 22.4 | 0.137 / 0.237 | 0.173 / 0.547 | 0.119 / 0.201 | 0.84 / 1.16 | 0.84 / 1.25 | 0.83 / 1.08 |
| menu | cef | 223.2 | 80.9 | 2.444 / 3.217 | 2.579 / 3.149 | 1.867 / 7.561 | 2.64 / 3.41 | 2.77 / 3.40 | 2.29 / 7.99 |
| menu | imgui | 6.4 | 21.9 | 0.074 / 0.149 | 0.075 / 0.132 | 0.075 / 0.175 | 0.83 / 1.13 | 0.81 / 1.08 | 0.81 / 1.19 |
| settings | rakit | 24.7 | 28.0 | 0.202 / 0.275 | 0.629 / 4.434 | 1.310 / 3.432 | 0.82 / 1.10 | 0.86 / 4.80 | 1.54 / 3.64 |
| settings | rmlui | 37.5 | 24.9 | 0.453 / 0.993 | 0.627 / 1.272 | 0.653 / 1.500 | 0.85 / 1.37 | 0.85 / 1.57 | 0.88 / 1.73 |
| settings | cef | 225.1 | 52.7 | 2.812 / 3.198 | 2.994 / 3.809 | 3.255 / 3.562 | 2.99 / 3.39 | 3.17 / 5.90 | 3.56 / 3.89 |
| settings | imgui | 6.0 | 22.0 | 0.113 / 0.191 | 0.113 / 0.222 | 0.117 / 0.496 | 0.79 / 1.15 | 0.81 / 1.68 | 0.81 / 1.38 |
| list | rakit | 2099.3 | 86.2 | 0.093 / 0.249 | 14.231 / 869.326 | 39.154 / 942.024 | 0.72 / 1.87 | 14.45 / 873.19 | 42.49 / 944.75 |
| list | rmlui | 174.3 | 66.8 | 12.452 / 13.504 | 12.256 / 14.387 | 12.998 / 15.466 | 12.61 / 13.69 | 12.43 / 15.85 | 14.94 / 17.65 |
| list | cef | 1282.9 | 113.6 | 3.717 / 4.422 | 3.777 / 1000.082 | 3.089 / 3.685 | 3.89 / 4.60 | 4.95 / 1000.30 | 3.41 / 4.00 |
| list | imgui | 8.7 | 22.1 | 3.003 / 3.382 | 3.007 / 3.402 | 3.005 / 3.391 | 3.11 / 3.52 | 3.11 / 3.51 | 3.11 / 4.10 |
| nested | rakit | 62.6 | 35.4 | 0.093 / 0.186 | 2.888 / 24.605 | 4.947 / 25.993 | 0.82 / 1.28 | 3.04 / 25.18 | 5.28 / 26.37 |
| nested | rmlui | 41.9 | 27.1 | 1.249 / 1.535 | 1.263 / 1.615 | 1.237 / 1.906 | 1.38 / 1.74 | 1.39 / 1.84 | 1.44 / 2.15 |
| nested | cef | 1219.6 | 56.1 | 2.264 / 2.961 | 4.233 / 5.775 | 4.461 / 9.950 | 2.48 / 3.17 | 4.43 / 6.05 | 4.77 / 10.26 |
| nested | imgui | 6.0 | 22.0 | 0.339 / 0.584 | 0.336 / 0.610 | 0.344 / 0.785 | 0.83 / 1.13 | 0.80 / 1.10 | 0.82 / 1.57 |

![Library CPU time per frame on the Windows PC, median, log scale](images/benchmarks-cpu-windows.png)

CEF frames: each update sends a begin frame and waits for its paint, and
the draw copies the paint (1280 x 720 BGRA) into a GPU texture. CEF uses
software compositing, as the CEF sample client does for offscreen paints:
with GPU compositing the paints followed a 60 Hz clock, and some begin
frames gave no paint. The 1000 ms animate p99 of the list is such a paint
that did not come in time.

### Laptop (quick check)

Intel Core Ultra 5 225U with its integrated GPU (Intel Graphics, Arrow Lake),
Mesa 26.2.7, Vulkan, Manjaro Linux (kernel 7.1.9), 16 GB. Rakit UI at commit
1cb5d00 (develop), RmlUi 6.3, Chromium 158.0.8127.36 headless
with the GPU (ANGLE on Vulkan), Dear ImGui 1.93.1. 3 runs, 1,000 frames for
each phase. 2026-12-08.

| Screen | Library | Load ms | Memory MB | Idle CPU ms | Animate CPU ms | Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| menu | rakit | 39.4 | 6.4 | 0.129 / 0.338 | 0.205 / 1.082 | 0.105 / 0.262 | 1.15 / 16.99 | 1.21 / 11.44 | 1.10 / 9.15 |
| menu | rmlui | 27.1 | 4.7 | 0.151 / 0.375 | 0.201 / 0.421 | 0.119 / 0.294 | 0.62 / 16.92 | 0.66 / 12.52 | 0.61 / 10.28 |
| menu | chrome | 61.6 | 134.7 | 0.461 / n/a | 1.069 / n/a | 1.127 / n/a | 17.40 / 17.80 | 0.70 / 17.00 | 17.40 / 17.80 |
| menu | imgui | 8.2 | 1.9 | 0.039 / 0.152 | 0.058 / 0.150 | 0.039 / 0.118 | 0.64 / 16.96 | 0.67 / 12.58 | 0.64 / 10.14 |
| settings | rakit | 41.7 | 7.5 | 0.426 / 0.798 | 0.734 / 3.145 | 1.658 / 4.024 | 0.93 / 17.74 | 0.95 / 11.83 | 2.96 / 9.03 |
| settings | rmlui | 42.0 | 6.1 | 0.503 / 1.048 | 0.517 / 1.002 | 0.552 / 0.991 | 0.88 / 33.21 | 0.90 / 11.74 | 1.00 / 9.38 |
| settings | chrome | 81.2 | 133.8 | 0.407 / n/a | 0.891 / n/a | 0.419 / n/a | 17.40 / 17.70 | 0.60 / 17.40 | 0.20 / 0.80 |
| settings | imgui | 7.3 | 1.9 | 0.074 / 0.231 | 0.092 / 0.205 | 0.048 / 0.188 | 0.45 / 17.39 | 0.62 / 13.36 | 0.57 / 10.64 |
| list | rakit | 2146.8 | 69.5 | 0.072 / 0.192 | 15.655 / 533.714 | 42.395 / 575.966 | 0.94 / 15.63 | 16.42 / 536.90 | 45.87 / 579.27 |
| list | rmlui | 161.8 | 46.1 | 9.642 / 14.375 | 9.574 / 12.654 | 10.106 / 12.975 | 10.37 / 23.01 | 10.25 / 21.27 | 12.69 / 15.96 |
| list | chrome | 316.9 | 167.5 | 0.480 / n/a | 1.112 / n/a | 0.638 / n/a | 17.40 / 17.70 | 0.70 / 17.40 | 0.20 / 2.70 |
| list | imgui | 8.6 | 1.9 | 1.357 / 2.135 | 1.355 / 2.088 | 1.350 / 2.053 | 1.78 / 31.82 | 1.64 / 9.92 | 1.50 / 7.96 |
| nested | rakit | 80.9 | 18.2 | 0.171 / 0.361 | 3.108 / 20.961 | 4.452 / 26.559 | 1.00 / 17.54 | 3.68 / 22.01 | 5.31 / 27.45 |
| nested | rmlui | 40.4 | 8.7 | 0.968 / 1.749 | 0.973 / 1.580 | 0.991 / 1.417 | 1.44 / 17.03 | 1.36 / 10.17 | 1.45 / 8.45 |
| nested | chrome | 105.9 | 136.5 | 0.397 / n/a | 1.174 / n/a | 0.623 / n/a | 17.40 / 17.70 | 0.90 / 17.40 | 0.30 / 2.50 |
| nested | imgui | 6.8 | 2.0 | 0.182 / 0.349 | 0.248 / 0.354 | 0.169 / 0.336 | 0.63 / 16.96 | 0.66 / 12.66 | 0.62 / 10.12 |

C API benchmarks on the same laptop (release build, no GPU):

| Benchmark | Median ms | p99 ms | Allocations | Target |
| --- | ---: | ---: | ---: | --- |
| `update_changed` | 5.61 | 7.34 | | less than 0.5 ms: not met |
| `update_unchanged` | 0.002 | 0.002 | 0 in 2,000 updates | close to 0 ms, no allocation: met |
| `parse` (51,349 bytes) | 14.4 | 14.8 | | less than 5 ms: not met |
| `list_load` | 1203 | | | |
| `list_change` | 557 | 583 | | |
| `list_hover` | 552 | 577 | | |
| `list_read` | 11.7 | 12.6 | | |

## Slow spots

What the results show, slowest first, and the next step for each:

1. **A change in a large document does all the work again.** A change of
   one bound value, a hover or a scroll rebinds the whole tree, computes all
   styles again, shapes all text again with HarfBuzz, lays out all boxes and
   makes the whole draw list. One change in the 2,000-row list takes 557 ms,
   and the 1,000-element screen takes 5.6 ms. Next: rebind only the changed
   subtrees, compute styles only for elements whose state or classes changed
   (and their children), keep the shaped text of nodes whose text and style
   did not change, and make a frame that only scrolls or animates skip the
   cascade.
2. **Load time of large documents.** The 2,000-row list loads in 2.1 s
   (RmlUi 0.16 s, Chrome 0.32 s), and a 50 KB screen in 14 ms. About a third
   of the time is in memory allocation and copies. Each element tests every
   CSS rule (no rule index by id, class and tag), and the first frame after a
   load computes all styles a second time. Next: index the rules, remove the
   second style pass, and cut the allocations per node.
3. **Nested scroll panels.** Scroll and hover in the nested screen take 3 to
   4.5 ms (RmlUi and Chrome about 1 ms): each scroll step restyles and lays
   out the whole document (slow spot 1).
4. **List bindings read each item at each update.** A list binding that is
   not manual reads all items at each update, also when no document uses it:
   11.7 ms for 2,000 rows of 4 values. Next: compare the items faster, or
   read a list only when a document shows it.
5. **Many data-for elements.** 2,000 elements that each have a data-for of
   50 rows (100,000 copies) load in 195 s; with 3 rows each they load in
   0.45 s. The copy count grows faster than linear. Next: find the quadratic
   step in the expansion and the restyle of the copies.

Where Rakit UI is already good: a frame with no change costs almost nothing
(0.002 ms, no allocation), so an idle screen with a large list costs 0.07 ms
where RmlUi takes 9.6 ms; and memory stays far below a browser.
