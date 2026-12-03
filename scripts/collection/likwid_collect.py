#!/usr/bin/env python3
"""Collect LIKWID group reports into one CSV per counter group per variant.

Input:  <results>/<bench>_<variant>_likwid/<run>_likwid/rank<N>/<GROUP>.csv
        (written by scripts/profilers/likwid.zsh; restore passes carry
        "_restore_" in the run name)
Output: <output>/<bench>_<variant>/likwid_<GROUP>.csv

Each output row is one value of one LIKWID table for one hardware thread:
    pass, rank, group, table, name, counter, hwthread, value, runs
table is "event" (raw counted events, with their PMC/FIXC counter) or
"metric" (derived metrics such as CPI or Memory bandwidth). LIKWID's STAT
tables repeat the same numbers as sum/min/max/avg, so they are skipped.

Every group is measured once per repeated run (the harness runs each LIKWID
job several times). The value is the mean over those runs, value_std is its
sample standard deviation (nan with a single run), and runs counts how many
runs contributed to it.
"""

import argparse
import os
import csv
import re
from pathlib import Path

FIELDNAMES = ["pass", "rank", "group", "table", "name", "counter", "hwthread", "value", "value_std", "runs"]
HWTHREAD_PATTERN = re.compile(r"^HWThread (\d+)$")
# Derived metrics dropped from the collected data. Memory data volume applies a
# channel factor that overstates DRAM traffic on this machine; the raw DRAM channel
# events are kept and converted by the plotting code instead.
EXCLUDED_METRICS = {"Memory data volume [GBytes]"}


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
        if table == "metric" and name in EXCLUDED_METRICS:
            continue
        counter = fields[1] if table == "event" else ""
        for index, column in enumerate(header):
            match = HWTHREAD_PATTERN.match(column)
            if not match or index >= len(fields):
                continue
            yield group, table, name, counter, int(match.group(1)), fields[index]


BANDWIDTH_FIELDNAMES = ["pass", "rank", "interval", "time_s", "time_s_std", "event", "hwthread",
                        "value", "value_std", "runs"]


def parse_timeline(path, header_path):
    """Yields (interval, time_s, event, hwthread, value) from a LIKWID timeline file.

    The header (hardware threads and event names) is read from header_path. Timeline
    rows are "GID nEvents nCpus timestamp" followed by one value per event and
    hardware thread (event-major). The application's stderr shares the file, so a
    line is only taken as a row when its token count matches the header.
    """
    events, hwthreads = [], []
    for line in header_path.read_text(errors="replace").splitlines():
        if line.startswith("# HWThreads:"):
            hwthreads = [int(x) for x in line.split(":", 1)[1].split("|") if x.strip()]
        elif line.startswith("# GID|"):
            events = line.split("|")[4:]
    interval = 0
    for line in path.read_text(errors="replace").splitlines():
        if events and hwthreads:
            tokens = re.split(r"[,\s]+", line.strip())
            expected = 4 + len(events) * len(hwthreads)
            if len(tokens) != expected:
                continue
            try:
                time_s = float(tokens[3])
                values = [float(x) for x in tokens[4:]]
            except ValueError:
                continue
            interval += 1
            for e_index, event in enumerate(events):
                for t_index, hwthread in enumerate(hwthreads):
                    yield interval, time_s, event, hwthread, values[e_index * len(hwthreads) + t_index]


def average_rows(rows, keys, fields):
    """Means and sample standard deviations of fields over the rows that share the
    same keys, plus the run count.

    Rows of one key come from different runs of the same job. A field that is not
    a number in any run keeps nan, which the plotting code already ignores.
    """
    groups = {}
    for row in rows:
        groups.setdefault(tuple(row[k] for k in keys), []).append(row)
    averaged = []
    for key, members in sorted(groups.items()):
        out = dict(zip(keys, key))
        for field in fields:
            values = []
            for member in members:
                try:
                    values.append(float(member[field]))
                except (TypeError, ValueError):
                    pass
            mean = sum(values) / len(values) if values else float("nan")
            if len(values) > 1:
                spread = (sum((v - mean) ** 2 for v in values) / (len(values) - 1)) ** 0.5
            else:
                spread = float("nan")
            out[field] = mean
            out[f"{field}_std"] = spread
        out["runs"] = len(members)
        averaged.append(out)
    return averaged


def collect_bandwidth(variant_dir):
    rows = []
    for timeline in sorted(variant_dir.glob("*/rank*/BANDWIDTH_timeline.txt")):
        run_name = timeline.relative_to(variant_dir).parts[0]
        pass_name = "restore" if "_restore_" in run_name else "checkpoint"
        rank = timeline.parent.name[len("rank"):]
        header = timeline.with_name("BANDWIDTH_header.txt")
        if not header.exists():
            continue
        for interval, time_s, event, hwthread, value in parse_timeline(timeline, header):
            rows.append({"pass": pass_name, "rank": rank, "interval": interval,
                         "time_s": time_s, "event": event, "hwthread": hwthread, "value": value})
    return average_rows(rows, ["pass", "rank", "interval", "event", "hwthread"], ["time_s", "value"])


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
        bandwidth_rows = collect_bandwidth(variant_dir)
        if bandwidth_rows:
            with open(out / "likwid_bandwidth_timeline.csv", "w", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=BANDWIDTH_FIELDNAMES)
                writer.writeheader()
                writer.writerows(bandwidth_rows)
            print(f"{bench_variant}: bandwidth timeline rows={len(bandwidth_rows)}")
        for group, rows in sorted(rows_by_group.items()):
            averaged = average_rows(rows, ["pass", "rank", "group", "table", "name",
                                           "counter", "hwthread"], ["value"])
            with open(out / f"likwid_{group}.csv", "w", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=FIELDNAMES)
                writer.writeheader()
                writer.writerows(averaged)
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
