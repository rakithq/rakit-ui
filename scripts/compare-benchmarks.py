#!/usr/bin/env python3
"""Compares the C API benchmarks of two builds on the same machine.

    scripts/compare-benchmarks.py BASE NEW [--rounds N] [--limit FACTOR]
                                  [--floor MS] [--summary FILE]

BASE and NEW are rakit_ui_benchmarks programs: for example the base commit
of a pull request and the pull request. The script runs them in turns, N
rounds each, so that a change in the speed of the machine hits both. For
each benchmark it takes the median of the round medians of each program.
A benchmark fails when NEW is more than FACTOR times BASE and also more than
MS milliseconds slower: the floor keeps the noise of very short benchmarks
out. A benchmark that only NEW has is reported, not compared.

It prints a Markdown table, and appends it to FILE when given (for example
$GITHUB_STEP_SUMMARY), so that a review can read it.

Exit status: 0 when no benchmark is slower than the limit, 1 when one is,
2 on a usage or tool error.
"""

import argparse
import json
import statistics
import subprocess
import sys


def run(program):
    done = subprocess.run([program], capture_output=True, text=True, timeout=3600)
    if done.returncode != 0:
        print(f"{program} failed ({done.returncode}): {done.stderr[-2000:]}", file=sys.stderr)
        sys.exit(2)
    results = {}
    for line in done.stdout.splitlines():
        if line.startswith("{"):
            result = json.loads(line)
            results[result["benchmark"]] = result
    return results


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("base")
    parser.add_argument("new")
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--limit", type=float, default=1.10)
    parser.add_argument("--floor", type=float, default=0.01)
    parser.add_argument("--summary")
    options = parser.parse_args()
    base_medians = {}
    new_medians = {}
    new_allocations = {}
    for _ in range(options.rounds):
        for program, medians in ((options.base, base_medians), (options.new, new_medians)):
            for name, result in run(program).items():
                medians.setdefault(name, []).append(result["median_ms"])
                if program == options.new:
                    new_allocations[name] = result["allocations"]
    lines = ["| Benchmark | Base ms | New ms | Change | Result |",
             "| --- | ---: | ---: | ---: | --- |"]
    failed = False
    for name, values in new_medians.items():
        new = statistics.median(values)
        if name not in base_medians:
            lines.append(f"| `{name}` | | {new:.4f} | | new |")
            continue
        base = statistics.median(base_medians[name])
        change = (new / base - 1.0) * 100.0 if base > 0 else 0.0
        slower = new > base * options.limit and new - base > options.floor
        failed = failed or slower
        verdict = f"slower than {options.limit:.2f}x" if slower else "ok"
        lines.append(f"| `{name}` | {base:.4f} | {new:.4f} | {change:+.1f}% | {verdict} |")
    # The milestone 1 target of no allocation in a frame with no change.
    if new_allocations.get("update_unchanged", 0) != 0:
        failed = True
        lines.append(f"| `update_unchanged` allocations | | "
                     f"{new_allocations['update_unchanged']} | | must be 0 |")
    table = "\n".join(lines) + "\n"
    print(table)
    if options.summary:
        with open(options.summary, "a", encoding="utf-8") as summary:
            summary.write(f"### C API benchmarks ({options.rounds} rounds, limit "
                          f"{options.limit:.2f}x)\n\n{table}\n")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
