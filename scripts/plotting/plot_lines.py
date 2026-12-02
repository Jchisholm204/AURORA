#!/usr/bin/env python3
"""Line plots comparing how applications behave over a continuous axis.

Two kinds of figure share this script:

  * LIKWID timelines   x is elapsed time, y is one hardware statistic
  * reuse distance     x is log2(references since last access)
  * MPI callsites      x is the callsite rank, y the cumulative MPI time

Each figure takes the application list below and draws one line per
application pass. Keep the list short (one or two benchmarks) so the legend
stays readable; bar charts are the better fit for the full matrix.
"""

import os
import sys

from profile_data import (OUTPUT_DIR, STATISTICS, apply_publication_styles,
                          dr_reuse_table, ensure_output, likwid_timeline_table,
                          line_chart, mpip_callsite_table, ylabel)

# Applications to compare, in legend order
APPS = [
    "heatdis_orig", "heatdis_aurora",
    "lulesh_orig", "lulesh_aurora",
]

# LIKWID statistics shown over time
TIMELINES = ["cpi", "memory_bandwidth", "flops_dp", "cache_miss_ratio"]


def main():
    ensure_output()
    apply_publication_styles()
    written = 0

    for statistic in TIMELINES:
        spec = STATISTICS[statistic]
        table = likwid_timeline_table(APPS, statistic)
        path = os.path.join(OUTPUT_DIR, f"line_{statistic}.png")
        if line_chart(table, path, "elapsed", "Elapsed time (s)", ylabel(spec),
                      f"{spec['label']} over time"):
            written += 1

    if line_chart(dr_reuse_table(APPS),
                  os.path.join(OUTPUT_DIR, "line_reuse_distance.png"),
                  "distance", "log2(memory references since last access)",
                  "Cumulative fraction", "Reuse distance", ylim=(0, 1.02),
                  step=True):
        written += 1

    if line_chart(mpip_callsite_table(APPS),
                  os.path.join(OUTPUT_DIR, "line_mpi_callsite_concentration.png"),
                  "position", "MPI callsite (ranked by time)",
                  "Cumulative share of MPI time", "MPI callsite concentration",
                  ylim=(0, 1.02), step=True):
        written += 1

    if not written:
        print("No line plots written; run the collection scripts first",
              file=sys.stderr)
        return 1
    print(f"Wrote {written} line plots to {OUTPUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
