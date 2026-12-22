# CSS framework pages

Three game screens (a main menu, a settings screen and an inventory), each one
written with the classes of a popular CSS framework. The C API test
`tests/capi/framework_tests.cpp` loads each page and checks that:

- the page loads, updates and renders,
- each problem is a warning with a file, a line and a column,
- the rules after the last unsupported rule still apply,
- the number of warnings is the same as in
  `tests/golden/framework_warnings.txt`. A change that adds a CSS feature
  makes these numbers smaller.

The library does not support all CSS that these files use, so the pages do not
look the same as in a browser. Open a page in a browser to see the goal.

| Folder | Framework | License | Source of the CSS file |
| --- | --- | --- | --- |
| `tailwind` | Tailwind CSS 4.3.5 | MIT | Made from the pages with the command line tool (see below) |
| `bootstrap` | Bootstrap 5.3.9 | MIT | `dist/css/bootstrap.css` of the tag `v5.3.9` |
| `bulma` | Bulma 1.0.4 | MIT | `css/bulma.css` in `bulma-1.0.4.zip` of the release |
| `pico` | Pico CSS 2.1.1 | MIT | `css/pico.css` of the tag `v2.1.1` |

The license of each framework is in its folder. The framework files have no
changes. `game.css` sets only the font and some small styles of the game.

## Make the Tailwind files again

Do this after a change to a Tailwind page. The tool is one file from the
[Tailwind CSS releases](https://github.com/tailwindlabs/tailwindcss/releases),
and it needs no Node.js. The build and the tests of the library do not use it.

```sh
cd tests/frameworks/tailwind
tailwindcss -i input.css -o tailwind.css
tailwindcss -i input.css -o tailwind.min.css --minify
```
