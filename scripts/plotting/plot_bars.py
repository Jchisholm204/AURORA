#!/usr/bin/env python3
"""Bar charts comparing one profiler statistic across applications.

Select a list of applications and, for each figure, the statistic to compare:

  APPS     application variants to plot, e.g. heatdis_orig, lulesh_aurora
  CHARTS   one entry per figure; `apps` overrides APPS for that figure only

Every chart resolves to the CSV list <profile_csv>/<application>/... through
STATISTICS in profile_data.py, so adding an application or a variant is a
one-line change here.
"""

import os
import sys

from profile_data import (OUTPUT_DIR, STATISTICS, apply_publication_styles,
                          bar_chart, draw_bars, ensure_output, set_title,
                          statistic_table)

import matplotlib.pyplot as plt

# Applications to compare, in figure order. Every benchmark and both variants
# share the same axes so the checkpoint and restore passes line up.
APPS = [
    "heatdis_orig", "heatdis_aurora",
    "lulesh_orig", "lulesh_aurora",
    "amg_orig", "amg_aurora",
    "minivite_orig", "minivite_aurora",
]

# One figure per entry. `apps` may override the list above.
CHARTS = [
    {"statistic": "cpi"},
    {"statistic": "ipc"},
    {"statistic": "flops_dp"},
    {"statistic": "memory_bandwidth"},
    {"statistic": "cache_miss_ratio"},
    {"statistic": "branch_misprediction"},
    {"statistic": "memory_references"},
    {"statistic": "working_set"},
    {"statistic": "mpi_time"},
    {"statistic": "mpi_bytes"},
    {"statistic": "*", "file": "likwid_metric_overview"},
]

# Statistics shown side by side in the overview figure
OVERVIEW_METRICS = [
    "cpi", "ipc", "flops_dp", "memory_bandwidth",
    "cache_miss_ratio", "branch_misprediction", "dram_volume", "dtlb_miss_ratio",
]


def overview(apps, metrics, path):
    """Small multiples: the same applications, one subplot per statistic."""
    tables = [(metric, statistic_table(apps, metric)) for metric in metrics]
    tables = [(metric, table) for metric, table in tables
              if table is not None and not table.empty]
    if not tables:
        return False
    columns = 2
    rows = (len(tables) + columns - 1) // columns
    fig, axes = plt.subplots(rows, columns, figsize=(13, 3.1 * rows),
                             layout="constrained")
    flat = list(axes.flat)
    for ax, (metric, table) in zip(flat, tables):
        draw_bars(ax, table, STATISTICS[metric], legend=False)
        set_title(ax, STATISTICS[metric]["label"])
    for ax in flat[len(tables):]:
        ax.set_visible(False)
    handles, labels = flat[0].get_legend_handles_labels()
    if handles:
        fig.legend(handles, labels, loc="outside lower center",
                   ncol=min(3, len(labels)), frameon=False)
    plt.savefig(path, dpi=300)
    plt.close(fig)
    return True


def main():
    ensure_output()
    apply_publication_styles()
    written = 0
    for chart in CHARTS:
        apps = chart.get("apps", APPS)
        statistic = chart["statistic"]
        if statistic == "*":
            name = chart.get("file", "likwid_metric_overview")
            path = os.path.join(OUTPUT_DIR, f"bar_{name}.png")
            written += 1 if overview(apps, OVERVIEW_METRICS, path) else 0
            continue
        path = os.path.join(OUTPUT_DIR, f"bar_{statistic}.png")
        written += 1 if bar_chart(apps, statistic, path) else 0

    if not written:
        print("No bar charts written; run the collection scripts first",
              file=sys.stderr)
        return 1
    print(f"Wrote {written} bar charts to {OUTPUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
