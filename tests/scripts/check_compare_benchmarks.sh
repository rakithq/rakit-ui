#!/bin/sh
# Tests scripts/compare-benchmarks.py with fake benchmark programs that print
# fixed results, so that the test needs no real build and no quiet machine.
#
#   sh tests/scripts/check_compare_benchmarks.sh SOURCE_DIR
#
# Exit status: 0 if all cases pass, 1 if not.
set -u

if [ $# -ne 1 ]; then
    echo "usage: $0 SOURCE_DIR" >&2
    exit 2
fi
script="$(cd "$1" && pwd)/scripts/compare-benchmarks.py"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT INT TERM
failures=0

# Writes a fake program $work/NAME that prints one benchmark line for each
# "name:median:allocations" argument.
fake() {
    name=$1
    shift
    {
        echo '#!/bin/sh'
        for entry in "$@"; do
            benchmark=${entry%%:*}
            rest=${entry#*:}
            median=${rest%%:*}
            allocations=${rest#*:}
            printf "echo '{\"benchmark\":\"%s\",\"median_ms\":%s,\"allocations\":%s}'\n" \
                "$benchmark" "$median" "$allocations"
        done
    } >"$work/$name"
    chmod +x "$work/$name"
}

# Runs the script on two fakes and checks its exit status and that its
# output has a text.
check() {
    description=$1
    expected_status=$2
    expected_text=$3
    shift 3
    output=$(python3 "$script" --rounds 2 "$@" 2>&1)
    status=$?
    if [ "$status" -ne "$expected_status" ] || ! printf '%s' "$output" | grep -qF -- "$expected_text"; then
        echo "FAIL: $description (status $status)"
        printf '%s\n' "$output"
        failures=$((failures + 1))
    else
        echo "ok: $description"
    fi
}

fake base "update_changed:1.00:0" "update_unchanged:0.002:0"
fake same "update_changed:1.05:0" "update_unchanged:0.002:0"
fake slower "update_changed:1.20:0" "update_unchanged:0.002:0"
fake tiny "update_changed:1.00:0" "update_unchanged:0.004:0"
fake allocating "update_changed:1.00:0" "update_unchanged:0.002:3"
fake added "update_changed:1.00:0" "update_unchanged:0.002:0" "parse:4.0:0"

check "a change within the limit passes" 0 "| ok |" "$work/base" "$work/same"
check "a benchmark more than 10% slower fails" 1 "slower than 1.10x" "$work/base" "$work/slower"
check "a short benchmark slower by less than the floor passes" 0 "+100.0%" "$work/base" "$work/tiny"
check "an allocation in a frame with no change fails" 1 "must be 0" "$work/base" "$work/allocating"
check "a benchmark that only the new build has is reported" 0 "| new |" "$work/base" "$work/added"
check "the table goes to the summary file" 0 "| ok |" "$work/base" "$work/same" --summary "$work/summary.md"
if ! grep -qF "C API benchmarks" "$work/summary.md"; then
    echo "FAIL: the summary file has no table"
    failures=$((failures + 1))
fi

if [ "$failures" -ne 0 ]; then
    echo "$failures case(s) failed"
    exit 1
fi
echo "all cases passed"
