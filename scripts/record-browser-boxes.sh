#!/bin/sh
# Records the boxes of the browser fixtures from headless Chrome. For each
# tests/browser/NAME.html, it writes tests/browser/NAME.boxes.txt: the size
# of the viewport, then one line for each element with an id, with its border
# box from getBoundingClientRect, or "none" when it has no box, then one
# "#text" line for each rectangle of text in the body. The browser
# test of the C API compares the boxes of the library with these files.
#
# A fixture can have a file NAME.changes.txt with changes to make before the
# measure, one on each line, as the DOM functions of the C API make them:
#
#   add-class ID NAME             remove-class ID NAME
#   set-attribute ID NAME VALUE   remove-attribute ID NAME
#   set-text ID TEXT
#
# VALUE and TEXT are the rest of the line. They cannot have ' or \.
#
#   scripts/record-browser-boxes.sh [NAME...]
#
# With no NAME, it records all fixtures. Run it again after a change to a
# fixture, and commit the .boxes.txt files with it. CI does not run Chrome.
#
# Needs: Chrome or Chromium. Set CHROME to its path when it is not chromium,
# chromium-browser, google-chrome or google-chrome-stable in PATH.
#
# Exit status: 0 on success, 1 when Chrome gives no boxes for a fixture, 2 on
# a usage or tool error.
set -eu

root=$(git rev-parse --show-toplevel)
cd "$root/tests/browser"

chrome=${CHROME:-}
if [ -z "$chrome" ]; then
    for name in chromium chromium-browser google-chrome google-chrome-stable; do
        if command -v "$name" >/dev/null 2>&1; then
            chrome=$name
            break
        fi
    done
fi
if [ -z "$chrome" ]; then
    echo "record-browser-boxes: Chrome not found; set CHROME to its path" >&2
    exit 2
fi

if [ $# -eq 0 ]; then
    set -- *.html
    names=""
    for file in "$@"; do
        names="$names ${file%.html}"
    done
    # shellcheck disable=SC2086 # The names have no spaces.
    set -- $names
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT INT TERM

# Measures each element with an id after the load, and puts the result in a
# new element that the script reads back from the DOM.
cat >"$work/measure.html" <<'EOF'
<script>
// The boxes of text depend on the fonts, so measure after they load.
document.fonts.ready.then(() => {
const lines = ['viewport ' + innerWidth + ' ' + innerHeight];
for (const element of document.querySelectorAll('[id]')) {
  const box = element.getBoundingClientRect();
  lines.push(element.id + ' ' + (element.getClientRects().length === 0 ? 'none'
    : [box.x, box.y, box.width, box.height].join(' ')));
}
// The rectangles of the text, for the places of the glyphs.
const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
for (let node = walker.nextNode(); node; node = walker.nextNode()) {
  if (node.textContent.trim() === '') continue;
  const range = document.createRange();
  range.selectNodeContents(node);
  for (const rect of range.getClientRects()) {
    if (rect.width > 0) lines.push('#text ' + [rect.x, rect.y, rect.width, rect.height].join(' '));
  }
}
// The value of a text input is not a text node: its rectangle is the
// content box of the input.
for (const input of document.querySelectorAll('input')) {
  if (input.type !== 'text' || input.value === '') continue;
  const box = input.getBoundingClientRect();
  const style = getComputedStyle(input);
  const left = parseFloat(style.borderLeftWidth) + parseFloat(style.paddingLeft);
  const right = parseFloat(style.borderRightWidth) + parseFloat(style.paddingRight);
  const top = parseFloat(style.borderTopWidth) + parseFloat(style.paddingTop);
  const bottom = parseFloat(style.borderBottomWidth) + parseFloat(style.paddingBottom);
  lines.push('#text ' + [box.x + left, box.y + top, box.width - left - right,
    box.height - top - bottom].join(' '));
}
const out = document.createElement('pre');
out.id = 'rakit-boxes';
out.textContent = lines.join('\n') + '\n';
document.documentElement.appendChild(out);
});
</script>
EOF

status=0
for name in "$@"; do
    if [ ! -f "$name.html" ]; then
        echo "record-browser-boxes: no fixture $name.html" >&2
        exit 2
    fi
    # The copy is in a new folder with the style sheets of the fixtures, so
    # that its relative links still work.
    rm -rf "$work/page"
    mkdir "$work/page"
    cp ./*.css "$work/page/" 2>/dev/null || true
    cp -R fonts "$work/page/" 2>/dev/null || true
    : >"$work/changes.html"
    if [ -f "$name.changes.txt" ]; then
        awk '
            BEGIN { print "<script>" }
            NF == 0 { next }
            {
                rest = $0
                for (i = 1; i <= 3; ++i) sub(/^[^ ]+ /, "", rest)
                text = $0
                for (i = 1; i <= 2; ++i) sub(/^[^ ]+ /, "", text)
                e = "document.getElementById(\047" $2 "\047)"
                if ($1 == "add-class") print e ".classList.add(\047" $3 "\047);"
                else if ($1 == "remove-class") print e ".classList.remove(\047" $3 "\047);"
                else if ($1 == "set-attribute") print e ".setAttribute(\047" $3 "\047, \047" rest "\047);"
                else if ($1 == "remove-attribute") print e ".removeAttribute(\047" $3 "\047);"
                else if ($1 == "set-text") print e ".textContent = \047" text "\047;"
                else { print "unknown change: " $1 > "/dev/stderr"; exit 1 }
            }
            END { print "</script>" }
        ' "$name.changes.txt" >"$work/changes.html"
    fi
    cat "$name.html" "$work/changes.html" "$work/measure.html" >"$work/page/$name.html"
    # The fonts load from file URLs, and the virtual time budget lets Chrome
    # finish their load before it gives the DOM.
    if ! "$chrome" --headless --disable-gpu --hide-scrollbars --no-first-run \
        --allow-file-access-from-files --virtual-time-budget=10000 \
        --window-size=800,600 --user-data-dir="$work/profile" \
        --dump-dom "file://$work/page/$name.html" >"$work/dom.html" 2>/dev/null; then
        echo "record-browser-boxes: Chrome failed for $name.html" >&2
        exit 2
    fi
    sed -n '/<pre id="rakit-boxes">/,/<\/pre>/p' "$work/dom.html" |
        sed -e 's/.*<pre id="rakit-boxes">//' -e 's/<\/pre>.*//' -e '/^$/d' >"$work/boxes.txt"
    if [ ! -s "$work/boxes.txt" ]; then
        echo "record-browser-boxes: Chrome gave no boxes for $name.html" >&2
        status=1
        continue
    fi
    mv "$work/boxes.txt" "$name.boxes.txt"
    echo "recorded $name.boxes.txt"
done
exit "$status"
