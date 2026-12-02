#!/usr/bin/env python3
"""Entry point for mpiP plots.

Generates 4 benchmark figures, one per benchmark (heatdis, lulesh, amg, minivite),
each with a grouped bar chart of the three MPI statistics: app_time_s, mpi_time_s,
mpi_pct. The x-axis is the application variant (baseline/AURORA).
"""

import csv
import math
import os
import sys
from collections import defaultdict

from profile_data import Statistics, to_column_value, aggregate_values

LOG_DIR = os.environ.get("AURORA_LOG_DIR", os.path.join(os.getcwd(), "results/0.0.5"))
OUT_DIR = os.path.join(LOG_DIR, "profile_plots")


def main():
    # Benchmark names in the expected order (matches results/*.sh)
    benchmarks = ["heatdis", "lulesh", "amg", "minivite"]

    # Read all time CSVs into a list of tables, keyed by benchmark then app variant
    app_tables = {}
    for benchmark in sorted(benchmarks):
        app_tables[benchmark] = defaultdict(list)

    # Load all time CSVs and group them by benchmark and app variant
    import glob
    pattern = os.path.join(LOG_DIR, "profile_csv", "**", "*.mpip_time.csv")
    csv_files = sorted(glob.glob(pattern, recursive=True))

    for path in csv_files:
        run_dir = os.path.dirname(path)
        app_variant = os.path.basename(run_dir)  # e.g., "heatdis_baseline" or "heatdis_aurora"
        benchmark = app_variant.split("_")[0]

        with open(path) as f:
            rows = list(csv.DictReader(f))

        if not rows:
            print(f"{path}: empty CSV, skipped")
            continue

        table = {
            "run": rows[0]["run"],
            "pass": rows[0]["pass"],
            "app_time_s": float(rows[0]["app_time_s"]),
            "mpi_time_s": float(rows[0]["mpi_time_s"]),
            "mpi_pct": float(rows[0]["mpi_pct"]),
        }

        app_tables[benchmark][app_variant].append(table)

    if not all(app_tables[b] for b in benchmarks):
        print("Missing benchmark data, exiting", file=sys.stderr)
        return 1

    # Plot each benchmark with grouped bars for the three MPI statistics
    from matplotlib import pyplot as plt

    for benchmark in sorted(benchmarks):
        variants = app_tables[benchmark]
        apps = [v for v in variants.keys() if v.endswith("_aurora")]
        n_apps = len(apps)
        x_pos = range(n_apps)

        # Data per benchmark: app_time, mpi_time, mpi_pct
        app_time = []
        mpi_time = []
        mpi_pct = []

        for i, app in enumerate(apps):
            rows = variants[app]
            if rows and len(rows) > 0:
                app_time.append(rows[0]["app_time_s"])
                mpi_time.append(rows[0]["mpi_time_s"])
                mpi_pct.append(rows[0]["mpi_pct"])
            else:
                # No data for this app, skip this benchmark
                print(f"{benchmark}: no data for {app}, skipping", file=sys.stderr)
                break

        if len(app_time) == 0:
            continue

        width = 0.25
        x = [i + j * width for i, j in zip(x_pos, range(3))]

        plt.figure(figsize=(8, 4))
        bars1 = plt.bar([pos - width for pos in x], app_time, width, label="app_time_s", color="#66c2a5")
        bars2 = plt.bar(x, mpi_time, width, label="mpi_time_s", color="#fc8d62")
        bars3 = plt.bar([pos + width for pos in x], mpi_pct, width, label="mpi_pct", color="#8da0cb")

        plt.xticks([i + width for i in x_pos], apps)
        plt.xlabel("Application variant")
        plt.ylabel("Time (seconds)")
        plt.title(f"MPI Time: {benchmark}")
        plt.legend()
        plt.tight_layout()
        plt.savefig(os.path.join(OUT_DIR, f"{benchmark}_time.png"))
        plt.close()

    print(f"Wrote mpiP plots to {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
