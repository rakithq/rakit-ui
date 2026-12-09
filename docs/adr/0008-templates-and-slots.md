# 8. Templates and slots

Status: accepted (2026-12-07).

## Context

A UI author wants to define a widget once and use it many times (spec
stories 6 and 7): `<template id="menu-item">` defines it, `<menu-item>`
uses it, and `<slot>` places the content of each use. The library runs no
scripts, so it cannot use custom elements with a shadow root as a browser
does. Bindings, CSS, the DOM API, focus and hot reload work on one element
tree, and they must not get special cases for widgets.

## Decision

1. The HTML parser expands the templates after the parse, so each later
   step sees a tree of plain elements. The custom tag stays in the tree as
   the host element, with its attributes, and the content of its template
   goes in it. Template elements and their content are not in the tree.
2. The expansion is light DOM: page CSS matches the expanded elements as
   any other elements (`menu-item > b`). There are no scoped styles, no
   `:host` and no `::slotted`.
3. Slots follow HTML: a slot with no name takes the children of the use
   with no `slot` attribute, `<slot name="x">` takes the children with
   `slot="x"`, the first slot with a name takes the children, and a child
   whose slot has no slot element does not show. The slot element itself
   is not in the tree, as Chrome draws it with `display: contents`.
4. A slot shows its own children when the use has no content for it. Two
   rules differ from Chrome, so that a use on more lines and a widget made
   of other widgets work as an author expects: white space alone is no
   content, and a slot that a template passes on to another slot is no
   content when it shows nothing (also when an earlier slot of its use
   took the content, so that it shows only its own children).
5. Bindings in a template use the scope of each use: the data-model and
   the data-for item around the custom tag. Templates have no parameters.
   The copies of a template have the source places of the template, so a
   warning or an error points at the template, and the expansion and the
   binding step give each one once, not once for each use.
6. Names: a template id is a custom tag name when it starts with a lower
   case letter, has a hyphen, and has only lower case letters, digits,
   `-`, `.` and `_`, and is not one of the names that HTML keeps for SVG
   and MathML (such as `font-face`). A template can come after its first
   use.
7. Limits, each with a warning: a template that uses itself (also through
   other templates) leaves the inner use plain; templates nest at most 32
   levels deep; the copies of the expansion take at most 256 KiB more than
   the nodes of the file (each node and slot counts 16 bytes, its name or
   text, and 8 bytes and the text of each attribute), because later steps
   (such as the bindings and the layout of text) take long for much more,
   and a slot can copy many children that add no node. The expansion uses a stack of its own, not recursion,
   because the debug stack of Windows with the address sanitizer is 1 MB.
   The check for content of a slot that passes on slots looks into at most
   256 of them, and all checks of one file look at most at 4194304 slots
   and children; after that, a slot counts as content. The children of each
   custom tag of the file are sorted into groups by slot name once, so a
   slot looks only at its own children.
8. A tag with a hyphen and no template is a plain element with a warning,
   as an undefined custom element in a browser. A slot outside a template
   gives a warning and shows its children. An attribute of a slot other
   than `name` gives a warning, because the slot is not in the tree. A
   `link` in a template gives a warning and is not copied, so that a sheet
   does not load once for each use.

## Consequences

- Each use is a full copy, so a document with many uses has more nodes
  than its file. The limit of the copies stops a template that grows too
  fast; a page that needs more copies must write some of its content out.
- A browser shows a custom tag as a plain inline element and does not use
  the template. The browser fixtures expand templates with a small script
  in `scripts/record-browser-boxes.sh` before the measure, with the same
  rules, so that the layout tests still compare with Chrome.
- A widget cannot pass values (such as `disabled`) to its inner elements.
  A host attribute such as `data-on-click` works, because events go up from
  the inner element to the host.
