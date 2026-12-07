#!/bin/sh
# Records the boxes of the browser fixtures from headless Chrome. For each
# tests/browser/NAME.html, it writes tests/browser/NAME.boxes.txt: the size
# of the viewport, then one line for each element with an id, with its border
# box from getBoundingClientRect, or "none" when it has no box, then one
# "#scroll ID X Y WIDTH HEIGHT" line for each scroll container with an id
# (scrollLeft, scrollTop, scrollWidth and scrollHeight), then one "#text"
# line for each rectangle of text in the body. The browser
# test of the C API compares the boxes of the library with these files.
#
# A fixture can have a file NAME.changes.txt with changes to make before the
# measure, one on each line, as the DOM functions of the C API make them:
#
#   add-class ID NAME             remove-class ID NAME
#   set-attribute ID NAME VALUE   remove-attribute ID NAME
#   set-text ID TEXT              scroll ID X Y
#
# VALUE and TEXT are the rest of the line. They cannot have ' or \.
#
# Chrome does not use a template for a custom tag, so the script first
# expands each custom tag as the library does: the tag stays, the content of
# the template with its name goes in it, and each slot gets the children of
# the tag that go to it.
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
  // The library has no template elements after the expansion.
  if (element.localName === 'template') continue;
  const box = element.getBoundingClientRect();
  lines.push(element.id + ' ' + (element.getClientRects().length === 0 ? 'none'
    : [box.x, box.y, box.width, box.height].join(' ')));
}
// The scroll offset and size of each scroll container with an id.
for (const element of document.querySelectorAll('[id]')) {
  const style = getComputedStyle(element);
  const scrolls = value => value !== 'visible' && value !== 'clip';
  if (!scrolls(style.overflowX) && !scrolls(style.overflowY)) continue;
  lines.push('#scroll ' + element.id + ' ' + [element.scrollLeft, element.scrollTop,
    element.scrollWidth, element.scrollHeight].join(' '));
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

# Expands the custom tags in the body before the changes and the measure,
# with the rules of src/core/templates.cpp.
cat >"$work/expand.html" <<'EOF'
<script>
(() => {
const templates = new Map();
for (const template of document.querySelectorAll('template[id]')) {
  const id = template.id;
  const reserved = ['annotation-xml', 'color-profile', 'font-face', 'font-face-src',
    'font-face-uri', 'font-face-format', 'font-face-name', 'missing-glyph'];
  const isName = /^[a-z]/.test(id) && id.includes('-') && !reserved.includes(id) &&
    [...id].every(c => /[-.a-z0-9_]/.test(c));
  if (isName && !templates.has(id)) {
    templates.set(id, template);
  }
}
if (templates.size === 0) return;
const slotName = node =>
  node.nodeType === Node.ELEMENT_NODE ? node.getAttribute('slot') ?? '' : '';
const isSlot = node => node.nodeType === Node.ELEMENT_NODE && node.localName === 'slot';
// True when the nodes show something: an element, text that is not only
// white space, or a slot that shows something.
const shows = (nodes, name, use) => {
  for (const node of nodes) {
    if (name !== null && slotName(node) !== name) continue;
    if (node.nodeType === Node.TEXT_NODE) {
      if (/[^ \t\n\f\r]/.test(node.textContent)) return true;
    } else if (node.nodeType === Node.ELEMENT_NODE) {
      if (!isSlot(node) || use === null) return true;
      const inner = node.getAttribute('name') ?? '';
      if ((!use.filled.has(inner) && shows(use.host.childNodes, inner, use.outer)) ||
          shows(node.childNodes, null, use)) {
        return true;
      }
    }
  }
  return false;
};
const active = (use, template) => {
  for (let outer = use; outer !== null; outer = outer.outer) {
    if (outer.template === template) return true;
  }
  return false;
};
// The nodes that `node` gives in the expanded tree.
const build = (node, use) => {
  if (node.nodeType === Node.TEXT_NODE) return [node.cloneNode()];
  if (node.nodeType !== Node.ELEMENT_NODE) return [];
  const tag = node.localName;
  if (tag === 'template' || (use !== null && tag === 'link')) return [];
  if (tag === 'slot') {
    if (use === null) return [...node.childNodes].flatMap(child => build(child, use));
    const name = node.getAttribute('name') ?? '';
    if (use.filled.has(name) || !shows(use.host.childNodes, name, use.outer)) {
      return [...node.childNodes].flatMap(child => build(child, use));
    }
    use.filled.add(name);
    return [...use.host.childNodes].filter(child => slotName(child) === name)
      .flatMap(child => build(child, use.outer));
  }
  const copy = node.cloneNode(false);
  const template = templates.get(tag);
  const depth = use === null ? 0 : use.depth;
  if (template !== undefined && !active(use, template) && depth < 32) {
    const inner = { host: node, template, outer: use, filled: new Set(), depth: depth + 1 };
    copy.append(...[...template.content.childNodes].flatMap(child => build(child, inner)));
  } else {
    copy.append(...[...node.childNodes].flatMap(child => build(child, use)));
  }
  return [copy];
};
// The scripts after this one are not in the body yet.
const children = [...document.body.childNodes].filter(child => child.localName !== 'script');
document.body.replaceChildren(...children.flatMap(child => build(child, null)));
})();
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
                else if ($1 == "scroll") print e ".scrollLeft = " $3 "; " e ".scrollTop = " $4 ";"
                else { print "unknown change: " $1 > "/dev/stderr"; exit 1 }
            }
            END { print "</script>" }
        ' "$name.changes.txt" >"$work/changes.html"
    fi
    cat "$name.html" "$work/expand.html" "$work/changes.html" "$work/measure.html" \
        >"$work/page/$name.html"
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
