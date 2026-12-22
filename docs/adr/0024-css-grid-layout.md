# 24. CSS grid layout

Status: accepted (2026-12-22)

## Context

An inventory, a skill screen and a settings screen are grids. Flex layout can
replace a grid only when the author knows the number of columns and gives each
item a width. Tailwind CSS, Bootstrap, Bulma and Pico all have rules with
`display: grid`. The library gives a warning for them and uses a block, so
the items show one below the other. The milestone 1 specification put
grid out of its scope.

The style sheets of the four frameworks in tests/frameworks need columns with
`fr`, `minmax()` and `repeat()`, also with `auto-fill` and `auto-fit`, then
spans, line numbers and gaps. None of them uses named areas or subgrid. The
documentation of Tailwind CSS 4 also has classes for dense placement, for
column flow and for subgrid.

## Decision

1. The library reads `display: grid` and `inline-grid`, and lays them out with
   the rules of CSS Grid 1. The boxes are the same as in Chrome, other than in
   the cases of the last section.

2. Columns and rows: `grid-template-columns`, `grid-template-rows`,
   `grid-auto-columns` and `grid-auto-rows`, and `grid-template` with rows and
   columns. A size is a length, a percentage, `fr`, `auto`, `min-content`,
   `max-content`, `fit-content()` or `minmax()`, also with math functions and
   `var()`. `repeat()` takes a number, `auto-fill` or `auto-fit`.

3. Placement: `grid-row`, `grid-column`, their `-start` and `-end` longhands,
   and `grid-area`, with line numbers, negative line numbers and `span`. Items
   with no place go into the free cells in document order. `grid-auto-flow`
   takes `row`, `column` and `dense`. A game that keeps the place of each item
   in its data can give it with a binding, such as
   `style="grid-column: {{item.x}} / span {{item.width}}"`.

4. Alignment: `justify-items`, `justify-self`, `align-items`, `align-self`,
   `justify-content` and `align-content`, the `place-*` shorthands, auto
   margins and baselines. The old names `grid-gap`, `grid-row-gap` and
   `grid-column-gap` mean `gap`, `row-gap` and `column-gap`.

5. Not part of this change: subgrid, named areas, named lines, the `grid`
   shorthand and masonry layout. Such a declaration has no effect and gives a
   warning, and `@supports` is false for it. Line numbers can give the layout
   of named areas. Fixed or `fr` columns can replace many uses of subgrid.

6. A change of the column or row sizes shows at once. `transition` has no
   effect on them. The debug overlay shows the boxes of the grid and of its
   items, but not the lines or the empty cells.

7. An absolute box in a grid uses the padding box of its positioned parent, as
   it does in a flex container. Its `grid-row` and `grid-column` have no
   effect. Chrome uses the grid lines there.

8. A written line number, span or repeat count can be at most 1000, and a list
   of sizes can have at most 1000 columns or rows with its `repeat()` parts. A
   larger value has no effect and gives a warning. `auto-fill` and `auto-fit`
   stop at 1000 columns or rows in the list. The rows that the placement
   makes for the items have no such limit, so a list of 2,000 rows can be a
   grid.

9. The layout does not allocate memory while it runs, as for the other
   layouts. An element that is not a grid does no grid work.

## Consequences

- The library has a second algorithm for sizes in two directions. It gets the
  same tests as flex layout: pages with the boxes of Chrome, and unit tests.
- `@supports (display: grid)` becomes true. A page with a fallback for no grid
  then shows its grid.
- A page that has `display: grid` today shows as a block. It shows as a grid
  after this change, so this is a new minor version
  ([ADR 0013](0013-semantic-versioning.md)).
- An item that spans columns with `auto` sizes can need more than one
  measurement. The benchmarks get an inventory screen with a grid of 1,000
  elements, next to the one with flex layout.
- A change of a text in a grid item lays out the whole document, as in a flex
  item ([ADR 0014](0014-incremental-updates.md)).
- Transitions of the column and row sizes, and grid lines in the debug overlay,
  can come later with no change to existing pages.

## Differences from Chrome

- The computed value of the column and row sizes is as the author wrote it,
  with lengths in px. Chrome gives the used sizes.
- An item can use free cells next to an item with many rows, as the
  specification says. In some grids, Chrome leaves these cells empty and
  starts a new row.
- `align-content` with `space-around` or `space-evenly` in a grid whose height
  comes from its `aspect-ratio`: the rows have the full space around them.
  Chrome uses less.
- The width of an item from its `aspect-ratio` and the height of its row can be
  different when the item has content that is larger, or is in a second grid
  or flex container with a ratio.
- `justify-self` has no effect on blocks out of a grid and on absolute boxes.
- A grid with `auto-fill` or `auto-fit` in its rows and with
  `grid-auto-flow: column`, whose width comes from its content and whose height
  comes from the grid around it: the width can be the one of another number of
  columns. A `height`, or `top` and `bottom` on an absolute box, gives the same
  width as in Chrome.
- An `auto-fit` column of `minmax(min-content, 50px)` with no item takes no
  space. Chrome keeps some space for it.
