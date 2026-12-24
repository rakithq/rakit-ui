# 27. Press and release events

Status: accepted (2026-12-23)

## Context

`data-on-click` calls a function when the player releases the button, as in a
browser. In a fast game this feels late: a player often holds a mouse button
for about a tenth of a second. A card that the player plays, or a fire button,
must act when the button goes down. An action that goes on while the button is
down, such as a repair, needs the press and the release.

A game could call `rkui_pointer_button` and look for the hovered element
itself, but then the page does not tell which button does what, and the
keyboard and the gamepad need their own code.

A press can also change the page before the button goes up. When a played card
leaves the hand, the next card moves into its place. That card must not get
the click of a press that was not on it.

## Decision

1. Names: `data-on-press` and `data-on-release`, and the listener types
   `RKUI_EVENT_PRESS` and `RKUI_EVENT_RELEASE`. A press comes from the primary
   button of the pointer and from the accept button (Enter, Space or a gamepad
   button), so the names of the web, `pointerdown` and `pointerup`, are not
   correct for it.

2. The function runs during the input call, after the library applied the other
   effects of the call: `:active`, the focus and the value of a slider. So a
   slider gives its input event before the press and its change event before
   the release. Listeners run before the function, and the search for the
   attribute goes from the pressed element up, as for `data-on-click`.

3. One press, one release: the release goes to the element that got the press,
   also when the pointer or the focus is somewhere else, when the control was
   disabled during the press, and when another button or a focus move stopped
   the click. In a browser, `pointerup` goes to the element under the pointer,
   and a page must capture the pointer to get it. A game would forget that,
   and a held action would not stop. The library keeps one press for the
   pointer and one for the accept button, so each gets its own release.

4. The click stays: a release after a press still clicks, as in a browser,
   and comes after the release event. An element can use all three. The
   library finds the clicked element before the release function runs, so a
   function that moves the elements does not send the click to another one.

5. The press changed the page: when the pressed element is gone at the
   release, there is no release event and no click. An item of a `data-for`
   list also counts as gone when its list got more or fewer items during the
   press. Items that `data-if` hides count too. This is the rule that click
   listeners have already. It also holds for a list that changes with no
   press function, because the wrong item would get the click in that case
   too.

6. Disabled controls: a press in a disabled form control gives no press and no
   release, as it gives no press sound ([ADR 0020](0020-sound-hooks.md)).

7. A press on a label does not press its form control. Only the click goes on
   to the control.

8. A press of the accept button on a text input gives no event, because Space
   is text there. A press of the pointer does.

## Consequences

- Two new constants at the end of an enum, and no change of a struct: a new
  minor version ([ADR 0013](0013-semantic-versioning.md)).
- A click on a list item is lost when the list gets more or fewer items while
  the button is down. Before, the item in that place got the click.
- A list that loses one item and gets another one in the same update keeps its
  number of items. The items have no key, so the library cannot see the
  change: the release and the click go to the new item in that place. A key
  for the items can solve this later with no change to existing pages.
- The library sees a change of a data model at the next `rkui_update`. A
  release before it goes to the element that the screen still shows.
- The host must send the release when the window loses the input during a
  press. The library has no clock and does not ask for the state of a button.
- There is no event for a long press or for a repeat. A game can start its own
  timer at the press and stop it at the release.
