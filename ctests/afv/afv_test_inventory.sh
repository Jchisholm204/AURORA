#!/bin/sh
# afv_test_inventory.sh — drift guard for the AFV CTest registration.
# Usage: afv_test_inventory.sh <expected-file> <binary>...
#
# CppUTest already fails when a -st filter matches no test, so a name in the
# CMake list missing from a binary fails loudly on its own. This script
# covers the reverse direction: a TEST_C that exists in a binary but was
# never registered with add_test() would silently never run.
#
# Checks:
#   1. every test a binary reports (-ll: "<group>.<name>.<file>.<line>")
#      must start with an expected "<group>.<name>" from <expected-file>
#   2. every expected name must be reported by at least one binary
# Any mismatch exits non-zero and prints the offending names.
set -eu

expected_file="$1"
shift
if [ "$#" -lt 1 ]; then
    echo "usage: $0 <expected-file> <binary>..." >&2
    exit 2
fi

workdir=$(mktemp -d)
trap 'rm -rf "$workdir"' EXIT

sed -e 's/\r$//' -e '/^$/d' "$expected_file" | sort -u > "$workdir/expected"

reported="$workdir/reported"
: > "$reported"

status=0
for bin in "$@"; do
    if [ ! -x "$bin" ]; then
        echo "FAIL: not executable: $bin" >&2
        status=1
        continue
    fi
    listed="$workdir/listed.$$"
    if ! "$bin" -ll > "$listed"; then
        echo "FAIL: $bin -ll exited non-zero" >&2
        status=1
        rm -f "$listed"
        continue
    fi

    # 1) every reported test must match an expected name
    while IFS= read -r loc; do
        [ -n "$loc" ] || continue
        matched=0
        while IFS= read -r name; do
            case "$loc" in
                "$name".*) matched=1; break ;;
            esac
        done < "$workdir/expected"
        if [ "$matched" -eq 0 ]; then
            echo "FAIL: $bin reports unregistered test: $loc" >&2
            status=1
        fi
    done < "$listed"

    # 2) record expected names this binary reports
    while IFS= read -r name; do
        if grep -q "^$name\." "$listed"; then
            echo "$name" >> "$reported"
        fi
    done < "$workdir/expected"

    rm -f "$listed"
done

sort -u "$reported" -o "$reported.sorted"
if ! diff -u "$workdir/expected" "$reported.sorted"; then
    echo "FAIL: CppUTest test list does not match the CTest registration" \
         "(- = registered but never runs, + = unregistered)" >&2
    status=1
fi

exit "$status"