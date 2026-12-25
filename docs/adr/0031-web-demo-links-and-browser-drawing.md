# 31. Links and the browser drawing in the web demo

Status: accepted (2026-12-24)

## Context

A visitor of the web demo ([ADR 0030](0030-web-demo.md)) changes HTML and CSS and
wants to show the result to another person. The page has no server that could
store a text. The visitor also wants to see that Rakit UI draws the same as a
browser.

Both features open a text that can come from a stranger. In the drawing of Rakit
UI, this text cannot reach anything: the library has no scripts and no network.
In the browser, HTML can run scripts, load files and open connections.

## Decision

1. A link keeps the example name, the HTML and the CSS in the part after `#`. A
   browser does not send this part to a server.

2. The format is `#1.` and base64url data: the UTF-8 JSON
   `{ example, html, css }`, compressed with zlib by the browser itself
   (`CompressionStream`). The number is the format. A page with a new format
   takes the next number and continues to read the old one, so that old links
   open.

3. The data is zlib and not raw deflate, which would be 6 bytes smaller. zlib
   has a checksum. Without it, a link with one wrong character could open with a
   wrong text and no message.

4. The unpacked data has a limit of 200 KB, for a new link too. A small link can
   unpack to a text that is 1,000 times larger. So the page unpacks in small
   pieces and stops at the limit.

5. "Compare with my browser" draws the page in an iframe with an empty `sandbox`:
   no scripts, no forms, and no access to the page of the demo. With
   `allow-same-origin`, the page could change the styles in place and keep the
   scroll position. But then one mistake in the filter below would give a
   stranger more than a picture.

6. The document of the iframe has a Content-Security-Policy that permits only
   inline styles and `data:` images and fonts. The page puts the fonts and the
   images of the examples into the document as data URLs.

7. The policy stops each request, but not each connection. Chrome connects to the
   server of an inner frame or of a clicked link before it asks the policy, and
   `rel="preconnect"` has no rule in it. A connection shows the IP address of the
   visitor to that server. So the page removes these elements and each `href`
   before it draws. It also removes the elements that can make the browser read
   the text again in another way, such as `<svg>` and `<noscript>`. Rakit UI
   draws none of them.

8. Only the visual styles have the switch. A browser shows `{{score}}` and
   templates of the other examples as text or not at all, which is no comparison.
   The example is the styles sample without its one tile with a game-only
   property. The build removes this tile, so the sample stays the only source.

## Consequences

- A long text gives a long link, and some chat programs cut it. The visitor then
  gets a message that the link is not complete.
- A new version of the library can draw an old link in another way, because the
  page always has the newest release.
- Each change makes a new iframe. So the browser drawing goes back to the top
  when it was scrolled, and its animations start again. They do not run in step
  with the animations of Rakit UI.
- A CSS rule for `[href]` has an effect only in the drawing of Rakit UI, because
  the browser drawing has no `href`.
- A new way to open a connection in a browser would need a change of the filter.
  A test opens a hostile page next to a server that must get no connection. It
  also checks that the removed elements are not in the document, because
  Chromium does not always open the connection of a `preconnect`.
