#!/usr/bin/env python3
"""Records which elements headless Chrome finds for a list of selectors.

Each line of tests/browser/selectors.matches.txt has a selector, a tab, and
the ids of the elements that it matches in tests/browser/selectors.html, in
document order, or "invalid" when Chrome does not read the selector. A line
that starts with "# " is a comment. The browser test of the C API gives the
same selectors to rkui_document_query_selector_all and compares the elements.

    scripts/record-browser-selectors.py

This writes the part after the tab of each line again. To add a selector, add
a line with only the selector, then run the script. CI does not run Chrome.

Needs: Python 3.10 or later, and Chrome or Chromium. Set CHROME to its path
when it is not chromium, chromium-browser, google-chrome or
google-chrome-stable in PATH.

Exit status: 0 on success, 1 when Chrome gives no result, 2 on a tool error.
"""

import base64
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# The page is parsed when the script starts, and the script adds no element
# before it has all results.
SCRIPT = """<script>
addEventListener("load", () => {
  const selectors = JSON.parse(atob("%s"));
  const results = selectors.map(selector => {
    try {
      return [...document.querySelectorAll(selector)].map(element => element.id || "?").join(" ");
    } catch (error) {
      return "invalid";
    }
  });
  document.documentElement.dataset.results = btoa(JSON.stringify(results));
});
</script>"""


def find_chrome():
    chrome = os.environ.get("CHROME")
    if chrome:
        return chrome
    for name in ("chromium", "chromium-browser", "google-chrome", "google-chrome-stable"):
        path = shutil.which(name)
        if path:
            return path
    return None


def main():
    folder = Path(__file__).resolve().parent.parent / "tests" / "browser"
    chrome = find_chrome()
    if chrome is None:
        print("record-browser-selectors: Chrome not found; set CHROME to its path",
              file=sys.stderr)
        return 2
    matches = folder / "selectors.matches.txt"
    lines = matches.read_text(encoding="utf-8").splitlines()
    selectors = [line.split("\t")[0] for line in lines if line and not line.startswith("# ")]
    script = SCRIPT % base64.b64encode(json.dumps(selectors).encode()).decode()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
        # The script removes itself first, so the page has only its own
        # elements.
        page = Path(work) / "selectors.html"
        source = (folder / "selectors.html").read_text(encoding="utf-8")
        page.write_text(source.replace('<title id="title">', script + '<title id="title">', 1)
                        .replace("addEventListener", "document.currentScript.remove();\n"
                                 "addEventListener", 1), encoding="utf-8")
        dump = subprocess.run(
            [chrome, "--headless", "--disable-gpu", "--no-first-run",
             "--user-data-dir=" + str(Path(work) / "profile"), "--dump-dom", page.as_uri()],
            capture_output=True, text=True, encoding="utf-8", timeout=60, check=False).stdout
    found = re.search(r'data-results="([^"]*)"', dump)
    if found is None:
        print("record-browser-selectors: Chrome gave no result", file=sys.stderr)
        return 1
    results = iter(json.loads(base64.b64decode(found.group(1))))
    output = [line if not line or line.startswith("# ")
              else line.split("\t")[0] + "\t" + next(results) for line in lines]
    matches.write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
    print(f"recorded {len(selectors)} selectors")
    return 0


if __name__ == "__main__":
    sys.exit(main())
