# 11. Hot reload through the host

Status: accepted (2026-12-08).

## Context

A UI author wants the game to show a saved HTML or CSS file at once, with
the same bound values and focus, and wants the old screen to stay when the
new file has an error (spec stories 42 to 44). The library reads files only
through the host file interface, which is frozen (c-api-rules.md, rule
4.4), and the core does not call the operating system (rule 7). So the core
cannot watch files itself, and a change callback cannot go into
`rkui_file_interface`.

## Decision

1. The host tells the context about a changed file with
   `rkui_file_changed(context, path, length)`. The library compares the
   path, byte for byte, with the HTML path of each document and with the
   paths of its linked style sheets, and loads each document that uses the
   file again during the call. The result is the result of the first
   document that could not load again. A path that no document uses does
   nothing. Images and fonts do not load again (a later ticket).
2. A changed style sheet loads all style sheets and fonts of the document
   again and computes the styles. The tree, the element handles, the
   listeners and the changes from code stay. The new styles are a normal
   style change, so properties with a transition animate to the new values.
3. A changed HTML file makes a new document in the same slot, so the
   document handle stays. The models and functions are in the context, so
   the bindings show the same values. The focus goes to the element with
   the id of the focused element, else to the element at the same place in
   the tree (the same number among the elements of each parent, and the
   same tag name), else to the first element in focus order. With no focus
   before, no element gets it. The choice that can get the focus is known
   only after the first layout, so the next update checks it. Scroll
   positions of panels follow the same rule. The update finds the hover
   again at the pointer. A held press and a held accept stop.
4. Element handles of the old tree give `RKUI_ERROR_INVALID_HANDLE`.
   Listeners and changes from code go with the old tree. A document slot
   has an element generation of its own: it changes at an unload and at an
   HTML reload, and the element check values come from it. When it comes
   round to its first check value, the slot is not used again after the
   unload of its document. A document that gets more than 65535 HTML
   reloads can give an old handle the check value of a new tree.
5. A file with an error, a file that the host cannot give or no memory
   keeps the old document, with its tree and styles. The diagnostic callback
   gets each error with its file, line and column, as at a load.
6. The desktop helpers give a watch (`rkui_desktop_watch`). Its file
   interface reads files as the default one does and records the time of
   change and the size of each file before it reads it. A poll in each
   frame finds the recorded files with a new state that stays the same for
   100 ms, because an editor can write a file in more than one step, and
   calls `rkui_file_changed` for each one. The poll uses no operating system
   notices, so it works the same on each desktop system and when an editor
   saves with a rename.

## Consequences

- A host with its own package system or file watch calls
  `rkui_file_changed` itself; the desktop watch is optional.
- A host that keeps element handles or listeners finds its elements again
  after an HTML reload, for example when a handle gives
  `RKUI_ERROR_INVALID_HANDLE`. The text sample does this.
- A watch costs one file state read for each recorded file in each poll.
- A first load that fails leaves no document to reload. The host loads the
  file again after the next change; the text sample does this.
