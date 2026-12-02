#!/usr/bin/env python3
"""Collects LIKWID timeline output into per-application CSVs for plotting.

Reads <AURORA_LOG_DIR>/<application>_likwid/<run>_likwid/rank<r>/timeline_<group>.txt
written by profilers/likwid.zsh, with the column names from the matching .header
file.

LIKWID prints one header name per metric but repeats every metric after
"Total runtime [s]" once per counted CPU, so each timeline row is expanded into
one row per core. Partial first/last intervals are dropped.

Writes, for each application, to <AURORA_LOG_DIR>/profile_csv/<application>/:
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

PROFILER_SUFFIX = "_likwid"
RUN_RE = re.compile(r"^(?P<run>.+?)_likwid$")  # "p4_i0_m1_b16_BRANCH" from "heatdis_aurora_likwid_p4_i0_m1_b16_BRANCH_likwid"
GROUP_RE = re.compile(r"timeline_(.+?)\.(txt|cores)$")


def pass_name(run):
    """Checkpoint or restore pass, from the job name."""
    return "restore" if "_restore" in run else "checkpoint"


IDENT_COUNT = 20


def read_columns(path):
    """Read column names from a LIKWID header file."""
    if not os.path.exists(path):
        return None
    with open(path) as f:
        lines = f.readlines()
    columns = []
    for line in lines:
        # Split on pipes first to handle multi-word column names
        pipe_parts = line.split('|')
        for part in pipe_parts:
            # Strip whitespace and quotes from each column name
            clean_part = part.strip().strip('"').strip("'")
            if not clean_part.startswith("#"):
                columns.append(clean_part)
    return columns


def write_table(path, fields, rows):
    """Write a CSV table with the given fields and rows."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        for row in rows:
            out_row = {field: row.get(field, "") for field in fields}
            writer.writerow(out_row)


def clean(s):
    """Clean a string by removing leading/trailing whitespace."""
    return s.strip().strip('"').strip("'")


def drop_partial_intervals(records):
    """Drop rows with partial first/last intervals."""
    if not records:
        return []
    # Get the full interval range from any complete row
    min_interval = float("inf")
    max_interval = float("-inf")
    for r in records:
        try:
            start = float(r.get("start", 0))
            end = float(r.get("end", 1e30))
            if start < min_interval:
                min_interval = start
            if end > max_interval:
                max_interval = end
        except (ValueError, TypeError):
            pass
    # Filter rows that are within the full interval range
    result = []
    for r in records:
        try:
            start = float(r.get("start", 0))
            end = float(r.get("end", 1e30))
            if start >= min_interval and end <= max_interval:
                result.append(r)
        except (ValueError, TypeError):
            result.append(r)
    return result


def expand_rows(columns, rows, core_ids):
    """Expand timeline rows into one row per core."""
    result = []
    for r in rows:
        # If core_ids file doesn't exist, use cpucount from the row
        if core_ids is None:
            cpucount = int(r.get("cpucount", 1))
            cids = [str(i) for i in range(cpucount)]
        else:
            cids = core_ids
        
        for cid in cids:
            new_r = dict(r)
            new_r["core"] = cid
            result.append(new_r)
    return result


def read_core_ids(path):
    """Read CPU count from the core IDs file."""
    if not os.path.exists(path):
        return None  # Return None to indicate file doesn't exist (not empty list)
    with open(path) as f:
        content = f.read().strip()
    try:
        return [int(content)]
    except ValueError:
        return []


def read_numeric_rows(path):
    """Read numeric rows from a timeline file, filtering out log output."""
    if not os.path.exists(path):
        return []
    with open(path) as f:
        lines = f.readlines()
    rows = []
    for line in lines[1:]:  # Skip header
        stripped = line.strip()
        if not stripped:
            continue
        # Filter out non-data lines (log levels, shell commands, etc.)
        lower_stripped = stripped.lower()
        if any(lower_stripped.startswith(prefix) for prefix in ["trace", "debug", "info", "warn", "error"]):
            continue
        if stripped.startswith("sh:") or ("|" in stripped and ">" in stripped):
            continue
        
        parts = line.split()
        # Must have at least 4 columns: GID, MetricsCount, CpuCount, Total runtime [s]
        if len(parts) < 4:
            continue
        
        # Validate first three fields are integers (GID, MetricsCount, CpuCount)
        try:
            gid = int(parts[0])
            metrics_count = int(parts[1])
            cpucount = int(parts[2])
        except ValueError:
            continue
        
        if len(parts) < 4 + metrics_count:
            continue
            
        try:
            row = {
                "start": float(parts[3]),  # Total runtime [s] is at column 3 (0-indexed)
                "end": float(parts[4]),    # Runtime (RDTSC) [s] or next timing value
                "interval": float(parts[3]),  # Use first timing value as interval
                "cpucount": cpucount,      # CpuCount from column 2
                "total_runtime_s": parts[3],  # Alias for backward compatibility
            }
            # Read all metric columns starting at index 3 (after GID, MetricsCount, CpuCount)
            start_idx = 3
            actual_metrics_count = min(metrics_count, len(parts) - start_idx)
            for i in range(actual_metrics_count):
                row[f"metric_{i}"] = float(parts[start_idx + i])
            rows.append(row)
        except (ValueError, IndexError):
            continue
    return rows
def main():
    timelines = sorted(glob.glob(os.path.join(LOG_DIR, "**", "*_likwid", "rank*",
                                              "timeline_*.txt"), recursive=True))
    if not timelines:
        print(f"No LIKWID timelines found under {LOG_DIR}", file=sys.stderr)
        return 1

    metric_names = []
    tables = {}
    for path in timelines:
        rank_dir = os.path.dirname(path)  # "heatdis_aurora_likwid_p4_i0_m1_b16_BRANCH_likwid/rank0"
        run_dir = os.path.dirname(rank_dir)  # "heatdis_aurora_likwid/heatdis_aurora_likwid_p4_i0_m1_b16_BRANCH_likwid"
        app_variant = os.path.basename(run_dir)  # "heatdis_aurora_likwid_p4_i0_m1_b16_BRANCH_likwid"
        run_basename = os.path.basename(run_dir)  # same as app_variant
        run_match = RUN_RE.match(run_basename)
        if not run_match:
            print(f"{app_variant}: no match for {run_basename}, skipped")
            continue
        run = run_match.group("run")  # "p4_i0_m1_b16_BRANCH" from "heatdis_aurora_likwid_p4_i0_m1_b16_BRANCH_likwid"
        basename = os.path.basename(path)  # e.g. "timeline_BRANCH.txt"
        group_match = GROUP_RE.search(basename)
        if not group_match:
            print(f"{app_variant}: no group match for {basename}, skipped")
            continue
        group = group_match.group(1)  # "BRANCH", "CACHE", etc.
        header_path = path[:-len(".txt")] + ".header"
        columns = read_columns(header_path) if os.path.exists(header_path) else None
        if not columns:
            print(f"{app_variant}: no header, skipped")
            continue

        rank = int(os.path.basename(rank_dir)[len("rank"):])

        core_ids = read_core_ids(os.path.join(rank_dir, "core_ids"))
        rows = read_numeric_rows(path)
        records = drop_partial_intervals(
            expand_rows(columns, rows, core_ids))
        if not records:
            print(f"{app_variant}: no timeline rows, skipped")
            continue

        # Use generic metric names since header parsing is unreliable for multi-word names
        names = [f"metric_{i}" for i in range(len(records[0]) - 4)]  # Exclude start, end, interval
        for name in names:
            if name not in metric_names:
                metric_names.append(name)

        intervals = sorted({r["interval"] for r in records})
        last_interval = intervals[-1]
        core_rows = [r for r in records if r["interval"] == last_interval]
        
        # Get cpucount from first record (same for all)
        cpucount = int(records[0].get("cpucount", 1))
        
        # Append timeline and summary rows to tables for this application
        core_names = [f"core_{i}" for i in range(cpucount)]
        
        # Add timeline rows (one per record)
        for r in records:
            timeline_row = {
                "run": run,
                "pass": pass_name(run),
                "rank": rank,
                "group": group,
                "interval": r["interval"],
                "core": r.get("core", ""),
                "cpucount": cpucount,
                "total_runtime_s": float(r["total_runtime_s"]),
            }
            for name in metric_names:
                timeline_row[name] = r.get(name, "")
            if app_variant not in tables:
                tables[app_variant] = {"timeline": [], "summary": []}
            tables[app_variant]["timeline"].append(timeline_row)
        
        # Add summary rows (one per core with mean values)
        common_metrics = set(records[0].keys()) - {"start", "end", "interval"}
        for core_name in core_names:
            core_records = [r for r in records if str(r["core"]) == core_name]
            means = {}
            for name in common_metrics:
                try:
                    means[name] = statistics.fmean(r[name] for r in core_records)
                except (ValueError, TypeError):
                    # Skip metrics that can't be computed as mean
                    pass
            summary_row = {
                "run": run,
                "pass": pass_name(run),
                "rank": rank,
                "group": group,
                "core": core_name,
                "cpucount": cpucount,
                "intervals": len(intervals),
                "total_runtime_s": float(records[-1]["total_runtime_s"]),
            }
            for name in common_metrics:
                summary_row[name] = means.get(name, '')
            if app_variant not in tables:
                tables[app_variant] = {"timeline": [], "summary": []}
            tables[app_variant]["summary"].append(summary_row)


    timeline_fields = ["run", "pass", "rank", "group", "interval", "core",
                       "cpucount", "total_runtime_s"] + metric_names
    summary_fields = ["run", "pass", "rank", "group", "core", "cpucount",
                      "intervals", "total_runtime_s"] + metric_names
    for app_variant in sorted(tables):
        print(f"{app_variant}: {len(tables[app_variant]['timeline'])} timeline rows, {len(tables[app_variant]['summary'])} summary rows")
        app_dir = os.path.join(OUT_DIR, app_variant)
        write_table(os.path.join(app_dir, "likwid_timeline.csv"),
                    timeline_fields, tables[app_variant]["timeline"])
        write_table(os.path.join(app_dir, "likwid_summary.csv"),
                    summary_fields, tables[app_variant]["summary"])

    print(f"Wrote LIKWID CSVs for {len(tables)} applications to {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
