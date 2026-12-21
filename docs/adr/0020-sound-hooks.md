# 20. Sound hooks

Status: accepted (2026-12-20)

## Context

Game menus play a short sound when the player moves the focus, points at a
button, presses it, goes back or changes a slider. Before this decision, the
game got `data-on-click`, `data-on-back`, `data-on-input` and
`data-on-change` calls and focus listeners, but no hover event, and the
author could not tell in the HTML or CSS which sound goes with which
element. The game had to keep that list in its own code.

Rakit UI has no audio code, and it must not depend on an audio library: a
game can use any audio library. So the library only tells the game which
sound to play and when. The game plays it.

## Decision

1. The author names the sounds with six CSS properties, one for each event:
   `-rk-sound-hover`, `-rk-sound-focus`, `-rk-sound-press`,
   `-rk-sound-click`, `-rk-sound-back` and `-rk-sound-input`. The value is
   a quoted name, for example `"ui_move"`, or `none` (the initial value).
   A name is not empty and has no backslash: CSS escapes give a warning,
   so the name in the callback is always the text in the file. The
   properties do not inherit. `var()` works in them, so a theme can
   change all sounds. A browser ignores them, so the screens stay the same
   in Chrome.

   A property for each event, and not one `-rk-sound` property in state
   rules such as `button:focus`, because two states can apply at the same
   time and then only one value wins. An HTML attribute is easier to see,
   but a theme cannot change it.

2. The events:

   | Event | When |
   | --- | --- |
   | hover | The pointer goes onto the element (`rkui_pointer_move`). |
   | focus | `rkui_navigate` moves the focus to the element. |
   | press | The primary pointer button or the accept button starts `:active` on the element. |
   | click | The element gets a click (the same click as `data-on-click`). |
   | back | The back button goes to the element (the same element as `data-on-back`). |
   | input | The player changes the value of a form control (the same event as `data-on-input`). |

   These can come in a later change: the end of a change, an element that
   is shown (a panel opens), scroll steps, the end of a transition or an
   animation, and a press on a disabled control.

3. The host gives one sound callback in `rkui_context_desc.sounds`. The
   library calls it with an `rkui_sound` struct: the event, the sound name,
   the document and the element. The struct starts with `struct_size`, so
   that it can get more fields later. It has no position: for a pan, the
   game reads the box of the element with `rkui_element_get_layout`. The
   name is a string and not an id, because these events come at the speed
   of the player. A game that needs an id keeps a small table from name to
   id.

4. The library calls the callback during the input call that causes the
   event, before the listeners and the `data-on-EVENT` function of the
   same event. During the callback, the context can only read: functions
   that change it return `RKUI_ERROR_BUSY`. So a click that closes a screen
   still plays its sound, and the callback cannot unload the document
   while the library uses it. One event can come in `rkui_update`: a range
   that the player drags changes when the update moves it under the held
   pointer, and its input sound plays there, with its input event.

   The name comes from the computed styles of the last `rkui_update`, that
   is from the state before the event. So the author writes
   `.button { -rk-sound-press: "ui_press" }`, and not a rule with
   `:active`. Queueing the sounds until the next update with the new styles
   was the other choice. It makes each sound one frame late, and the
   element can be gone then.

5. Each event gives one sound or none: the sound of the nearest element,
   from the target of the event up to the root, that has a sound for the
   event. `none` is the initial value, so it gives an element no sound
   of its own and the sound of a parent still plays. A value that
   silences a part of a screen can come in a later change. For hover,
   only the elements that got `:hover` with this move count, so a move
   from a button onto a span in the same button gives no sound. An
   element that a scroll, a binding or a reload moves under a pointer
   that did not move gets `:hover` with no sound, so the update plays no
   sound and a scroll does not play a sound for each row. A focus move
   by the pointer (a press on a button) gives only the press sound.
   `rkui_set_focus` from the game gives no sound, because the game knows
   when it calls it. A press in a disabled control gives no sound,
   because it does not click either. When a label click also clicks its
   form control, only one click sound plays: the sound of the label
   itself, else the sound of the control and its parents, so the label
   and the control sound the same. With no focus and no body, back goes
   to each top-level element in turn until one has a listener or a
   function for it; the sound is the one of the first of these elements
   that has one.

   The library does not limit how often sounds come. Fast focus moves give
   one sound for each move. The audio library limits the instances of a
   sound (for example `max_instances` in Rakit Audio).

6. Memory: the cascade copies each different sound name once into a table
   of its computed styles. A computed style keeps a 16-bit index into that
   table for each event, so a style grows by 12 bytes only. The table holds
   at most 64 KiB of text; a name past that limit gives a warning and no
   sound. An event allocates no memory: the callback gets a
   view of the text in the table.

7. No `data-on-focus` or `data-on-hover` attribute comes with this change.
   Game logic can use focus listeners (`rkui_element_add_listener`). A
   hover event for game logic can be a later change.

## Consequences

- A game connects the UI to its audio library in a few lines: the callback
  looks up the name and plays the sound. The samples show it twice: the
  menu sample of this repository plays the sounds with SDL3 audio only, and
  the sound test room of
  [Rakit Audio](https://github.com/rakithq/rakit-audio) plays them as Rakit
  Audio events. Rakit UI itself does not link any audio code.
- The sound properties of a state rule (for example `:focus`) do not work
  for the event of that state, because the name comes from the styles
  before the event. The reference of the properties tells this.
- The new field of `rkui_context_desc` and the new properties are a new
  feature: a new minor version (ADR 0013).
