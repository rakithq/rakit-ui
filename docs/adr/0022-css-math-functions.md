# 22. CSS math functions

Status: accepted (2026-12-21)

## Context

CSS frameworks calculate with values in almost every rule. Tailwind CSS 4 gives
its spacing as `calc(var(--spacing) * 4)`, and Bootstrap 5 its columns and its
font sizes with `calc()`. Fluid layouts use `min()`, `max()` and `clamp()`. The
library gave a warning for these values and did not use them.

Most of these values are known when the cascade knows the font size, the
viewport and the variables. A percentage is different: `min(100%, 300px)` has no
result before the layout knows the size of the container. The library already
had lengths of px plus a percentage, for transitions, but these cannot hold a
comparison.

## Decision

1. The library reads the math functions of CSS Values 4 that Chrome 158 has:
   `calc()`, `min()`, `max()`, `clamp()`, `round()`, `mod()`, `rem()`, `sin()`,
   `cos()`, `tan()`, `asin()`, `acos()`, `atan()`, `atan2()`, `pow()`, `sqrt()`,
   `hypot()`, `log()`, `exp()`, `abs()`, `sign()` and `progress()`, with the
   constants `e`, `pi`, `infinity`, `-infinity` and `NaN`. They work in each
   property that takes a number, a length, a percentage, an angle or a time, in
   color functions, and with `var()`. `random()`, `sibling-index()`,
   `sibling-count()` and `calc-size()` are not part of this change, and media
   queries do not read math functions.

2. A math function becomes a plain value before the property reads it. The
   cascade computes the functions of a declaration for each element, and gives
   the property a number, a percentage or a dimension in their place. So the
   code of a property does not know about math functions. It gets only a mark
   on the value, because the range rules are different: a written `-10px` is not
   a valid width, but `calc(-10px)` is, and gives 0. A result past the range of
   a property goes to the nearest value in the range, NaN gives 0, and a number
   for an integer goes to the nearest integer.

3. A length with a percentage that is a sum becomes px plus a percentage. Any
   other length with a percentage becomes a length formula: a short list of
   steps in a table of the document, each different formula one time. The
   length has the number of the formula, so it stays small and quick to compare.
   The layout and the paint compute the formula when they know the size. A
   function of only percentages, such as `min(10%, 20%)`, needs no size and
   becomes a percentage. Only `background-position` keeps it, as Chrome does,
   because an image that is larger than its box makes the basis negative, and
   10% is then more than 20%.

4. The table belongs to the document and not to the result of one cascade, so
   that the styles before and after a change, and the transitions between them,
   use the same numbers. When the table grows, the document marks the formulas
   that its styles and its transitions use, and frees the others. The numbers
   of the used formulas do not change.

5. A transition from or to a formula makes one new formula, which has the steps
   of both ends and mixes them by its progress. A frame changes only the
   progress, so it needs no memory. The mix is of the results, as in Chrome:
   half way from `min(100%, 300px)` to `50px` is
   `calc(0.5 * min(100%, 300px) + 25px)`.

   A transition can start again before it ends, for example when a health bar
   gets a new width in each frame. Chrome then puts the old mix in the new one,
   and the formula grows with each start. The library writes the old mix as a
   sum of its formulas, each one time with its weight. When the sum becomes too
   long, two formulas with the same functions become one, with the average of
   their numbers. The library takes the two that change the sum the least,
   which have small weights or almost the same numbers. In a comparison of
   9 movements of 600 to 1000 frames, in a box of 400px, the largest error was
   1.3px, and it has no visible step.

6. The numbers are `double` values. The core has its own sine, logarithm and
   the others, because it does not use `<cmath>`
   ([coding conventions](../coding-conventions.md)): the results are then the
   same on each platform.

7. Limits that keep the work of one value small: at most 32 functions and
   parentheses one inside the other, 64 numbers on the stack of a formula (so 64
   arguments), 1024 steps in a formula, and 65535 different formulas in one
   document. A value past a limit has no effect and gives a warning. A
   transition past a limit changes at once: this needs many formulas with
   different functions in one transition.

## Consequences

- A document without a formula has an empty table and does no extra work.
- The computed value of a length formula is its text, in the form that Chrome
  writes, for example `calc(10px + min(100%, 300px))`. For a part that the
  library made simpler, the text can be shorter than in Chrome.
- The tests compare the library with Chrome 158. These differences stay:
  - The largest length is 16777216px. A larger written length, such as
    `2147483647px`, becomes this length too. In Chrome it is 33554428px. The
    same limit holds for a percentage (`calc(10% * infinity)`), and the numbers
    of a timing function go to 1000000. Those of Chrome are much larger.
  - `sin()`, `cos()` and `tan()` of a number that comes from a percentage, such
    as `sin(10% / 40px)`, use radians, as CSS Values 4, section 10.4, says.
    Chrome uses degrees there.
  - The library accepts a few values with a percentage that Chrome does not, for
    example `progress(10%, 0px, 100px)` and a radial gradient with the radius
    `calc(10% - 50px)`.
  - When one argument of `min()`, `max()` or `clamp()` is NaN, the result is
    NaN, as CSS Values 4, section 10.9, says, and so 0. Chrome ignores the
    argument when another one has a percentage.
  - An infinite factor of a sum with a percentage, such as
    `clamp(0px, (100% - 300px) * infinity, 8px)`, uses the sign of the sum when
    the size is known. Chrome gives the same result for each size.
  - `letter-spacing` takes no percentage, also not in `calc()`.
  - A quotient such as `1em / 7` can have another last digit than in Chrome.
    Then `round()`, `mod()` and `rem()` with such a step can give the next
    multiple: `round(down, 1em, 1em / 7)` is 20px in Chrome with a font size of
    20px, and 17.14px here.
- Each style has a pointer to the formulas, which is 8 more bytes for each
  element, also in a document with no math function. The other way, the table
  as an argument of each function that reads a length, changes many functions
  for a small gain.
- The library now reads each decimal number of a style sheet as the nearest
  double. Before, `0.75` was a little too large, and
  `round(up, 0.75rem, 0.25rem)` gave 16px and not 12px.
- `round()`, `mod()` and the others give values that a browser before 2024 does
  not have. An author who checks a screen in a browser needs a current one.
- The new functions are a new feature: a new minor version
  ([ADR 0013](0013-semantic-versioning.md)).
