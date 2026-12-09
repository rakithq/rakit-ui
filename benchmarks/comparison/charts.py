#!/usr/bin/env python3
"""Draws the charts of a run_all.py summary as SVG files.

    charts.py SUMMARY.jsonl OUT_DIR [--title TEXT]

Writes OUT_DIR/cpu.svg (library CPU time per frame, median, on a log
scale), OUT_DIR/frame.svg (full frame time, median), OUT_DIR/load.svg and
OUT_DIR/memory.svg. Convert them to PNG with, for example,
`rsvg-convert -o cpu.png cpu.svg`.
"""

import argparse
import json
import math
from pathlib import Path

LIBRARIES = ["rakit", "rmlui", "chrome", "cef", "imgui"]
NAMES = {"rakit": "Rakit UI", "rmlui": "RmlUi", "chrome": "Chrome", "cef": "CEF",
         "imgui": "Dear ImGui (reference)"}
COLORS = {"rakit": "#f97316", "rmlui": "#3b82f6", "chrome": "#22c55e", "cef": "#14b8a6",
          "imgui": "#94a3b8"}
SCREENS = ["menu", "settings", "list", "nested"]
PHASES = ["idle", "animate", "scroll"]
FONT = "font-family='Noto Sans, DejaVu Sans, sans-serif'"


def escape(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def bar_chart(title, unit, groups, libraries, values, log):
    """groups: labels of the bar groups; values[(group, library)] = number."""
    row = 16
    group_gap = 14
    left, right, top = 170, 120, 70
    width = 1100
    plot = width - left - right
    height = top + len(groups) * (len(libraries) * row + group_gap) + 60
    numbers = [value for value in values.values() if value and value > 0]
    high = max(numbers) if numbers else 1.0
    low = min(numbers) if numbers else 1.0
    if log:
        low_exp = math.floor(math.log10(low))
        high_exp = math.ceil(math.log10(high))
        if high_exp == low_exp:
            high_exp += 1

        def scale(value):
            return plot * (math.log10(max(value, 10 ** low_exp)) - low_exp) / (high_exp - low_exp)

        ticks = [10 ** exponent for exponent in range(low_exp, high_exp + 1)]
    else:
        step = 10 ** math.floor(math.log10(high))
        top_tick = math.ceil(high / step) * step

        def scale(value):
            return plot * value / top_tick

        ticks = [step * index for index in range(int(round(top_tick / step)) + 1)]
    out = [f"<svg xmlns='http://www.w3.org/2000/svg' width='{width}' height='{height}' {FONT}>",
           f"<rect width='{width}' height='{height}' fill='#0b1220'/>",
           f"<text x='24' y='36' font-size='22' font-weight='bold' fill='#f8fafc'>"
           f"{escape(title)}</text>"]
    axis_y = height - 50
    for tick in ticks:
        x = left + scale(tick)
        out.append(f"<line x1='{x:.1f}' y1='{top - 10}' x2='{x:.1f}' y2='{axis_y}' "
                   f"stroke='#1e293b'/>")
        label = f"{tick:g}"
        out.append(f"<text x='{x:.1f}' y='{axis_y + 18}' font-size='12' fill='#94a3b8' "
                   f"text-anchor='middle'>{label}</text>")
    out.append(f"<text x='{left + plot / 2:.1f}' y='{axis_y + 38}' font-size='13' "
               f"fill='#94a3b8' text-anchor='middle'>{escape(unit)}"
               f"{' (log scale)' if log else ''}</text>")
    y = top
    for group in groups:
        out.append(f"<text x='{left - 12}' y='{y + len(libraries) * row / 2 + 4:.1f}' "
                   f"font-size='14' fill='#e5e7eb' text-anchor='end'>{escape(group)}</text>")
        for library in libraries:
            value = values.get((group, library))
            if value is not None and value > 0:
                bar = max(1.0, scale(value))
                out.append(f"<rect x='{left}' y='{y + 2}' width='{bar:.1f}' height='{row - 4}' "
                           f"rx='2' fill='{COLORS[library]}'/>")
                out.append(f"<text x='{left + bar + 6:.1f}' y='{y + row - 4}' font-size='11' "
                           f"fill='#cbd5e1'>{value:.3g}</text>")
            else:
                out.append(f"<text x='{left + 6}' y='{y + row - 4}' font-size='11' "
                           f"fill='#64748b'>n/a</text>")
            y += row
        y += group_gap
    legend_x = left
    for library in libraries:
        out.append(f"<rect x='{legend_x}' y='48' width='12' height='12' rx='2' "
                   f"fill='{COLORS[library]}'/>")
        out.append(f"<text x='{legend_x + 18}' y='59' font-size='13' fill='#e5e7eb'>"
                   f"{escape(NAMES[library])}</text>")
        legend_x += 30 + 8 * len(NAMES[library])
    out.append("</svg>")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("summary", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--title", default="")
    options = parser.parse_args()
    rows = [json.loads(line) for line in options.summary.read_text().splitlines() if line]
    libraries = [library for library in LIBRARIES if any(r["library"] == library for r in rows)]
    found = {(r["screen"], r["library"]): r for r in rows}
    options.out.mkdir(parents=True, exist_ok=True)
    suffix = f" ({options.title})" if options.title else ""
    groups = [f"{screen} {phase}" for screen in SCREENS for phase in PHASES]

    def phase_values(key):
        values = {}
        for screen in SCREENS:
            for phase in PHASES:
                for library in libraries:
                    row = found.get((screen, library))
                    if row is not None:
                        values[(f"{screen} {phase}", library)] = row[phase][key]
        return values

    (options.out / "cpu.svg").write_text(bar_chart(
        "Library CPU time per frame, median" + suffix, "ms", groups, libraries,
        phase_values("cpu_median_ms"), True))
    (options.out / "frame.svg").write_text(bar_chart(
        "Full frame time, median (vsync off)" + suffix, "ms", groups, libraries,
        phase_values("frame_median_ms"), True))
    load = {(screen, library): found[(screen, library)]["load_ms"]
            for screen in SCREENS for library in libraries if (screen, library) in found}
    (options.out / "load.svg").write_text(bar_chart(
        "Load time to the first frame" + suffix, "ms", SCREENS, libraries, load, True))
    memory = {(screen, library): found[(screen, library)]["memory_mb"]
              for screen in SCREENS for library in libraries if (screen, library) in found}
    (options.out / "memory.svg").write_text(bar_chart(
        "Memory for the screen (resident, after the load)" + suffix, "MB", SCREENS, libraries,
        memory, True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
