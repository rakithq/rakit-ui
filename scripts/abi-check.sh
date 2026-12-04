#!/bin/sh
# Compares the ABI of the shared libraries at BASE_REF with the working tree.
#
#   scripts/abi-check.sh BASE_REF
#
# Builds both with the "abi" CMake preset, installs them, and runs abidiff
# (libabigail) on each shared library, limited to the public headers.
#
# Exit status: 0 if the only changes are additions, 1 if any other change is
# found (a removed or changed function, a changed struct), 2 on a usage or
# tool error. Set RAKIT_ABI_ALLOW_BREAK=1 to report a breaking change without
# failing, for a planned break.
#
# Needs: git, cmake, ninja, a C++ compiler, abidiff. Linux only.
set -eu

if [ $# -ne 1 ]; then
    echo "usage: $0 BASE_REF" >&2
    exit 2
fi
base_ref=$1

for tool in git cmake abidiff; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "abi-check: '$tool' not found" >&2
        exit 2
    fi
done

root=$(git rev-parse --show-toplevel)
work=$(mktemp -d)
cleanup() {
    git -C "$root" worktree remove --force "$work/base" >/dev/null 2>&1 || true
    rm -rf "$work"
}
trap cleanup EXIT INT TERM

build_and_install() { # source_dir install_dir
    cmake --preset abi -S "$1" -B "$work/build-$(basename "$2")" -DCMAKE_INSTALL_PREFIX="$2" \
        >"$work/configure-$(basename "$2").log" 2>&1 ||
        { cat "$work/configure-$(basename "$2").log" >&2; return 1; }
    cmake --build "$work/build-$(basename "$2")" >/dev/null
    cmake --install "$work/build-$(basename "$2")" >/dev/null
}

if ! git -C "$root" worktree add --detach "$work/base" "$base_ref" >/dev/null 2>&1; then
    echo "abi-check: cannot check out '$base_ref'" >&2
    exit 2
fi

if ! grep -q '"name": "abi"' "$work/base/CMakePresets.json" 2>/dev/null; then
    echo "abi-check: '$base_ref' has no 'abi' preset, so there is no ABI baseline. Nothing to compare."
    exit 0
fi

echo "abi-check: building base ($base_ref)"
build_and_install "$work/base" "$work/old" || exit 2
echo "abi-check: building working tree"
build_and_install "$root" "$work/new" || exit 2

libs=$(cd "$work/new" && find . -name 'lib*.so' | sort)
if [ -z "$libs" ]; then
    echo "abi-check: no shared library was installed" >&2
    exit 2
fi

status=0
for lib in $libs; do
    if [ ! -e "$work/old/$lib" ]; then
        echo "abi-check: $lib is new; nothing to compare"
        continue
    fi
    echo "abi-check: comparing $lib"
    # Full report, for the log. Added functions and types are listed here.
    abidiff --headers-dir1 "$work/old/include" --headers-dir2 "$work/new/include" \
        "$work/old/$lib" "$work/new/$lib" || true
    # Decision: any change other than an addition breaks existing hosts.
    set +e
    abidiff --no-added-syms --headers-dir1 "$work/old/include" \
        --headers-dir2 "$work/new/include" "$work/old/$lib" "$work/new/$lib" >/dev/null
    result=$?
    set -e
    # abidiff status bits: 1 = error, 2 = usage error, 4 = ABI change,
    # 8 = incompatible ABI change.
    if [ $((result & 3)) -ne 0 ]; then
        echo "abi-check: abidiff failed on $lib (status $result)" >&2
        exit 2
    fi
    if [ $((result & 12)) -ne 0 ]; then
        echo "abi-check: BREAKING ABI change in $lib (a change other than an addition)" >&2
        status=1
    else
        echo "abi-check: no breaking ABI change in $lib"
    fi
done

if [ $status -ne 0 ] && [ "${RAKIT_ABI_ALLOW_BREAK:-0}" = "1" ]; then
    echo "abi-check: breaking change allowed (RAKIT_ABI_ALLOW_BREAK=1)"
    status=0
fi
exit $status
