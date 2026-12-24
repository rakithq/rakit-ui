#!/usr/bin/env python3
"""Records screenshots of browser fixtures from headless Chrome.

For each tests/browser/NAME.html, it writes tests/browser/NAME.chrome.pgm: a
gray image of the window, 400 x 140 px, as a binary PGM file. The image test
of the C API draws the same fixture with the library and compares the pixels
of the text with this file. Fixtures for this script use gray colors only, so
one gray channel holds the image.

    scripts/record-browser-images.py NAME[@SCALE]...

With @SCALE (for example shape_edges@1.5), Chrome draws the window with
SCALE device pixels in one CSS pixel, and the script writes
NAME@SCALE.chrome.pgm (SCALE in its shortest form, for example 2 for 2.0;
no @SCALE for 1) with 400 x 140 px multiplied by SCALE, rounded.

Run it again after a change to a fixture, and commit the .chrome.pgm files
with it. CI does not run Chrome.

Needs: Python 3 (standard library only) and Chrome or Chromium. Set CHROME to
its path when it is not chromium, chromium-browser, google-chrome or
google-chrome-stable in PATH.

Exit status: 0 on success, 1 when Chrome gives no image for a fixture, 2 on a
usage or tool error.
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

WIDTH = 400
HEIGHT = 140


def find_chrome():
    chrome = os.environ.get("CHROME")
    if chrome:
        return chrome
    for name in ("chromium", "chromium-browser", "google-chrome", "google-chrome-stable"):
        if shutil.which(name):
            return name
    return None


def paeth(left, up, up_left):
    estimate = left + up - up_left
    to_left = abs(estimate - left)
    to_up = abs(estimate - up)
    to_up_left = abs(estimate - up_left)
    if to_left <= to_up and to_left <= to_up_left:
        return left
    return up if to_up <= to_up_left else up_left


def read_png(path):
    """Gives (width, height, gray bytes) of an 8-bit RGB or RGBA PNG file."""
    with open(path, "rb") as file:
        data = file.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG file")
    position = 8
    header = None
    compressed = bytearray()
    while position < len(data):
        (length,) = struct.unpack(">I", data[position : position + 4])
        kind = data[position + 4 : position + 8]
        body = data[position + 8 : position + 8 + length]
        position += 12 + length
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            compressed += body
        elif kind == b"IEND":
            break
    if header is None:
        raise ValueError("no IHDR chunk")
    width, height, depth, color_type, _, _, interlace = header
    channels = {2: 3, 6: 4}.get(color_type)
    if depth != 8 or channels is None or interlace != 0:
        raise ValueError("only 8-bit RGB or RGBA PNG files with no interlace")
    raw = zlib.decompress(bytes(compressed))
    stride = width * channels
    previous = bytearray(stride)
    gray = bytearray()
    for row in range(height):
        start = row * (stride + 1)
        kind = raw[start]
        line = bytearray(raw[start + 1 : start + 1 + stride])
        for index in range(stride):
            left = line[index - channels] if index >= channels else 0
            up = previous[index]
            up_left = previous[index - channels] if index >= channels else 0
            if kind == 1:
                line[index] = (line[index] + left) & 0xFF
            elif kind == 2:
                line[index] = (line[index] + up) & 0xFF
            elif kind == 3:
                line[index] = (line[index] + ((left + up) >> 1)) & 0xFF
            elif kind == 4:
                line[index] = (line[index] + paeth(left, up, up_left)) & 0xFF
        for index in range(0, stride, channels):
            red, green, blue = line[index], line[index + 1], line[index + 2]
            gray.append((red + green + blue + 1) // 3)
        previous = line
    return width, height, bytes(gray)


def main(names):
    if not names:
        print("usage: record-browser-images.py NAME[@SCALE]...", file=sys.stderr)
        return 2
    chrome = find_chrome()
    if chrome is None:
        print("record-browser-images: Chrome not found; set CHROME to its path", file=sys.stderr)
        return 2
    root = subprocess.run(
        ["git", "rev-parse", "--show-toplevel"], capture_output=True, text=True, check=True
    ).stdout.strip()
    folder = os.path.join(root, "tests", "browser")
    status = 0
    with tempfile.TemporaryDirectory() as work:
        # The copy is in a new folder with the style sheets, the fonts and the
        # images of the fixtures, so that its relative links still work.
        page = os.path.join(work, "page")
        os.mkdir(page)
        for entry in os.listdir(folder):
            if entry.endswith(".css"):
                shutil.copy(os.path.join(folder, entry), page)
        for kind in ("fonts", "images"):
            shutil.copytree(os.path.join(folder, kind), os.path.join(page, kind))
        for argument in names:
            name, _, scale_text = argument.partition("@")
            try:
                scale = float(scale_text) if scale_text else 1.0
            except ValueError:
                scale = 0.0
            if not scale > 0.0:
                print(f"record-browser-images: bad scale in {argument}", file=sys.stderr)
                return 2
            source = os.path.join(folder, name + ".html")
            if not os.path.isfile(source):
                print(f"record-browser-images: no fixture {name}.html", file=sys.stderr)
                return 2
            shutil.copy(source, page)
            shot = os.path.join(work, "shot.png")
            if os.path.exists(shot):
                os.remove(shot)
            # The fonts load from file URLs, and the virtual time budget lets
            # Chrome finish their load before the screenshot.
            command = [
                chrome, "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
                "--allow-file-access-from-files", "--virtual-time-budget=10000",
                f"--window-size={WIDTH},{HEIGHT}", f"--force-device-scale-factor={scale:g}",
                "--user-data-dir=" + os.path.join(work, "profile"),
                "--screenshot=" + shot, "file://" + os.path.join(page, name + ".html"),
            ]
            if subprocess.run(command, capture_output=True).returncode != 0:
                print(f"record-browser-images: Chrome failed for {name}.html", file=sys.stderr)
                return 2
            if not os.path.isfile(shot):
                print(f"record-browser-images: Chrome gave no image for {name}.html",
                      file=sys.stderr)
                status = 1
                continue
            width, height, gray = read_png(shot)
            if (width, height) != (round(WIDTH * scale), round(HEIGHT * scale)):
                print(f"record-browser-images: the image of {name}.html is {width} x {height} px",
                      file=sys.stderr)
                status = 1
                continue
            # The image test names the file with the shortest form of the
            # scale (2, not 2.0) and with no scale at 1.
            output = name if scale == 1.0 else f"{name}@{scale:g}"
            with open(os.path.join(folder, output + ".chrome.pgm"), "wb") as file:
                file.write(b"P5\n%d %d\n255\n" % (width, height))
                file.write(gray)
            print(f"recorded {output}.chrome.pgm")
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
