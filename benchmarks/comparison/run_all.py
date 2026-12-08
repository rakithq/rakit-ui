#!/usr/bin/env python3
"""Runs the comparison benchmark for each library and screen several times,
and writes the raw results and a summary table.

    run_all.py --bin BUILD/benchmarks [--runs 3] [--out DIR]
               [--libraries rakit,rmlui,chrome,cef,imgui] [--screens menu,settings,list,nested]

BUILD/benchmarks is the folder of the runner programs. Each run is a new
process. The summary takes the median of the runs for each number. Close
other programs first: the machine must be quiet.

Writes DIR/raw.jsonl (one line for each run) and DIR/summary.jsonl and
DIR/summary.md (one row for each library and screen).
"""

import argparse
import json
import statistics
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
NATIVE = {"rakit": "html", "rmlui": "rmlui", "imgui": "imgui", "cef": "cef"}
PHASES = ("idle", "animate", "scroll")


def run_one(library, screen, binary_folder, frames):
    if library == "chrome":
        command = [sys.executable, str(HERE / "chrome_runner.py"), "--screen", screen,
                   "--frames", str(frames)]
    else:
        exe = binary_folder / f"rakit_bench_{library}"
        if not exe.exists():
            exe = exe.with_suffix(".exe")
        command = [str(exe), "--screen", screen, "--folder",
                   str(binary_folder / "screens" / NATIVE[library]), "--frames", str(frames)]
    done = subprocess.run(command, capture_output=True, text=True, timeout=1800,
                          cwd=binary_folder)
    lines = [line for line in done.stdout.splitlines() if line.startswith("{")]
    if done.returncode != 0 or not lines:
        print(f"{library} {screen} failed ({done.returncode}): {done.stderr[-500:]}",
              file=sys.stderr)
        return None
    return json.loads(lines[-1])


def median_of(results, key):
    values = [result[key] for result in results if result.get(key) is not None]
    return round(statistics.median(values), 4) if values else None


def summarize(results):
    first = results[0]
    summary = {key: first[key] for key in ("library", "version", "screen", "gpu", "driver",
                                            "gpu_api", "present", "os", "frames")}
    summary["runs"] = len(results)
    for key in ("load_ms", "rss_before_mb", "rss_steady_mb", "rss_peak_mb"):
        summary[key] = median_of(results, key)
    summary["memory_mb"] = median_of(
        [{"m": r["rss_steady_mb"] - r["rss_before_mb"]} for r in results], "m")
    for phase in PHASES:
        summary[phase] = {key: median_of([r[phase] for r in results], key)
                          for key in ("cpu_median_ms", "cpu_p99_ms", "frame_median_ms",
                                      "frame_p99_ms")}
    return summary


def number(value, digits=2):
    return "n/a" if value is None else f"{value:.{digits}f}"


def table(summaries):
    lines = ["| Screen | Library | Load ms | Memory MB | Idle CPU ms | Animate CPU ms | "
             "Scroll CPU ms | Idle frame ms | Animate frame ms | Scroll frame ms |",
             "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for summary in summaries:
        cells = [summary["screen"], summary["library"], number(summary["load_ms"], 1),
                 number(summary["memory_mb"], 1)]
        for phase in PHASES:
            cells.append(f"{number(summary[phase]['cpu_median_ms'], 3)} / "
                         f"{number(summary[phase]['cpu_p99_ms'], 3)}")
        for phase in PHASES:
            cells.append(f"{number(summary[phase]['frame_median_ms'])} / "
                         f"{number(summary[phase]['frame_p99_ms'])}")
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True, type=Path)
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--frames", type=int, default=1000)
    parser.add_argument("--out", type=Path, default=Path("bench-results"))
    parser.add_argument("--libraries", default="rakit,rmlui,chrome,imgui")
    parser.add_argument("--screens", default="menu,settings,list,nested")
    options = parser.parse_args()
    options.out.mkdir(parents=True, exist_ok=True)
    binary_folder = options.bin.resolve()
    summaries = []
    with open(options.out / "raw.jsonl", "w", encoding="utf-8") as raw:
        for screen in options.screens.split(","):
            for library in options.libraries.split(","):
                results = []
                for run in range(options.runs):
                    print(f"{screen} {library} run {run + 1}/{options.runs}", file=sys.stderr)
                    result = run_one(library, screen, binary_folder, options.frames)
                    if result is not None:
                        raw.write(json.dumps(result) + "\n")
                        raw.flush()
                        results.append(result)
                    # A short rest, so that one run does not heat the next.
                    time.sleep(2)
                if results:
                    summaries.append(summarize(results))
    with open(options.out / "summary.jsonl", "w", encoding="utf-8") as out:
        for summary in summaries:
            out.write(json.dumps(summary) + "\n")
    (options.out / "summary.md").write_text(table(summaries), encoding="utf-8")
    print(table(summaries))
    return 0


if __name__ == "__main__":
    sys.exit(main())
