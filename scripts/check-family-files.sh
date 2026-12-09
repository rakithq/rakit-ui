#!/bin/sh
# Compares the family files of this library with a checkout of the template
# (docs/adr/0004-family-files-copied-into-each-library.md).
#
#   scripts/check-family-files.sh TEMPLATE
#
# TEMPLATE is a folder with a checkout of rakit-template. The list of family
# files is scripts/family-files.txt of the template, so a new family file of
# the template shows as missing here. For each file that is not the same, the
# script prints "different: PATH" or "missing: PATH". To fix a difference,
# copy the file of the template, or put the change into the template first.
#
# Exit status: 0 when all family files are the same, 1 when not, 2 on a
# usage error.
set -eu

if [ $# -ne 1 ]; then
    echo "usage: $0 TEMPLATE" >&2
    exit 2
fi
template=$1
list="$template/scripts/family-files.txt"
if [ ! -f "$list" ]; then
    echo "check-family-files: no $list" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)

differences=0
while IFS= read -r path || [ -n "$path" ]; do
    case "$path" in
        "" | "#"*) continue ;;
    esac
    if [ ! -f "$root/$path" ]; then
        echo "missing: $path"
        differences=$((differences + 1))
    elif [ ! -f "$template/$path" ] || ! cmp -s "$template/$path" "$root/$path"; then
        echo "different: $path"
        differences=$((differences + 1))
    fi
done <"$list"

if [ "$differences" -ne 0 ]; then
    echo "check-family-files: $differences family file(s) are not the same as in the template" >&2
    exit 1
fi
echo "check-family-files: all family files are the same as in the template"
