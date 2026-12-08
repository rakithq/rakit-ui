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

### Laptop (quick check)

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

## Slow spots

What the results show, slowest first, and the next step for each:

1. **A change in a large document does all the work again.** A change of
   one bound value, a hover or a scroll rebinds the whole tree, computes all
   styles again, shapes all text again with HarfBuzz, lays out all boxes and
   makes the whole draw list. One change in the 2,000-row list takes 555 ms,
   and the 1,000-element screen takes 6.0 ms. Next: rebind only the changed
   subtrees, compute styles only for elements whose state or classes changed
   (and their children), keep the shaped text of nodes whose text and style
   did not change, and make a frame that only scrolls or animates skip the
   cascade.
2. **Load time of large documents.** The 2,000-row list loads in 2.2 s
   (RmlUi 0.16 s, Chrome 0.26 s), and a 50 KB screen in 14 ms. About a third
   of the time is in memory allocation and copies. Each element tests every
   CSS rule (no rule index by id, class and tag), and the first frame after a
   load computes all styles a second time. Next: index the rules, remove the
   second style pass, and cut the allocations per node.
3. **Nested scroll panels.** Scroll and hover in the nested screen take 3.1
   to 4.2 ms (RmlUi and Chrome about 1 ms): each scroll step restyles and lays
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
(0.002 ms, no allocation), so an idle screen with a large list costs 0.08 ms
where RmlUi takes 9.3 ms; and memory stays below a browser, except for the
2,000-row list (68 MB steady and 141 MB peak; Chrome 57 MB and 77 MB).
