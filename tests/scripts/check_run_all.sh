#!/bin/sh
# Tests benchmarks/comparison/run_all.py with fake runner programs that print
# a fixed result, so that the test needs no GPU and no real build.
#
#   sh tests/scripts/check_run_all.sh SOURCE_DIR
#
# Exit status: 0 if all cases pass, 1 if not.
set -u

if [ $# -ne 1 ]; then
    echo "usage: $0 SOURCE_DIR" >&2
    exit 2
fi
script="$(cd "$1" && pwd)/benchmarks/comparison/run_all.py"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT INT TERM
failures=0
mkdir -p "$work/bin"

# A runner that prints one result with the screen of its arguments.
cat >"$work/bin/rakit_bench_rakit" <<'END'
#!/bin/sh
phase='{"cpu_median_ms":0.1,"cpu_p99_ms":0.2,"frame_median_ms":1.0,"frame_p99_ms":2.0}'
echo "{\"library\":\"rakit\",\"version\":\"1\",\"screen\":\"$2\",\"gpu\":\"g\",\"driver\":\"d\",\"gpu_api\":\"vulkan\",\"present\":\"immediate\",\"os\":\"linux\",\"frames\":$6,\"load_ms\":30.0,\"rss_before_mb\":10.0,\"rss_steady_mb\":15.0,\"rss_end_mb\":15.0,\"rss_peak_mb\":17.0,\"idle\":$phase,\"animate\":$phase,\"scroll\":$phase}"
END
# A runner that fails.
printf '#!/bin/sh\necho "cannot load" >&2\nexit 1\n' >"$work/bin/rakit_bench_rmlui"
chmod +x "$work/bin/rakit_bench_rakit" "$work/bin/rakit_bench_rmlui"

# Runs the script and checks its exit status and that its output, or a file
# when given, has a text.
check() {
    description=$1
    expected_status=$2
    expected_text=$3
    file=$4
    shift 4
    output=$(python3 -B "$script" --out "$work/out" "$@" 2>&1)
    status=$?
    if [ -n "$file" ] && [ -f "$file" ]; then
        output=$(cat "$file")
    fi
    if [ "$status" -ne "$expected_status" ] || ! printf '%s' "$output" | grep -qF -- "$expected_text"; then
        echo "FAIL: $description (status $status)"
        printf '%s\n' "$output"
        failures=$((failures + 1))
    else
        echo "ok: $description"
    fi
}

check "runs that all give a result make a summary row with the peak" 0 \
    "| menu | rakit | 30.0 | 5.0 | 7.0 |" "$work/out/summary.md" \
    --bin "$work/bin" --runs 1 --frames 10 --warmup 1 --libraries rakit --screens menu
check "the summary comes again from stored runs" 0 "| menu | rakit | 30.0 | 5.0 | 7.0 |" "" \
    --summarize "$work/out/raw.jsonl"
rm -f "$work/out/summary.md"
check "a run that fails gives exit status 1" 1 "1 run(s) failed" "" \
    --bin "$work/bin" --runs 1 --frames 10 --warmup 1 --libraries rakit,rmlui --screens menu
check "a runner that is not there fails its run" 1 "cannot run" "" \
    --bin "$work/bin" --runs 1 --frames 10 --warmup 1 --libraries imgui --screens menu
check "an unknown library is a usage error" 2 "unknown library 'foo'" "" \
    --bin "$work/bin" --libraries foo
check "an unknown screen is a usage error" 2 "unknown screen 'big'" "" \
    --bin "$work/bin" --screens big
check "no runs is a usage error" 2 "--runs" "" --bin "$work/bin" --runs 0
check "no --bin and no --summarize is a usage error" 2 "give --bin or --summarize" ""

if [ "$failures" -ne 0 ]; then
    echo "$failures case(s) failed"
    exit 1
fi
echo "all cases passed"
