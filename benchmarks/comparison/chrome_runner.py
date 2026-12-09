#!/usr/bin/env python3
"""The comparison benchmark for Chrome (or Chromium), driven through the
DevTools protocol on a pipe.

    chrome_runner.py --screen menu|settings|list|nested [--frames N] [--window]
                     [--screenshot FILE.png]

Chrome runs headless; --window shows a window.

It prints one JSON line in the form of the native runners. Differences from
the native runners, which the results must say:

- Chrome runs on its own clock, so each phase runs for the same time as the
  native phases at 60 frames each second (frames / 60 seconds), with the same
  input at the same times. Chrome draws as many frames as it can in that
  time (no vsync and no frame limit).
- The CPU time of a frame is the CPU time of the renderer process (all its
  threads) in the phase, divided by the number of frames: a mean, not a
  median, and no p99.
- Memory is the proportional resident memory (PSS) of all Chrome
  processes: the resident memory of each process, with each shared page
  divided by the number of processes that use it. A sum of the plain
  resident memory counts the shared pages again for each process, and
  changes much from run to run. The peak is the largest reading, not a
  true peak.

RAKIT_BENCH_CHROME_FLAGS adds flags to Chrome.

Needs Python 3.10 or later on Linux. The pages go to a temporary folder in
build/ of the repository, or in RAKIT_BENCH_TEMP. Set CHROME to the browser path when it
is not chromium, google-chrome or google-chrome-stable in PATH.
"""

import argparse
import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCREENS = HERE.parent / "screens"
FONTS = HERE.parents[1] / "tests" / "browser" / "fonts"

WIDTH, HEIGHT = 1280, 720
FRAME_SECONDS = 1.0 / 60.0
FRAMES_PER_HOVER = 15
WHEEL_STEP = 8.0
FRAMES_PER_SCROLL_TURN = 120

# The same scripted input as harness.cpp.
PATHS = {
    "menu": [(200, 240), (200, 304), (200, 368), (200, 432), (200, 496), (200, 560), (200, 624),
             (1000, 420), (1000, 520)],
    "settings": [(400, 180 + 44 * index) for index in range(10)],
    "list": [(500, 120 + 80 * index) for index in range(8)],
    "nested": [(500, 160), (500, 220), (500, 300), (500, 380), (500, 460), (500, 540), (500, 620)],
}
SCROLL_POINTS = {"menu": (640, 360), "settings": (640, 400), "list": (640, 400),
                 "nested": (1100, 400)}

# Records the first frame after the load, and the time of each frame.
PAGE_SCRIPT = """
window.__frames = [];
window.__first = 0;
addEventListener('load', () => requestAnimationFrame(() => requestAnimationFrame(() => {
  window.__first = performance.now();
})));
(function tick(time) { window.__frames.push(time); requestAnimationFrame(tick); })(0);
"""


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
    """Chrome, driven through the DevTools protocol on a pipe."""

    def __init__(self, chrome, profile, headless):
        command_read, self.command_write = os.pipe()
        self.reply_read, reply_write = os.pipe()

        def connect_pipes():
            command = os.dup(command_read)
            reply = os.dup(reply_write)
            os.dup2(command, 3)
            os.dup2(reply, 4)

        arguments = [chrome, "--no-first-run", "--no-default-browser-check",
                     "--user-data-dir=" + str(profile), "--remote-debugging-pipe",
                     "--allow-file-access-from-files", "--hide-scrollbars",
                     "--disable-smooth-scrolling", "--disable-gpu-vsync",
                     "--disable-frame-rate-limit", "--force-device-scale-factor=1",
                     "--disable-background-timer-throttling", "--disable-renderer-backgrounding",
                     "--disable-backgrounding-occluded-windows",
                     "--window-size=%d,%d" % (WIDTH, HEIGHT), "about:blank"]
        if headless:
            # Headless Chrome draws in software unless it gets the GPU; ANGLE
            # on Vulkan is the GPU API of the native libraries.
            arguments[1:1] = ["--headless", "--enable-gpu", "--use-angle=vulkan",
                              "--enable-features=Vulkan", "--ignore-gpu-blocklist"]
        arguments[1:1] = os.environ.get("RAKIT_BENCH_CHROME_FLAGS", "").split()
        self.process = subprocess.Popen(arguments, close_fds=False, preexec_fn=connect_pipes,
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

    def send(self, method, params=None, browser=False):
        self.next_id += 1
        message = {"id": self.next_id, "method": method, "params": params or {}}
        if self.session is not None and not browser and not method.startswith("Target."):
            message["sessionId"] = self.session
        os.write(self.command_write, json.dumps(message).encode() + b"\0")
        while True:
            while b"\0" not in self.buffer:
                chunk = os.read(self.reply_read, 1 << 20)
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
        result = self.send("Runtime.evaluate", {"expression": expression, "returnByValue": True,
                                                "awaitPromise": True})
        return result.get("result", {}).get("value")

    def mouse(self, kind, x, y, delta_y=0.0):
        self.send("Input.dispatchMouseEvent", {"type": kind, "x": x, "y": y, "deltaX": 0,
                                               "deltaY": delta_y})

    def processes(self):
        return self.send("SystemInfo.getProcessInfo", browser=True)["processInfo"]

    def close(self):
        try:
            self.send("Browser.close", browser=True)
        except RuntimeError:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()


def pss_mb(pids):
    """Proportional resident memory (PSS) of the processes, from /proc."""
    total = 0
    for pid in pids:
        try:
            with open(f"/proc/{pid}/smaps_rollup", encoding="ascii") as rollup:
                for line in rollup:
                    if line.startswith("Pss:"):
                        total += int(line.split()[1])
        except OSError:
            pass
    return total / 1024.0


def chrome_pids(chrome):
    # The process list has the browser process too: count it once.
    return sorted({process["id"] for process in chrome.processes()} | {chrome.process.pid})


def renderer_cpu(chrome):
    return sum(process["cpuTime"] for process in chrome.processes()
               if process["type"] == "renderer")


def stats(values):
    if not values:
        return 0.0, 0.0
    values = sorted(values)
    return (values[int(0.5 * (len(values) - 1))], values[int(0.99 * (len(values) - 1))])


def stage(screen, folder):
    """Copies the Chrome form of a screen, the CSS files and the fonts."""
    for css in (SCREENS / "html").glob("*.css"):
        shutil.copy(css, folder)
    page = SCREENS / "chrome" / f"{screen}.html"
    if not page.exists():
        page = SCREENS / "html" / f"{screen}.html"
    shutil.copy(page, folder / f"{screen}.html")
    (folder / "fonts").mkdir()
    for font in ("NotoSans-Regular.ttf", "NotoSans-Bold.ttf"):
        shutil.copy(FONTS / font, folder / "fonts")
    return (folder / f"{screen}.html").as_uri()


def run_phase(chrome, seconds, frame_input):
    """Runs a phase for `seconds`; frame_input(n) gives the input of the n-th
    60 Hz frame time. Returns the frame times and the renderer CPU time."""
    chrome.evaluate("window.__frames.length = 0")
    cpu_start = renderer_cpu(chrome)
    start = time.perf_counter()
    frame = 0
    while True:
        due = start + frame * FRAME_SECONDS
        now = time.perf_counter()
        if now - start >= seconds:
            break
        if now < due:
            time.sleep(due - now)
        frame_input(frame)
        frame += 1
    cpu = renderer_cpu(chrome) - cpu_start
    times = chrome.evaluate("window.__frames.slice()")
    intervals = [later - earlier for earlier, later in zip(times, times[1:])]
    return intervals, cpu


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--screen", required=True, choices=sorted(PATHS))
    parser.add_argument("--frames", type=int, default=1000)
    parser.add_argument("--warmup", type=int, default=120)
    parser.add_argument("--window", action="store_true")
    parser.add_argument("--screenshot")
    options = parser.parse_args()
    chrome_path = find_chrome()
    if chrome_path is None:
        print("no Chrome found: set CHROME", file=sys.stderr)
        return 2
    # Chrome cannot read pages in some private temporary folders, so the
    # pages go to the build folder of the repository by default.
    work = Path(os.environ.get("RAKIT_BENCH_TEMP", HERE.parents[1] / "build"))
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="rakit-bench-chrome-", dir=work) as temp:
        temp = Path(temp)
        (temp / "page").mkdir()
        url = stage(options.screen, temp / "page")
        chrome = Chrome(chrome_path, temp / "profile", not options.window)
        try:
            chrome.send("Page.enable")
            chrome.send("Emulation.setDeviceMetricsOverride",
                        {"width": WIDTH, "height": HEIGHT, "deviceScaleFactor": 1, "mobile": False})
            chrome.send("Page.addScriptToEvaluateOnNewDocument", {"source": PAGE_SCRIPT})
            version = chrome.send("Browser.getVersion", browser=True)["product"]
            info = chrome.send("SystemInfo.getInfo", browser=True)
            gpu_device = (info.get("gpu", {}).get("devices") or [{}])[0]
            feature_status = info.get("gpu", {}).get("featureStatus", {})
            time.sleep(1.0)
            before = pss_mb(chrome_pids(chrome))
            chrome.send("Page.navigate", {"url": url})
            load_ms = 0.0
            deadline = time.perf_counter() + 120
            while load_ms == 0.0 and time.perf_counter() < deadline:
                time.sleep(0.05)
                load_ms = chrome.evaluate("window.__first || 0") or 0.0
            if options.screenshot:
                shot = chrome.send("Page.captureScreenshot", {"format": "png"})
                Path(options.screenshot).write_bytes(base64.b64decode(shot["data"]))
                return 0
            seconds = options.frames * FRAME_SECONDS
            warmup = options.warmup * FRAME_SECONDS
            chrome.mouse("mouseMoved", 4, 4)
            run_phase(chrome, warmup, lambda frame: None)
            idle, idle_cpu = run_phase(chrome, seconds, lambda frame: None)
            steady = pss_mb(chrome_pids(chrome))
            path = PATHS[options.screen]

            def hover(frame):
                if frame % FRAMES_PER_HOVER == 0:
                    x, y = path[(frame // FRAMES_PER_HOVER) % len(path)]
                    chrome.mouse("mouseMoved", x, y)

            run_phase(chrome, warmup, lambda frame: None)
            animate, animate_cpu = run_phase(chrome, seconds, hover)
            x, y = SCROLL_POINTS[options.screen]
            chrome.mouse("mouseMoved", x, y)

            def wheel(frame):
                down = (frame // FRAMES_PER_SCROLL_TURN) % 2 == 0
                chrome.mouse("mouseWheel", x, y, WHEEL_STEP if down else -WHEEL_STEP)

            run_phase(chrome, warmup, lambda frame: None)
            scroll, scroll_cpu = run_phase(chrome, seconds, wheel)
            end = pss_mb(chrome_pids(chrome))
        finally:
            chrome.close()
    result = {
        "library": "chrome", "version": version, "screen": options.screen,
        "gpu": gpu_device.get("deviceString", ""), "driver": gpu_device.get("driverVersion", ""),
        "gpu_api": "gpu compositing " + feature_status.get("gpu_compositing", "unknown") +
                   ", rasterization " + feature_status.get("rasterization", "unknown"),
        "present": "headless" if not options.window else "window, no vsync",
        "os": sys.platform, "frames": options.frames, "load_ms": round(load_ms, 3),
        "rss_before_mb": round(before, 2), "rss_steady_mb": round(steady, 2),
        "rss_end_mb": round(end, 2), "rss_peak_mb": round(max(steady, end), 2),
    }
    for name, intervals, cpu in (("idle", idle, idle_cpu), ("animate", animate, animate_cpu),
                                 ("scroll", scroll, scroll_cpu)):
        median, p99 = stats(intervals)
        mean_cpu = 1000.0 * cpu / max(1, len(intervals))
        result[name] = {"cpu_median_ms": round(mean_cpu, 4), "cpu_p99_ms": None,
                        "frame_median_ms": round(median, 4), "frame_p99_ms": round(p99, 4),
                        "frames": len(intervals)}
    print(json.dumps(result, separators=(",", ":")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
