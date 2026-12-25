# 32. The web demo on phones, with a gamepad, and without WebGL 2

Status: accepted (2026-12-25)

## Context

The web demo ([ADR 0030](0030-web-demo.md)) was made for a computer with a mouse
and a keyboard. Visitors also open a link on a phone. There, the page has no space
for two editors next to a drawing, and the library has no touch input.

A browser can also take the WebGL context away: after a restart of the graphics
driver, or on a phone when the page is in the background. All textures are then
gone. And about 3 of 100 visitors have a browser with no WebGL 2, most of them an
old one.

## Decision

1. In a narrow window, the drawing is on top, and tabs below it show one part at
   a time: the HTML, the CSS or the game data.

2. The page changes a finger into the pointer and the wheel, and the library does
   not change. A tap is a click. A drag down or up scrolls, and a drag to the side
   moves a slider. The press waits until the page knows which one it is, so a
   scroll that starts on a slider does not change its value. When the UI cannot
   scroll, the page scrolls.

3. When a tap gives the focus to a text input in the drawing, a hidden input of
   the page gets the focus of the browser. A phone shows its keyboard only for
   such an input.

4. The gamepad does the same as in the menu sample: the d-pad and the left stick
   move the focus, the lower button accepts, and the right button goes back. The
   page uses only gamepads with the "standard" layout, because the numbers of the
   buttons have no meaning in another one.

5. After a lost context, the page makes the renderer and the context of the
   library again. The library makes each texture one time and does not know that
   it is gone. The values of the game are in the host, so the same screen shows
   again. The alternative was a copy of each texture in the memory of the page,
   for something that occurs rarely.

6. The host destroys the old objects while the context is away. The OpenGL calls
   then do nothing. After the return of the context, each of them would be an
   error, because the objects are from before.

7. Without WebGL 2, the page shows the reason, a video of the demo and the link to
   "Getting started". There is no second renderer. A small script of its own, in
   old JavaScript, does this, because an old browser cannot read the modules of
   the page. The video is H.264, which old browsers can play, and it loads only in
   this case. So it does not count for the download limit.

8. The menu sample gets a layout for a window up to 600 px wide. The page shows
   the files of the sample, so the sample stays the only source.

## Consequences

- After a lost context, a scrolled list is at its top again, and nothing has the
  focus.
- A finger that stops does not continue to scroll, as it does in a browser.
- The video is a file in the repository. `npm run film` makes it again after a
  change of the page that a visitor can see.
- The tests use the touch input of Chromium and a gamepad that the test makes.
  They lose the WebGL context with `WEBGL_lose_context`. A real phone and a real
  gamepad need a test by hand.
