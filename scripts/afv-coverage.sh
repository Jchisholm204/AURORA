#!/bin/sh
# afv-coverage.sh — basic gcov line-coverage estimate for common/src/afv.
#
# Usage: afv-coverage.sh <build-dir>
#
# Requires a build configured with -DBUILD_TESTING=ON -DAURORA_COVERAGE=ON
# (instrumentation is scoped to common/src/afv only; see the root
# CMakeLists.txt option). Runs the AFV ctest suite, then aggregates gcov
# "Lines executed" over the instrumented AFV objects.
#
# The red bug-ledger tests (ctests/afv, see docs/agent/ctest.md) are
# expected to fail; the run continues and their coverage still counts
# because every test exits normally (a CHECK failure is exit 1, not a
# crash — crashed processes never write .gcda).
set -eu

build=${1:?usage: afv-coverage.sh <build-dir>}
gcda_dir="$build/common/CMakeFiles/aroc.dir/src/afv"

if [ ! -d "$gcda_dir" ]; then
    echo "FAIL: no $gcda_dir — configure with -DAURORA_COVERAGE=ON?" >&2
    exit 2
fi

# Stale counters from earlier runs would inflate/merge into the estimate.
rm -f "$gcda_dir"/*.gcda

# Red tests fail by design; keep going regardless of the ctest result.
ctest --test-dir "$build" -L afv || true

# One gcov pass per instrumented object; aggregate the per-file summaries.
# gcov prints one "File '<path>'" section per TU source (including system
# headers inlined into the TU) plus a bare TU-total "Lines executed" line at
# the end. Count only sections belonging to common/src/afv: a "Lines
# executed" line ($2=executed:PCT, $4=total lines) directly after a File
# header. The bare totals never follow one, so they cannot double-count.
for f in "$gcda_dir"/*.gcda; do
    gcov -n "$f"
done | awk '
    /^File / {
        fname = $2
        gsub(/["\x27]/, "", fname)
        sub(/^.*\/common\/src\/afv\//, "common/src/afv/", fname)
        in_afv_header = (fname ~ /^common\/src\/afv\//)
        next
    }
    /^Lines executed:/ {
        if (in_afv_header) {
            pct = $2
            sub(/^executed:/, "", pct)
            sub(/%$/, "", pct)
            total = $4 + 0
            executed = (pct / 100) * total
            printf "  %-40s %6.1f%%  (%d/%d)\n", fname, pct, executed, total
            sum_executed += executed
            sum_total += total
        }
        in_afv_header = 0
        next
    }
    { in_afv_header = 0 }
    END {
        if (sum_total > 0) {
            printf "  %-40s %6.1f%%  (%d/%d)\n", "TOTAL (common/src/afv)",
                   sum_executed / sum_total * 100, sum_executed, sum_total
        } else {
            print "  no coverage data found" > "/dev/stderr"
            exit 1
        }
    }
'