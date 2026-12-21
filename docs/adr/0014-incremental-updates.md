# 14. Incremental updates

Status: accepted (2026-12-08).

## Context

The milestone 1 targets are an update of less than 0.5 ms when one value
of a 1,000-element screen changes, no allocation in an update with no
change, and a load of a 50 KB screen in less than 5 ms. The benchmarks
(docs/benchmarks.md) showed that each change did all the work again:
it bound the whole tree again, computed all styles, shaped all text with
HarfBuzz, laid out all boxes and made the whole draw list. One change in
the 1,000-element screen took 5.6 ms, and one change in a list of 2,000
rows took 557 ms. Each element also tested each CSS rule.

## Decision

1. A change restyles only what it can change:
   - a change of a state (hover, focus, active, checked, a text input with
     no text) restyles that element and its descendants, and only when a
     selector tests that state;
   - when a selector tests the state for an element after it, such as
     `input:checked + label`, the change also restyles the later siblings of
     the element and their descendants;
   - a change of a class or an attribute restyles all for now; a restyle of
     only that element and its descendants is the next step when a
     benchmark shows the need;
   - a change of only the text of text nodes restyles nothing, but when a
     style sheet has `:empty` and an element gets its first text or loses
     its last one, it restyles all;
   - a change of the style sheets or the viewport restyles all, and a
     change of the language restyles all when it changes attributes (no
     selector can test the language, so a change of only text restyles
     nothing).
2. Each text node keeps its shaped glyphs. It is shaped again only when
   its text or its font style changed. A cache of shaped runs keeps the
   glyphs of the last two generations of runs.
3. A change of only paint properties (colors, background, opacity,
   transform, shadows) keeps the boxes and skips the layout. A text change
   in a block container of plain inline content lays out only the lines of
   that container, when the size and the baselines of the container stay
   the same. All other changes lay out the whole document.
   After such a text change, and when nothing else changed (no input, no
   scroll, no style change, no running transition), the draw list keeps
   its other commands: only the commands of the runs of those containers
   are painted again and put in the place of their old commands. When the
   new commands could share a command with the commands next to them, or
   the atlas is full, the draw list is built again.
4. The CSS rules are indexed by the id, the class and the tag of their last
   compound. An element tests only the rules of its own id, classes and tag,
   and the rules with no such key. A filter of the keys of the ancestors
   skips a selector whose ancestor parts no ancestor can match. The places
   of the elements among their siblings, for `:nth-child()`, are counted
   once for each cascade, and only when a style sheet needs them.
5. Each step must show its gain in the C API benchmarks, and CI compares
   the benchmarks of each pull request with its base on the same runner.
   A pull request that makes a benchmark more than 10% slower, or that adds
   an allocation to an update with no change, fails.

Each incremental step must give the same result as a full update: the
same styles, boxes and draw list as a document loaded with the new values.
When a step cannot prove this (for example, a text change that changes the
height of its container), it falls back to the full step.

## Consequences

- An incremental step is a second path to the same result, and a bug in it
  shows only after some changes. Each step has tests that compare the
  result of a change with the result of a fresh load.
- The document keeps more state between updates: the styled tree of the
  last cascade, the shaped runs, and the layout input of each container.
  The context keeps the part of the draw list of each run.
  This costs memory in proportion to the document.
- Each change from outside the documents (input, scroll, the viewport, the
  debug overlay) must mark the draw list for a full build. A new kind of
  change that forgets it gives an old draw list.
- A new CSS feature must tell which changes it depends on: a selector with
  a new state must mark that state as tested, and a new property must be
  marked as a paint property or a layout property.
- The full steps stay. They are the reference for the tests and the
  fallback for the changes that the incremental steps do not cover.
