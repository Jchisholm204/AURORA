#!/usr/bin/env python3
"""Collect LIKWID group reports into one CSV per counter group per variant.

Input:  <results>/<bench>_<variant>_likwid/<run>_likwid/rank<N>/<GROUP>.csv
        (written by scripts/profilers/likwid.zsh; restore passes carry
        "_restore_" in the run name)
Output: <output>/<bench>_<variant>/likwid_<GROUP>.csv

Each output row is one value of one LIKWID table for one hardware thread:
    pass, rank, group, table, name, counter, hwthread, value
table is "event" (raw counted events, with their PMC/FIXC counter) or
"metric" (derived metrics such as CPI or Memory bandwidth). LIKWID's STAT
tables repeat the same numbers as sum/min/max/avg, so they are skipped.
"""

import argparse
import os
import csv
import re
from pathlib import Path

FIELDNAMES = ["pass", "rank", "group", "table", "name", "counter", "hwthread", "value"]
HWTHREAD_PATTERN = re.compile(r"^HWThread (\d+)$")


def parse_likwid_csv(path):
    """Yields (group, table, name, counter, hwthread, value) for each value in a LIKWID CSV."""
    table = None
    group = None
    header = None
    for line in path.read_text(errors="replace").splitlines():
        fields = line.split(",")
        if fields[0] == "TABLE":
            title = fields[1]
            group = fields[2] if len(fields) > 2 else ""
            if title.endswith(" STAT"):
                table = None
            elif title.endswith(" Raw"):
                table = "event"
            elif title.endswith(" Metric"):
                table = "metric"
            else:
                table = None
            header = None
            continue
        if table is None or not line.strip():
            continue
        if header is None:
            header = fields
            continue
        name = fields[0]
        counter = fields[1] if table == "event" else ""
        for index, column in enumerate(header):
            match = HWTHREAD_PATTERN.match(column)
            if not match or index >= len(fields):
                continue
            yield group, table, name, counter, int(match.group(1)), fields[index]


def collect(results_dir, output_dir):
    for variant_dir in sorted(results_dir.glob("*_likwid")):
        bench_variant = variant_dir.name[: -len("_likwid")]
        rows_by_group = {}
        for report in sorted(variant_dir.glob("*/rank*/*.csv")):
            run_name = report.relative_to(variant_dir).parts[0]
            pass_name = "restore" if "_restore_" in run_name else "checkpoint"
            rank = report.parent.name[len("rank"):]
            for group, table, name, counter, hwthread, value in parse_likwid_csv(report):
                group = group or report.stem
                rows_by_group.setdefault(group, []).append({
                    "pass": pass_name, "rank": rank, "group": group, "table": table,
                    "name": name, "counter": counter, "hwthread": hwthread, "value": value,
                })

        out = output_dir / bench_variant
        out.mkdir(parents=True, exist_ok=True)
        for group, rows in sorted(rows_by_group.items()):
            with open(out / f"likwid_{group}.csv", "w", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=FIELDNAMES)
                writer.writeheader()
                writer.writerows(rows)
        print(f"{bench_variant}: groups={sorted(rows_by_group)} -> {out}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--results", default=os.environ.get("AURORA_LOG_DIR", "results/0.0.5"), type=Path,
                        help="results folder holding the *_likwid run folders")
    parser.add_argument("--output", default=None, type=Path,
                        help="folder receiving one subfolder per application variant")
    args = parser.parse_args()
    output = args.output or args.results / "profile_csv"
    collect(args.results, output)


if __name__ == "__main__":
    main()
