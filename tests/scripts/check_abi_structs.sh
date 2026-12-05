#!/bin/sh
# Tests scripts/abi-structs.py with small ABI files in the abidw format, so
# that the test needs no libabigail.
#
#   sh tests/scripts/check_abi_structs.sh SOURCE_DIR
#
# Exit status: 0 if all cases pass, 1 if not.
set -u

if [ $# -ne 1 ]; then
    echo "usage: $0 SOURCE_DIR" >&2
    exit 2
fi
script="$1/scripts/abi-structs.py"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT INT TERM
failures=0

# Writes an ABI file with the types that the cases share and the given
# struct declarations.
#   write_abi FILE STRUCTS...
write_abi() {
    file=$1
    shift
    {
        echo "<abi-corpus version='2.4'><abi-instr address-size='64'>"
        echo "<type-decl name='unsigned int' size-in-bits='32' id='u32'/>"
        echo "<type-decl name='int' size-in-bits='32' id='i32'/>"
        echo "<typedef-decl name='uint32_t' type-id='u32' id='t-u32'/>"
        echo "<typedef-decl name='int32_t' type-id='i32' id='t-i32'/>"
        echo "<type-decl name='void' id='void'/>"
        echo "<pointer-type-def type-id='void' size-in-bits='64' id='void-ptr'/>"
        for struct in "$@"; do
            echo "$struct"
        done
        echo "</abi-instr></abi-corpus>"
    } >"$file"
}

# A struct with members given as "name:offset:type-id" words.
#   struct NAME MEMBERS...
struct() {
    name=$1
    shift
    printf "<class-decl name='%s' is-struct='yes' size-in-bits='256' id='s-%s'>" "$name" "$name"
    for member in "$@"; do
        member_name=${member%%:*}
        rest=${member#*:}
        offset=${rest%%:*}
        type=${rest#*:}
        printf "<data-member layout-offset-in-bits='%s'><var-decl name='%s' type-id='%s'/></data-member>" \
            "$offset" "$member_name" "$type"
    done
    echo "</class-decl>"
}

# Runs the script and checks its exit status and, optionally, that its output
# contains a text.
#   expect NAME STATUS TEXT ARGUMENTS...
expect() {
    name=$1
    expected=$2
    text=$3
    shift 3
    python3 "$script" "$@" >"$work/output" 2>&1
    status=$?
    if [ "$status" -ne "$expected" ]; then
        echo "FAILED: $name: exit status $status, expected $expected" >&2
        sed 's/^/    /' "$work/output" >&2
        failures=$((failures + 1))
    elif [ -n "$text" ] && ! grep -qF -- "$text" "$work/output"; then
        echo "FAILED: $name: the output has no '$text'" >&2
        sed 's/^/    /' "$work/output" >&2
        failures=$((failures + 1))
    fi
}

desc_v1=$(struct desc struct_size:0:t-u32 version:32:t-u32 data:64:void-ptr)
frozen=$(struct frozen first:0:void-ptr second:64:void-ptr)
write_abi "$work/old.abi" "$desc_v1" "$frozen"

write_abi "$work/same.abi" "$desc_v1" "$frozen"
expect "the same structs pass" 0 "" check "$work/old.abi" "$work/same.abi"

write_abi "$work/appended.abi" \
    "$(struct desc struct_size:0:t-u32 version:32:t-u32 data:64:void-ptr more:128:void-ptr)" \
    "$frozen"
expect "a member added at the end passes" 0 "" check "$work/old.abi" "$work/appended.abi"

write_abi "$work/retyped.abi" \
    "$(struct desc struct_size:0:t-u32 version:32:t-i32 data:64:void-ptr more:128:void-ptr)" \
    "$frozen"
expect "a member with a new type fails" 1 "desc" check "$work/old.abi" "$work/retyped.abi"

write_abi "$work/renamed.abi" \
    "$(struct desc struct_size:0:t-u32 revision:32:t-u32 data:64:void-ptr)" "$frozen"
expect "a renamed member fails" 1 "desc" check "$work/old.abi" "$work/renamed.abi"

write_abi "$work/moved.abi" \
    "$(struct desc struct_size:0:t-u32 version:64:t-u32 data:128:void-ptr)" "$frozen"
expect "a moved member fails" 1 "desc" check "$work/old.abi" "$work/moved.abi"

write_abi "$work/removed.abi" "$(struct desc struct_size:0:t-u32 version:32:t-u32)" "$frozen"
expect "a removed member fails" 1 "desc" check "$work/old.abi" "$work/removed.abi"

write_abi "$work/gone.abi" "$frozen"
expect "a removed struct fails" 1 "desc" check "$work/old.abi" "$work/gone.abi"

expect "the suppressions name each struct that starts with struct_size" 0 \
    "name_regexp = ^(desc)\$" suppressions "$work/old.abi"
python3 "$script" suppressions "$work/old.abi" >"$work/suppressions" 2>&1
if grep -q frozen "$work/suppressions"; then
    echo "FAILED: the suppressions name a struct with no struct_size" >&2
    failures=$((failures + 1))
fi

write_abi "$work/none.abi" "$frozen"
expect "with no struct that can grow, the suppressions are empty" 0 "" \
    suppressions "$work/none.abi"
if [ -s "$work/output" ]; then
    echo "FAILED: the suppressions are not empty" >&2
    failures=$((failures + 1))
fi

expect "the script needs a command" 2 ""

if [ "$failures" -ne 0 ]; then
    echo "$failures cases failed" >&2
    exit 1
fi
echo "all cases passed"
