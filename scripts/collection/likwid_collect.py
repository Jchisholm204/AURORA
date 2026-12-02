#!/usr/bin/env python3
"""Collects LIKWID timeline output into CSVs for plotting.

Reads <AURORA_LOG_DIR>/<app>_<variant>_likwid/<run>_likwid/rank<r>/timeline_<group>.txt
written by profilers/likwid.zsh, with the column names from the matching .header
file.

LIKWID prints one header name per metric but repeats every metric after
"Total runtime [s]" once per counted CPU, so each timeline row is expanded into
one row per core. Partial first/last intervals are dropped.

Writes two CSVs to <AURORA_LOG_DIR>/profile_csv/:
  likwid_timeline.csv  run, pass, rank, group, interval, core, cpucount,
                       total_runtime_s, <all LIKWID metrics>
  likwid_summary.csv   run, pass, rank, group, core, cpucount, intervals,
                       total_runtime_s, <mean of each LIKWID metric>
"""

import csv
import glob
import os
import re
import statistics
import sys

LOG_DIR = os.environ.get("AURORA_LOG_DIR", os.path.join(os.getcwd(), "results/0.0.5"))
OUT_DIR = os.path.join(LOG_DIR, "profile_csv")

RUN_RE = re.compile(r"^(?P<run>.+)_likwid$")
GROUP_RE = re.compile(r"timeline_(?P<group>[A-Za-z_0-9]+)\.txt$")

# Leading columns LIKWID writes for every group: identifiers, then total runtime.
# Every column after these is repeated once per counted CPU.
IDENT_COUNT = 4


def pass_name(run):
    """Checkpoint or restore pass, from the job name suffix."""
    return "restore" if "_restore" in run else "checkpoint"


def clean(name):
    """Column name as a CSV-safe identifier."""
    return re.sub(r"[^A-Za-z0-9]+", "_", name).strip("_").lower()


def read_columns(header_path):
    """Column names from the '# GID|...' header that profilers/likwid.zsh records."""
    with open(header_path) as f:
        for line in f:
            line = line.strip()
            if line.startswith("# GID|"):
                return [c.strip() for c in line[2:].split("|")]
    return None


def read_numeric_rows(path):
    """All lines that consist only of numbers, skipping application output."""
    rows = []
    with open(path) as f:
        for line in f:
            fields = line.split()
            if len(fields) <= IDENT_COUNT:
                continue
            try:
                rows.append([float(x) for x in fields])
            except ValueError:
                continue
    return rows


def read_core_ids(path):
    """CPU numbers in the order LIKWID expands them, from the recorded core list."""
    core_path = path[:-len(".txt")] + ".cores"
    if not os.path.exists(core_path):
        return []
    spec = open(core_path).read().strip()
    ids = []
    for part in spec.split(","):
        if "-" in part:
            first, last = (int(x) for x in part.split("-", 1))
            ids.extend(range(first, last + 1))
        elif part:
            ids.append(int(part))
    return ids


def expand_rows(columns, raw_rows, core_ids):
    """One dict per core and interval, decoding LIKWID's per-core row layout."""
    metrics = columns[IDENT_COUNT:]
    expanded = []
    for index, row in enumerate(raw_rows):
        if int(row[0]) != 1:
            continue
        cpucount = int(row[2])
        if cpucount <= 0 or len(row) != IDENT_COUNT + len(metrics) * cpucount:
            continue
        if len(core_ids) != cpucount:
            core_ids = list(range(cpucount))
        for position in range(cpucount):
            record = {
                "interval": index,
                "core": core_ids[position],
                "cpucount": cpucount,
                "total_runtime_s": row[3],
            }
            for m, name in enumerate(metrics):
                record[clean(name)] = row[IDENT_COUNT + m * cpucount + position]
            expanded.append(record)
    return expanded


def drop_partial_intervals(records):
    """Drops the short first/last intervals so per-interval metrics stay meaningful."""
    intervals = sorted({r["interval"] for r in records})
    if len(intervals) < 3:
        return records
    starts = {}
    for r in records:
        starts.setdefault(r["interval"], r["total_runtime_s"])
    deltas = [starts[b] - starts[a] for a, b in zip(intervals, intervals[1:])]
    nominal = statistics.median(deltas)
    keep = {intervals[i] for i, delta in enumerate(deltas, start=1)
            if delta >= 0.5 * nominal}
    kept = [r for r in records if r["interval"] in keep]
    return kept or records


def main():
    timelines = sorted(glob.glob(os.path.join(LOG_DIR, "**", "*_likwid", "rank*",
                                              "timeline_*.txt"), recursive=True))
    if not timelines:
        print(f"No LIKWID timelines found under {LOG_DIR}", file=sys.stderr)
        return 1

    os.makedirs(OUT_DIR, exist_ok=True)
    timeline_path = os.path.join(OUT_DIR, "likwid_timeline.csv")
    summary_path = os.path.join(OUT_DIR, "likwid_summary.csv")
    metric_names = []
    timeline_rows = []
    summary_rows = []

    for path in timelines:
        rank_dir = os.path.dirname(path)
        run_dir = os.path.dirname(rank_dir)
        run = RUN_RE.match(os.path.basename(run_dir)).group("run")
        rank = int(os.path.basename(rank_dir)[len("rank"):])
        group = GROUP_RE.search(os.path.basename(path)).group("group")
        header_path = path[:-len(".txt")] + ".header"
        columns = read_columns(header_path) if os.path.exists(header_path) else None
        if not columns:
            print(f"{run} rank{rank} {group}: no header, skipped")
            continue

        records = drop_partial_intervals(
            expand_rows(columns, read_numeric_rows(path), read_core_ids(path)))
        if not records:
            print(f"{run} rank{rank} {group}: no timeline rows, skipped")
            continue

        names = [clean(c) for c in columns[IDENT_COUNT:]]
        for name in names:
            if name not in metric_names:
                metric_names.append(name)
        ptag = pass_name(run)

        for record in records:
            record.update({"run": run, "pass": ptag, "rank": rank, "group": group})
            timeline_rows.append(record)

        intervals = sorted({r["interval"] for r in records})
        last_interval = intervals[-1]
        core_rows = [r for r in records if r["interval"] == last_interval]
        cpucount = core_rows[0]["cpucount"]
        for core in sorted({r["core"] for r in records}):
            core_records = [r for r in records if r["core"] == core]
            means = {name: statistics.fmean(r[name] for r in core_records)
                     for name in names}
            summary_rows.append({
                "run": run, "pass": ptag, "rank": rank, "group": group,
                "core": core, "cpucount": cpucount,
                "intervals": len(intervals),
                "total_runtime_s": records[-1]["total_runtime_s"],
                **means,
            })
        print(f"{run} rank{rank} {group}: intervals={len(intervals)} cores={cpucount}")

    timeline_fields = ["run", "pass", "rank", "group", "interval", "core",
                       "cpucount", "total_runtime_s"] + metric_names
    with open(timeline_path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=timeline_fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(timeline_rows)

    summary_fields = ["run", "pass", "rank", "group", "core", "cpucount",
                      "intervals", "total_runtime_s"] + metric_names
    with open(summary_path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=summary_fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(summary_rows)

    print(f"Wrote {timeline_path} and {summary_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
