#!/usr/bin/env python3
"""Records the focus moves of headless Chrome with spatial navigation on.

For each tests/browser/NAME.html with a data-keys attribute on its body, it
writes tests/browser/NAME.focus.txt: one line for each key, with the key and
the id of the element that has the focus after it, or "none". The keys are
up, down, left, right, next (Tab) and previous (Shift+Tab). The browser test
of the C API sends the same keys to the library and compares the focus with
this file.

    scripts/record-browser-focus.py [NAME...]

With no NAME, it records all fixtures with a data-keys attribute. Run
scripts/record-browser-boxes.sh for the same fixtures too, so that the test
can also check that the boxes are the same. CI does not run Chrome.

Needs: Python 3.10 or later, and Chrome or Chromium. Set CHROME to its path
when it is not chromium, chromium-browser, google-chrome or
google-chrome-stable in PATH.

Exit status: 0 on success, 1 when Chrome gives no result for a fixture, 2 on
a usage or tool error.
"""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

KEYS = {
    "up": ("ArrowUp", 38, 0),
    "down": ("ArrowDown", 40, 0),
    "left": ("ArrowLeft", 37, 0),
    "right": ("ArrowRight", 39, 0),
    "next": ("Tab", 9, 0),
    "previous": ("Tab", 9, 8),
}


def find_chrome():
    chrome = os.environ.get("CHROME")
    if chrome:
        return chrome
    for name in ("chromium", "chromium-browser", "google-chrome", "google-chrome-stable"):
        path = shutil.which(name)
        if path:
            return path
    return None


class Chrome:
    """Headless Chrome, driven through the DevTools protocol on a pipe."""

    def __init__(self, chrome, profile):
        # Chrome reads commands from file descriptor 3 and writes replies to
        # file descriptor 4.
        command_read, self.command_write = os.pipe()
        self.reply_read, reply_write = os.pipe()

        def connect_pipes():
            # Copy both ends above 4 first, so that the second dup2 cannot
            # close the first one.
            command = os.dup(command_read)
            reply = os.dup(reply_write)
            os.dup2(command, 3)
            os.dup2(reply, 4)

        self.process = subprocess.Popen(
            [chrome, "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
             "--allow-file-access-from-files", "--enable-spatial-navigation",
             "--window-size=800,600", "--user-data-dir=" + str(profile),
             "--remote-debugging-pipe", "about:blank"],
            close_fds=False, preexec_fn=connect_pipes,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(command_read)
        os.close(reply_write)
        self.buffer = b""
        self.next_id = 0
        self.session = None
        targets = self.send("Target.getTargets")["targetInfos"]
        page = next(target for target in targets if target["type"] == "page")
        self.session = self.send("Target.attachToTarget",
                                 {"targetId": page["targetId"], "flatten": True})["sessionId"]

    def send(self, method, params=None):
        self.next_id += 1
        message = {"id": self.next_id, "method": method, "params": params or {}}
        if self.session is not None and not method.startswith("Target."):
            message["sessionId"] = self.session
        os.write(self.command_write, json.dumps(message).encode() + b"\0")
        while True:
            while b"\0" not in self.buffer:
                chunk = os.read(self.reply_read, 65536)
                if not chunk:
                    raise RuntimeError("Chrome closed the pipe")
                self.buffer += chunk
            text, self.buffer = self.buffer.split(b"\0", 1)
            reply = json.loads(text)
            if reply.get("id") == self.next_id:
                if "error" in reply:
                    raise RuntimeError(f"{method}: {reply['error']}")
                return reply.get("result", {})

    def evaluate(self, expression):
        result = self.send("Runtime.evaluate",
                           {"expression": expression, "returnByValue": True,
                            "awaitPromise": True})
        return result.get("result", {}).get("value")

    def press(self, key):
        name, code, modifiers = KEYS[key]
        event = {"key": name, "code": name, "windowsVirtualKeyCode": code,
                 "nativeVirtualKeyCode": code, "modifiers": modifiers}
        self.send("Input.dispatchKeyEvent", {"type": "rawKeyDown", **event})
        self.send("Input.dispatchKeyEvent", {"type": "keyUp", **event})

    def close(self):
        # Browser.close lets Chrome end its helper processes and stop
        # writing to the profile before the folder goes.
        try:
            self.send("Browser.close")
        except RuntimeError:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


FOCUS = ("document.activeElement && document.activeElement !== document.body"
         " ? (document.activeElement.id || '?') : 'none'")


def record(chrome, folder, name):
    keys = chrome.evaluate("document.body.dataset.keys || ''").split()
    for key in keys:
        if key not in KEYS:
            print(f"record-browser-focus: unknown key '{key}' in {name}.html", file=sys.stderr)
            sys.exit(2)
    lines = []
    for key in keys:
        chrome.press(key)
        # Spatial navigation moves the focus in a task after the key event.
        time.sleep(0.05)
        lines.append(f"{key} {chrome.evaluate(FOCUS)}")
    return lines


def main():
    root = Path(subprocess.run(["git", "rev-parse", "--show-toplevel"], capture_output=True,
                               text=True, check=True).stdout.strip())
    folder = root / "tests" / "browser"
    chrome_path = find_chrome()
    if chrome_path is None:
        print("record-browser-focus: Chrome not found; set CHROME to its path", file=sys.stderr)
        return 2
    names = sys.argv[1:]
    if not names:
        names = sorted(path.stem for path in folder.glob("*.html")
                       if re.search(r"<body[^>]*\sdata-keys=", path.read_text()))
    status = 0
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
        chrome = Chrome(chrome_path, Path(work) / "profile")
        try:
            chrome.send("Page.enable")
            for name in names:
                page = folder / f"{name}.html"
                if not page.is_file():
                    print(f"record-browser-focus: no fixture {name}.html", file=sys.stderr)
                    return 2
                chrome.send("Page.navigate", {"url": page.as_uri()})
                # The fonts load from file URLs; wait for them, so that the
                # boxes are the final ones.
                time.sleep(0.5)
                chrome.evaluate("document.fonts.ready.then(() => true)")
                lines = record(chrome, folder, name)
                if not lines:
                    print(f"record-browser-focus: {name}.html has no keys", file=sys.stderr)
                    status = 1
                    continue
                (folder / f"{name}.focus.txt").write_text("\n".join(lines) + "\n")
                print(f"recorded {name}.focus.txt")
        finally:
            chrome.close()
    return status


if __name__ == "__main__":
    sys.exit(main())
