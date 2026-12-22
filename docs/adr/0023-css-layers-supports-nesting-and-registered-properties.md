# 23. CSS layers, @supports, nested rules and @property

Status: accepted (2026-12-22)

## Context

Tailwind CSS 4 puts all of its rules in `@layer` blocks. It also writes
`@media` and `@supports` inside style rules, and gives its variables a start
value with `@property`. The library skipped each of these with a warning, so a
page with Tailwind had almost no style. Other current style sheets use the same
features.

A layer changes the order of the cascade: a rule in a later layer wins over a
rule in an earlier one, also with a lower specificity, and a rule in no layer
wins over all layers. For `!important` the order is the reverse. The cascade
had one 64-bit number for the order of a declaration, and it has no free bits
for a layer.

## Decision

1. The library reads `@layer` blocks and statements, with names such as `a.b`,
   nested layers and layers with no name. The layers belong to the document:
   two style sheets that use the same name use the same layer. The order is the
   order of the first use. As in Chrome, a use in an `@media` rule that does
   not match, or in an `@supports` rule that is false, does not count. The size
   of the viewport can thus change the order, so the cascade finds it, and not
   the parser.

2. Each rule keeps the number of its layer, and the cascade compares the layers
   before the specificity. The order of a declaration is now three numbers: the
   level (`!important`, style attribute, origin, layer), the specificity, and
   the place in the style sheets.

3. `@supports` gives the real answer of the library, and not the answer of a
   browser. The parser reads the declaration with the same code as in a style
   rule: it is supported when the library uses it with no warning. So
   `(display: grid)` is false until the library has grid, and a page gets the
   fallback that its author wrote. `selector()` works in the same way. The
   answer does not change after the load, so the parser drops the block of a
   false condition. It gives no warning for that, because the author expects
   it. A condition with a mistake is false and gives a warning.

4. A nested rule keeps `&` as a reference to the selector list of the rule
   around it. The library makes no copy of the lists, so ten nested lists of
   ten selectors do not become a very long one. `&` matches as `:is()` with
   that list, and has its specificity, as the CSS rules say. `&` in no style
   rule is the root element. Declarations after a nested rule stay after it in
   the cascade.

5. `@property` gives a custom property its start value (`initial-value`) and
   says if it inherits (`inherits`). The library does not check the value of
   the property against `syntax`, and does not compute it: a variable stays a
   list of tokens. A property that does not inherit is at the end of the
   variable list of its element, and the children use only the start of the
   list. So the children still share the list of their parent, with no copy.

6. Limits that keep the work of a small file small: at most 16 blocks one
   inside the other (`@media`, `@supports`, `@layer` and nested rules
   together), and for one selector, with each `&` replaced by its list, at most
   10000 simple selectors and 32 levels of lists. A rule past a limit has no
   effect and gives a warning. For each element, the matcher keeps the results
   of the lists that have lists in them. Without them, the time to match `&` in
   many levels of rules is exponential. Rules with the same selector list, such
   as the parts of a style rule around its nested rules, share one entry in the
   rule index.

## Consequences

- A document with no layers does no extra work, and a document with no
  `@property` rule has an empty table.
- The tests compare the library with Chrome 159. These differences stay:
  - `@supports` answers for the library, as in decision 3.
  - A declaration whose value does not match the `syntax` of its property
    still applies. In Chrome the property then has its start value or the
    value of the parent.
  - A registered property has the text of its value, for example `1em`. In
    Chrome a property with the syntax `<length>` has a value in px, and its
    children inherit this value. Only a start value of `0` becomes `0px`,
    because minified style sheets have it.
  - An `@property` rule with a syntax that is not valid, or with a start value
    that does not match its syntax, still applies.
  - The layer of an `@font-face` rule has no effect.
  - When each selector of a rule has a pseudo-element, the rules nested in it
    have no effect. In Chrome a nested `:not(&)` or `:is(&, a)` still matches
    other elements.
- `@import` with a layer, `revert-layer`, and the transition of a registered
  property are not part of this change.
- The new rules are a new feature: a new minor version
  ([ADR 0013](0013-semantic-versioning.md)).
