#!/bin/sh
# Records the values of CSS transitions from headless Chrome. For each
# tests/browser/NAME.transitions.txt, it loads tests/browser/NAME.html, makes
# the changes of NAME.changes.txt (see record-browser-boxes.sh) and writes
# tests/browser/NAME.values.txt: the size of the viewport, then one line
# "TIME ID PROPERTY VALUE" for each time and each property, with the value of
# getComputedStyle.
#
# NAME.transitions.txt has these lines:
#
#   times T...                 times in seconds after the changes
#   properties ID PROPERTY...  the properties to record of an element
#
# Chrome pauses each transition and sets its current time, so that the
# values are exact at each time. The transition test of the C API moves the
# time of the library with rkui_update by the same steps and compares.
#
#   scripts/record-browser-transitions.sh [NAME...]
#
# With no NAME, it records all fixtures with a .transitions.txt file. Run it
# again after a change to a fixture, and commit the .values.txt files with it.
# CI does not run Chrome.
#
# Needs: Chrome or Chromium. Set CHROME to its path when it is not chromium,
# chromium-browser, google-chrome or google-chrome-stable in PATH.
#
# Exit status: 0 on success, 1 when Chrome gives no values for a fixture, 2
# on a usage or tool error.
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
    echo "record-browser-transitions: Chrome not found; set CHROME to its path" >&2
    exit 2
fi

if [ $# -eq 0 ]; then
    set -- *.transitions.txt
    names=""
    for file in "$@"; do
        names="$names ${file%.transitions.txt}"
    done
    # shellcheck disable=SC2086 # The names have no spaces.
    set -- $names
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT INT TERM

status=0
for name in "$@"; do
    if [ ! -f "$name.html" ] || [ ! -f "$name.transitions.txt" ]; then
        echo "record-browser-transitions: no fixture $name.html or $name.transitions.txt" >&2
        exit 2
    fi
    rm -rf "$work/page"
    mkdir "$work/page"
    cp ./*.css "$work/page/" 2>/dev/null || true
    # The changes and the steps become a script after the fixture. The first
    # read of each style makes the styles before the changes.
    awk -v changes="$name.changes.txt" '
        BEGIN {
            print "<script>"
            print "for (const element of document.querySelectorAll(\"*\")) getComputedStyle(element).color;"
            while ((getline line < changes) > 0) {
                n = split(line, word, " ")
                if (n == 0) continue
                e = "document.getElementById(\047" word[2] "\047)"
                if (word[1] == "add-class") print e ".classList.add(\047" word[3] "\047);"
                else if (word[1] == "remove-class") print e ".classList.remove(\047" word[3] "\047);"
                else { print "unknown change: " word[1] > "/dev/stderr"; exit 1 }
            }
            print "for (const element of document.querySelectorAll(\"*\")) getComputedStyle(element).color;"
            print "const animations = document.getAnimations();"
            print "for (const animation of animations) animation.pause();"
            print "const lines = [\"viewport \" + innerWidth + \" \" + innerHeight];"
            print "const properties = [];"
        }
        $1 == "times" { times = $0; sub(/^times +/, "", times); gsub(/ +/, ", ", times) }
        $1 == "properties" {
            for (i = 3; i <= NF; ++i) print "properties.push([\047" $2 "\047, \047" $i "\047]);"
        }
        END {
            print "for (const time of [" times "]) {"
            print "  for (const animation of animations) animation.currentTime = time * 1000;"
            print "  for (const [id, property] of properties) {"
            print "    const value = getComputedStyle(document.getElementById(id)).getPropertyValue(property);"
            print "    lines.push(time + \" \" + id + \" \" + property + \" \" + value);"
            print "  }"
            print "}"
            print "const out = document.createElement(\"pre\");"
            print "out.id = \"rakit-values\";"
            print "out.textContent = lines.join(\"\\n\") + \"\\n\";"
            print "document.documentElement.appendChild(out);"
            print "</script>"
        }
    ' "$name.transitions.txt" >"$work/steps.html"
    cat "$name.html" "$work/steps.html" >"$work/page/$name.html"
    if ! "$chrome" --headless --disable-gpu --hide-scrollbars --no-first-run \
        --allow-file-access-from-files --window-size=800,600 \
        --user-data-dir="$work/profile" \
        --dump-dom "file://$work/page/$name.html" >"$work/dom.html" 2>/dev/null; then
        echo "record-browser-transitions: Chrome failed for $name.html" >&2
        exit 2
    fi
    sed -n '/<pre id="rakit-values">/,/<\/pre>/p' "$work/dom.html" |
        sed -e 's/.*<pre id="rakit-values">//' -e 's/<\/pre>.*//' -e '/^$/d' >"$work/values.txt"
    if [ ! -s "$work/values.txt" ]; then
        echo "record-browser-transitions: Chrome gave no values for $name.html" >&2
        status=1
        continue
    fi
    mv "$work/values.txt" "$name.values.txt"
    echo "recorded $name.values.txt"
done
exit "$status"
