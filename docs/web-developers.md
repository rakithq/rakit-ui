# Rakit UI for web developers

You know HTML and CSS from the web, and you want to make the menus and the
HUD of a game. This page tells what is the same in Rakit UI, what is
different, and what takes the place of JavaScript. You do not need C or C++
for it.

This page is for release 0.5.0 and later. Release 0.4.0 does not have
`data-on-press` and `data-on-release`, and always fades each part of a panel
alone. Release 0.3.0 also does not have animations and the `background`
shorthand, shows the text of `<input type="password">`, and always disables a
button with `disabled="{{locked}}"`. Older releases also do not have grid,
`calc()`, nested rules and many of the selectors on this page.
[CHANGELOG.md](../CHANGELOG.md) tells what is in each release.

## The short version

| On the web | In Rakit UI |
| --- | --- |
| A browser shows the page. | The game shows the page, on top of its own picture. |
| JavaScript has the logic and the data. | The game has them. A `<script>` element is an error. |
| `element.textContent = score` | `{{score}}` in the HTML |
| `onclick`, `addEventListener` | `data-on-click="start_game()"` calls a function of the game. |
| Components of React or Vue | `<template>` and `<slot>`, with no code |
| Links and routes | `data-if="screen == 'settings'"`, or more than one HTML file |
| `fetch` | Nothing. The game loads the data. |
| The mouse and the Tab key | Also the arrow keys and a gamepad, which move the focus up, down, left and right |
| Fonts of the system | Only the TTF and OTF files that you ship |
| Errors in the developer tools | Warnings in the log of the game, with the file, the line and the column |

## Try it

The menu sample is a main menu and a settings screen from one HTML file and
one CSS file. Build it as the [README](../README.md#samples) tells, or ask a
programmer of your team for a build. Then:

1. Start `build/samples/samples/menu`.
2. Open `build/samples/samples/menu.css` in your editor. This is the copy that
   the program reads, not the file in `samples/menu`.
3. Change `--orange: #f97316;` to `--orange: #22c55e;` and save.

The **Play** button changes its color at once. This is hot reload: the values of
the game and the focus stay. When a file has an error, the old screen stays,
and the log shows the error.

You can also open an HTML file in a browser to check the layout and the
colors: the tests of Rakit UI compare its boxes with Chrome. But a browser
does not know the parts of Rakit UI. It shows `{{score}}` as text, shows each
element with `data-if`, and does not fill in templates.

## HTML and CSS that work as on the web

Most of what you use for a layout works: the cascade, variables, nested
rules, `@media`, `@layer`, flexbox, grid, `position: absolute`, scroll panels,
transitions, animations, transforms, gradients and shadows. The
[list of features](../README.md#what-works-today) has the details.

A few rules are different from a browser:

- **HTML is strict.** Each element needs its end tag, also `<li>` and `<p>`.
  `<div/>` is an error. Write `<` in a text as `&lt;`. A page with an error
  does not load.
- **CSS is in files.** Use `<link rel="stylesheet" href="menu.css">`. The
  `style` attribute works too, but a `<style>` element has no effect.
- **Text needs a font file.** There are no system fonts. Give each font with
  `@font-face` and a TTF or OTF file, and give the bold font as its own
  `@font-face` rule with `font-weight: bold`. Text goes from left to right,
  and only Latin text is tested.
- **A password needs a bullet in its font.** `<input type="password">` shows
  one `•` for each character. When the font does not have this character, it
  shows `*`.
- **Images are PNG files.** Set the size in CSS: the attributes `width` and
  `height` have no effect.
- **The page does not scroll.** Give a panel a height and
  `overflow-y: auto`. No scrollbar shows.
- **The size of the screen comes from the game.** `vw`, `vh`, `rem` and
  `@media (max-width: 900px)` work. To make the full UI larger on a larger
  screen, use `rem` for the sizes and set `html { font-size: 2.5vh; }`.

## Show the data of the game

The game gives a *data model* with a name. In an element with
`data-model="game"`, you can use the values of the model:

```html
<div class="hud" data-model="game">
  <p>{{player}}</p>
  <div class="bar"><div class="fill" style="width: {{percent(hp, max_hp)}}"></div></div>
  <p class="hp" data-class-low="hp < 25">HP {{hp}}</p>
  <p data-if="hp == 0">Game over</p>
</div>
```

```css
.bar { width: 200px; height: 12px; background-color: #1e293b; }
.fill { height: 100%; background-color: #22c55e; transition: width 0.2s; }
.hp.low { color: #f97316; }
```

When the game changes `hp`, the screen follows at the next frame. You write
no code for that, and the transition runs too.

| Write | To |
| --- | --- |
| `{{name}}` | Show a value, in a text or in an attribute. The value is text, never HTML. |
| `data-if="hp == 0"` | Keep the element only when the condition is true. |
| `data-for="item in items"` | Repeat the element for each item of a list. |
| `data-class-low="hp < 25"` | Add the class `low` when the condition is true. Use lower case letters in the name. |
| `data-value="volume"` | Connect an `<input>` to a value, in both directions. |

An expression has names, numbers, texts in quotes, `==`, `!=`, `<`, `<=`, `>`,
`>=`, `&&`, `||`, `!`, parentheses and calls of game functions. It has no
arithmetic and no `? :`. In the example, `percent()` is a function that the
game gives, because the page cannot divide. Ask your programmer for a value or
a function when you need a calculation or a number format. In a text, write `<`
in an expression as `&lt;`: `{{hp &lt; 10}}`. In an attribute, `<` is fine.

Some points to know:

- `data-if` removes the element at once, so nothing moves at its end. A new
  element starts with its final style, so no transition runs at its start, but
  an `animation` does. To fade an element out, keep it in the page and change a
  class with `data-class-NAME`.
- `disabled` can follow a value, which plain HTML cannot do. When its full
  value is one `{{ }}` expression, the button is disabled only while the
  expression is true:

  ```html
  <button disabled="{{gold < 100}}" data-on-click="buy()">Buy</button>
  ```

  With a fixed value, `disabled` works as in HTML: `disabled="false"` also
  disables. No other attribute has this rule: `{{ }}` gives it a text.

- A list cannot be in an item of another list.

## Call the game

An attribute names the function of the game that an event calls:

| Attribute | When |
| --- | --- |
| `data-on-click` | The player clicks the element, or presses and releases Enter or the A button on it. |
| `data-on-press` | The mouse button, Enter or the A button goes down on the element. |
| `data-on-release` | The button of that press goes up. |
| `data-on-input` | The value of an input changes, for example at each step of a slider. |
| `data-on-change` | The player ends a change, for example with the release of a slider. |
| `data-on-animationend` | A CSS animation of the element, or of an element in it, ends. |
| `data-on-back` | The player presses Escape or the B button while the focus is in the element. With no focus, only the one on `<body>` works. |

```html
<div class="inventory" data-model="game" data-on-back="close_inventory()">
  <button class="slot" data-for="item in items" data-on-click="use_item(item.id)">
    {{item.name}} x{{item.count}}
  </button>
  <label>Volume <input type="range" data-value="volume" data-on-change="save_settings()"></label>
</div>
```

The game decides which key or button means "accept" and "back"; the ones in
the table are the usual ones.

The value is one call, with values as arguments. It is not JavaScript: it
cannot set a variable or call two functions. These seven events are the only
ones. Another name, such as `data-on-hover`, does nothing and gives a
warning. For a change of the look, use `:hover`, `:focus` and `:active`. For
the start and the end of the focus and for the end of a transition, the
programmer can add a listener in the code of the game.

### Press, release or click

A click comes when the button goes up. For a menu this is right: the player
can move the pointer away and nothing happens. In a fast game it feels late,
because the button is often down for about a tenth of a second. Use
`data-on-press` for a card that the player plays, or for a fire button:

```html
<button class="card" data-for="card in hand" disabled="{{card.locked}}"
        data-on-press="play_card(card.id)">{{card.name}}</button>
```

For something that goes on while the button is down, use both:

```html
<button data-on-press="start_repair()" data-on-release="stop_repair()">Repair</button>
```

- The order is press, release, click. An element can have all three. A slider
  calls `data-on-input` before the press and `data-on-change` before the
  release, so the function sees the new value.
- **The release goes to the element that got the press**, also when the
  pointer or the focus is somewhere else by then. In a browser, `pointerup`
  goes to the element under the pointer. So the repair above stops also then.
- The press comes from the left mouse button, and from the key and the gamepad
  button for "accept". `pointerdown` in a browser comes only from a pointer. A
  key that repeats gives one press.
- A disabled button gives no press. When the game disables a button that is
  held, its release still comes, but no click.
- **When the press takes the element away, no release and no click come.** The
  same is true when a list gets more or fewer items while one of its items is
  held. So a card that moves into the place of a played card gets no click.
- A list knows its items only by their position. When the game takes a card
  away and adds another one in the same frame, the release and the click go to
  the card that is in that place now. In such a list, use only
  `data-on-press`.

## Animations

`@keyframes` and `animation` work as on the web, for the same properties as
`transition`: colors, `opacity`, `transform`, sizes, spaces, shadows and
`background-position`. Another property in a keyframe, such as `display`, does
nothing and gives a warning.

```css
.spinner { width: 36px; height: 36px; border: 5px solid #334155; border-top-color: #38bdf8;
           border-radius: 50%; animation: spin 1s linear infinite; }
@keyframes spin { to { transform: rotate(360deg); } }
```

For a sprite sheet with 8 images of 64 px side by side, move the background
with `steps()`:

```css
.coin { width: 64px; height: 64px; background-image: url(coin.png);
        animation: coin 0.8s steps(8) infinite; }
@keyframes coin { to { background-position: -512px 0; } }
```

With `reverse` or `alternate`, go only to the last image, or the empty place
after it shows for a moment: `steps(8, jump-none)` and `-448px`.

An animation starts when its element gets it: when a class adds it, when
`data-if` adds the element, or when the screen loads. `data-on-animationend`
tells the game about the end. This is a damage number that goes away after
its animation:

```html
<div data-model="fight">
  <div data-for="hit in hits">
    <p class="damage" data-if="hit.visible" data-on-animationend="hide_hit(hit.id)">-{{hit.damage}}</p>
  </div>
</div>
```

```css
.damage { font-size: 28px; color: #fca5a5; animation: damage 1.4s ease-out forwards; }
@keyframes damage {
  from { transform: scale(0.6); }
  30% { transform: scale(1); opacity: 1; }
  to { transform: translateY(-36px); opacity: 0; }
}
```

- **Give such a list a fixed number of items**, for example 10 places for
  damage numbers, and show each with `data-if`. An element of a list keeps its
  animation by its position. When the game removes the first item, the second
  one becomes the first one and takes over its animation.
- An element with two animations calls the function of
  `data-on-animationend` at the end of each one. Put the second animation on
  an element around it.
- To start an animation again on the same element, the class or the element
  must go away for one update of the UI.
- `animation-play-state: paused` stops one animation. When the game stops the
  time of the UI, all of them stop.
- An animation with `infinite` makes the UI draw each frame. One or two
  spinners cost little. Do not leave many of them on a large screen, and take
  them out with `data-if` when the player does not see them: `opacity: 0` does
  not stop them.
- **A panel that fades** looks as in a browser when the game gives memory for
  it (`group_memory_limit`). Without it, or when the limit is too small, the
  parts of the panel show through each other. The log then has a warning for a
  limit that is too small. Ask your programmer.

## Agree on the names

The page and the game meet at names. Write them down with your programmer
before you start:

| Name | Example | The programmer uses |
| --- | --- | --- |
| Data model | `game` | `rkui_model_create` |
| Value | `hp`, `player`, `screen` | `rkui_model_bind` |
| List and the values of its items | `items` with `id`, `name`, `count` | `rkui_model_bind`, `rkui_item_bind` |
| Value that an input changes | `volume` | `rkui_model_bind` with `RKUI_BINDING_WRITABLE` |
| Function | `use_item(id)` | `rkui_register_function` |
| Text for translation | `menu.play` | the `localization` function |
| Sound | `ui_move` | the `sounds` function |

When a name is missing in the game, the page still loads. The value is empty,
or the button does nothing, and the log tells which name is missing. So you
can write the page first. [Getting started](getting-started.md) has the side of
the programmer.

## Make a component

A template is a piece of HTML with a name. The name has a hyphen, as for a
custom element:

```html
<head>
  <template id="setting-row">
    <div class="row"><span class="label"><slot name="label">Setting</slot></span><slot></slot></div>
  </template>
</head>
```

```html
<setting-row>
  <span slot="label">Music</span>
  <input type="range" data-value="music">
</setting-row>
```

- A custom tag is an inline element, as in a browser. For a template with
  blocks in it, set `setting-row { display: block; }`.
- There is no shadow DOM. The CSS of the page styles the elements of the
  template, and `:host` and `::slotted()` have no effect.
- A template has no parameters. Put different content in its slots. A
  binding in a template uses the data around each use.

## The focus and the gamepad

Many players have no mouse. The arrow keys, the d-pad or the stick move the
focus to the nearest control in that direction, so test each screen without
a mouse.

- **Use `<button>` for each thing that the player can choose.** A
  `<div data-on-click>` works with the mouse, but the focus cannot go to it
  without `tabindex="0"`.
- **Write a clear `:focus` style.** Checkboxes and sliders have a focus ring.
  Buttons and text inputs have none, and `outline` does not work: use a
  background, a border or `box-shadow`. To show the style on a button only for
  the keyboard and the gamepad, and not after a click, use `:focus-visible`.
- **Say where the focus starts.** There is no `autofocus`. Tell the programmer
  the `id` of the first control of each screen (`rkui_set_focus`).
- **Correct a direction** when the nearest control is not the one that you
  want: `#play { -rk-nav-down: #quit; }`. There is also `-rk-nav-up`,
  `-rk-nav-left` and `-rk-nav-right`.
- **An invisible button can still get the focus.** `opacity: 0` does not take
  it out, but `display: none`, `data-if` and `disabled` do.
- A panel scrolls to show the control that gets the focus.

## Only in Rakit UI

The names of these CSS properties start with `-rk-`, so a browser ignores
them.

- **Sounds:** `button { -rk-sound-focus: "ui_move"; }` gives a sound name to
  the game. There is also `-rk-sound-hover`, `-press`, `-click`, `-back` and
  `-input`. Put them in the normal rule, not in a `:hover` or `:focus` rule,
  because the name comes from the style before the event.
- **Frames from an image:** `-rk-nine-slice: url(frame.png) 12 12 12 12;`
  stretches the middle of the image and keeps its corners. It takes the place
  of `border-image`.
- **Translation:** `<button data-l10n="menu.play">Play</button>` gets its text
  from the game in the language of the player. The text in the file is only
  for you. Leave room for longer words.

## What is missing, and what to use

Each of these gives a warning, unless the table says something else.

### CSS

| Missing | Use |
| --- | --- |
| More than one background layer, `conic-gradient()` | One image, `linear-gradient()` or `radial-gradient()`, or a PNG file |
| `background-attachment`, `background-clip`, `background-origin`, and their words in `background`, such as `fixed` and `text` | The background scrolls with its element and fills the box |
| A gradient that repeats, or that fills only a part of its box | An element with the size of the gradient, or a PNG file. There is no warning. |
| More than 8 shadows in one `box-shadow` | The first 8 |
| `animation-composition`, `animation-timeline` | More than one animation in `animation`, for different properties |
| `::before`, `::after` | An element in the HTML |
| `position: fixed` | `position: absolute` on an element with no positioned parent |
| `position: sticky` | An element outside the scroll panel |
| `visibility` | `data-if`, or `opacity` |
| `outline` | `border`, or `box-shadow: 0 0 0 2px #f97316` |
| `filter`, `backdrop-filter`, `clip-path`, `mask-image` | A PNG file that has the effect |
| `text-transform`, `text-decoration` | Capital letters in the text, `border-bottom` for a line |
| `order` | The order in the HTML, or line numbers in a grid |
| `float`, `display: table` | Flexbox or grid |
| Named areas, named lines and `subgrid` in a grid | Line numbers, such as `grid-column: 1 / 3` |
| `translate`, `rotate` and `scale` as properties, `skew()`, `matrix()`, 3D | `transform` with `translate()`, `rotate()` and `scale()` |
| Dashed, dotted and double borders | They show as solid borders |
| `cursor` | The game draws the pointer |
| `@import` | One `<link>` for each file |
| `:has()` | A class from `data-class-NAME` |
| `@container`, `prefers-color-scheme`, `prefers-reduced-motion`, `orientation` | `@media` with the width, the height or the aspect ratio, or a class from the game |
| `ch`, `ex`, `lh`, `dvh`, `cqw` | `px`, `em`, `rem`, `%`, `vw`, `vh` |

`@supports` gives the real answer of Rakit UI, so a page can have a fallback.

A CSS framework from the web works only in part, because it uses many of
these features. It is less work to write the few classes that a menu needs.

### HTML

| Missing | Use |
| --- | --- |
| `<script>` | The game. This one is an error, and the page does not load. |
| `<a>` | `<button data-on-click="...">` |
| `<select>`, `<input type="radio">` | A row of buttons with `data-class-selected`, as for the language in the menu sample |
| `<textarea>`, `<input type="number">` | `<input>` with one line of text |
| `<table>` | Grid |
| `<svg>`, `<canvas>`, `<video>` | A PNG file |
| JPEG, WebP and SVG images | PNG |
| WOFF and WOFF2 fonts | TTF or OTF. A font rule with only WOFF files is an error. |
| `&copy;`, `&mdash;` and most other names | The character itself, or its number, such as `&#169;` |
| The marks of a list, the tooltip of `title` | An element in the HTML. These give no warning. |

An element that Rakit UI does not know, such as `<small>` or `<form>`, gives a
warning, but its content shows and you can style it.

## When something looks wrong

1. **Read the log of the game.** Each part that Rakit UI does not know gives a
   warning, for example
   `warning: menu.css:12:3: the property 'cursor' is not supported`. If you see
   no messages at all, ask the programmer if the game sets the `diagnostics`
   callback.
2. **No text?** Check the `@font-face` rule and the path of the font file.
3. **An empty value?** Check the name and the `data-model` around it.
4. **A box in the wrong place?** Turn on the debug overlay. It draws the
   margin, the border, the padding and the content of the element under the
   pointer. In `build/samples/samples/styles`, press F1 to see it. In your game,
   the programmer calls
   [rkui_set_debug_overlay](getting-started.md#debug-overlay).

## Next steps

- [menu.html](../samples/menu/menu.html) and
  [menu.css](../samples/menu/menu.css): two full screens that use most of this
  page.
- [The list of features](../README.md#what-works-today): the HTML and CSS that
  works now.
- [Getting started](getting-started.md): the page for the programmer who adds
  Rakit UI to the game.
- [Decisions](adr): how grid, templates, scroll panels, sounds and the other
  parts work in detail, and where they are different from Chrome.
