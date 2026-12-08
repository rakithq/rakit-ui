# 12. Debug overlay and memory report

Status: accepted (2026-12-08).

## Context

A UI author wants to see element boxes, margins, padding and focus on the
running screen (spec story 45). An engine developer wants to see where the
memory of a context goes, per memory tag (spec story 49). Both are tools
for development. A shipped game does not need them, but they must not cost
a game that does not use them: no allocation in a frame with no changes,
no global state, and no change to the draw list format that hosts already
read.

## Decision

1. The two calls go in a new public header, `include/rakit_ui_debug.h`, in
   the same library as `rakit_ui.h`. It includes `rakit_ui.h` and uses
   `RKUI_API`. Game code that reads the main header does not see the debug
   calls. Rule 1.1 of docs/c-api-rules.md allows a library to add a header
   for an optional part. The other choice was to add the calls at the end
   of `rakit_ui.h`; it needs no rule change, but it puts tools for
   development in the header that each game reads.
2. `rkui_get_memory_stats(context, tag, &stats)` gives the values of one
   memory tag: `current_bytes`, the bytes that the context got from the
   host allocator with the tag and did not give back, and `peak_bytes`, the
   largest value of `current_bytes` since `rkui_context_create`. One call
   per tag keeps the struct small: a new tag later needs no struct change.
   One call for all tags would need arrays of a fixed size in the struct,
   and a new struct when the tags are more than that size.
   A tag that is not an `RKUI_MEMORY_TAG_` value gives
   `RKUI_ERROR_INVALID_ARGUMENT`. There is no call to reset the peak in
   milestone 1.
3. A memory meter sits between the library and the host allocator. The
   context gets the callbacks of the meter in place of the callbacks of the
   host, and the meter sends each call on to the host and counts the size.
   So the meter sees all memory of the context, also the memory of HarfBuzz
   and FreeType, which keep a copy of the callbacks. The meter is in its own
   block from the host allocator, with the tag `RKUI_MEMORY_TAG_CONTEXT`,
   made before the context and released after it. It counts its own block,
   so the values are the same as the values that a host counts in its
   allocator. The meter is always on: it costs two additions for each
   allocation, and a meter that a host turns on later cannot know the peak.
4. `rkui_set_debug_overlay(context, flags)` turns the parts of the debug
   overlay on and off. The parts are bits, so that a host can turn off the
   outlines of a screen with many elements and keep the other parts:
   `RKUI_DEBUG_OVERLAY_OUTLINES` (a thin outline on the border box of each
   element), `RKUI_DEBUG_OVERLAY_TARGET` (the margin, the border, the
   padding and the content of the target element, each in its own
   translucent color, as the element highlight of a browser's developer
   tools), `RKUI_DEBUG_OVERLAY_FOCUS` (an outline around the focused
   element) and `RKUI_DEBUG_OVERLAY_ALL`. 0 turns the overlay off. A bit
   that is not a part gives `RKUI_ERROR_INVALID_ARGUMENT`. A simple on and
   off call cannot turn off only the outlines, which hide the target on a
   screen of 1,000 elements. Colors that the host sets can come later in a
   new call, with no break.
5. Each element gets a thin outline, and only the target gets the four
   regions. Four filled regions on each element stack up on nested boxes
   and make a large screen hard to read. The target alone, as in a
   browser, shows one box at a time and nothing of the layout of the rest.
6. The target is the element under the pointer, else the focused element.
   With a gamepad there is no pointer, so the target follows the focus.
7. The overlay commands go at the end of the normal draw list, after the
   commands of all documents, so the host draws them with no change. They
   are `RKUI_MATERIAL_SOLID` quads: no new material kind and no backend
   change. The order is outlines, then the target, then the focus outline.
   The other choice was a second draw list from a call of its own: it needs
   no hook in the render path, but the host must upload and draw two lists,
   and the SDL3 backend has one upload buffer for each renderer.
8. The overlay takes its boxes from the same layout data as
   `rkui_element_get_layout`. Each box follows the CSS transform of its
   element, as in the browser, but it has no clip and no opacity of the
   element, so a box in a scroll container or under `opacity: 0` still
   shows. A negative margin shows as no margin on that side.
9. A change of the parts marks the context dirty, so the next
   `rkui_update` makes a new draw list. The overlay paints only when the
   draw list is made again, so a frame with no changes still makes no
   allocations. The same parts again change nothing.
10. The colors and sizes of the overlay are in one place in
    `src/core/debug_overlay.cpp`. They are a palette of Rakit, "Ember", not
    the colors of a browser: the warm orange of the Rakit logo outside and
    cool colors inside, so that the four regions stay apart on dark and on
    bright UIs. The maintainer chose it from renders of the styles sample
    with the colors of a browser and two Rakit palettes. Red, green, blue
    and alpha, in hex:
    - margin: F2 6B 1D 73 (orange)
    - border: FF C2 4B 99 (amber)
    - padding: 2E C4 B6 73 (teal)
    - content: 4C 6E F5 66 (indigo)
    - outline: 1 px of FF FF FF 59 (faint white)
    - focus outline: 2 px of FF FF FF FF (white), 2 px out from the border
      box

    White lines have the most contrast on these colors. An orange focus
    line was hard to see on the orange margin, and an amber one on the
    amber border.
11. The styles sample turns the whole overlay on and off with F1, which
    reaches the program on Windows and Linux and is in the same place on all
    keyboards. F12, the key of browser tools, is the default debugger key on
    Windows, and a backtick is in other places on keyboards that are not US.
    `styles --overlay --screenshot ...` saves a frame with the overlay on.

## Consequences

- A host can compare the memory report with its own allocator, and the
  tests do this for each tag.
- The tests check the overlay commands with golden draw lists. A new
  palette changes the golden files; the test writes the new file next to
  the build for a person to check and copy.
- Each allocation of the library makes one more indirect call.
- A library with more than one header must keep each extra header in the
  C11 check (`tests/capi/c_host.c`) and in the ABI check, which reads all
  of `include/`.
