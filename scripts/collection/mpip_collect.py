#!/usr/bin/env python3
"""Collects mpiP reports into per-application CSVs for plotting.

Reads <AURORA_LOG_DIR>/<application>_mpip/<run>_mpip/*.mpiP written by
profilers/mpip.zsh. mpiP merges the statistics of every task on rank 0 at
MPI_Finalize and writes one text report per run, made of fixed-width tables.
The tables are octothorpe (@---) delimited; data rows are whitespace separated,
but a blank field (an unknown source line, a callsite level without an MPI
call) leaves a gap, so each table is parsed with its own known column order.

Writes four CSVs per application to <AURORA_LOG_DIR>/profile_csv/<application>/:
  mpip_time.csv       run, pass, rank, app_time_s, mpi_time_s, mpi_pct
  mpip_callsites.csv  run, pass, id, level, file, line, parent, mpi_call
  mpip_aggregate.csv  run, pass, call, site, time_ms, app_pct, mpi_pct, count, cov
  mpip_messages.csv   run, pass, call, site, rank, count, max_bytes, mean_bytes,
                      min_bytes, sum_bytes
"""

import csv
import glob
import os
import re
import sys

LOG_DIR = os.environ.get("AURORA_LOG_DIR", os.path.join(os.getcwd(), "results/0.0.5"))
OUT_DIR = os.path.join(LOG_DIR, "profile_csv")

PROFILER_SUFFIX = "_mpip"
RUN_RE = re.compile(r"^(?P<run>.+)_mpip$")
SECTION_RE = re.compile(r"^@---\s+(?P<title>.+?)\s+-{3,}\s*$")


def pass_name(run):
    """Checkpoint or restore pass, from the job name suffix."""
    return "restore" if "_restore" in run else "checkpoint"


def number(value):
    """Float value of a report field, or None when it is not numeric."""
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


def read_sections(lines):
    """Tables of the report, keyed by section title."""
    sections = {}
    index = 0
    while index < len(lines):
        match = SECTION_RE.match(lines[index])
        if not match:
            index += 1
            continue
        body = []
        index += 1
        while index < len(lines) and not lines[index].startswith("@--- "):
            body.append(lines[index])
            index += 1
        sections.setdefault(match.group("title"), body)
    return sections


def find_section(sections, prefix):
    """Body of the first section whose title starts with prefix."""
    for title, body in sections.items():
        if title.startswith(prefix):
            return body
    return []


def data_lines(body):
    """Table body without blank lines, rules, and the column header."""
    lines = [line for line in body
             if line.strip() and set(line.strip()) != {"-"}]
    return lines[1:] if lines else []


def parse_time(body):
    """Per-task MPI time: Task AppTime MPITime MPI%."""
    rows = []
    for line in data_lines(body):
        fields = line.split()
        if len(fields) != 4 or (fields[0] != "*" and not fields[0].isdigit()):
            continue
        rows.append({
            "rank": fields[0],
            "app_time_s": number(fields[1]),
            "mpi_time_s": number(fields[2]),
            "mpi_pct": number(fields[3]),
        })
    return rows


def parse_callsites(body):
    """Callsite table: ID Lev File/Address Line Parent_Funct MPI_Call.

    The source line and the MPI call are blank for the non-leaf stack levels,
    so the fields are read from the end: only the leaf level names the call.
    """
    rows = []
    for line in data_lines(body):
        match = re.match(r"^\s*(\d+)\s+(\d+)\s+(.*)$", line)
        if not match:
            continue
        site, level, rest = int(match.group(1)), int(match.group(2)), match.group(3)
        fields = rest.split()
        call = "" if level > 0 or not fields else fields.pop()
        parent = fields.pop() if fields else ""
        line_no = fields.pop() if fields and fields[-1].isdigit() else ""
        rows.append({
            "id": site,
            "level": level,
            "file": " ".join(fields),
            "line": line_no,
            "parent": parent,
            "mpi_call": call,
        })
    return rows


def parse_aggregate(body):
    """Top callsites by time: Call Site Time App% MPI% Count COV."""
    rows = []
    for line in data_lines(body):
        fields = line.split()
        if len(fields) != 7 or number(fields[1]) is None:
            continue
        rows.append({
            "call": fields[0],
            "site": int(fields[1]),
            "time_ms": number(fields[2]),
            "app_pct": number(fields[3]),
            "mpi_pct": number(fields[4]),
            "count": int(fields[5]),
            "cov": number(fields[6]),
        })
    return rows


def parse_messages(body):
    """Sent messages per callsite and rank: Name Site Rank Count Max Mean Min Sum."""
    rows = []
    for line in data_lines(body):
        fields = line.split()
        if len(fields) != 8 or number(fields[1]) is None:
            continue
        rows.append({
            "call": fields[0],
            "site": int(fields[1]),
            "rank": fields[2],
            "count": int(fields[3]),
            "max_bytes": number(fields[4]),
            "mean_bytes": number(fields[5]),
            "min_bytes": number(fields[6]),
            "sum_bytes": number(fields[7]),
        })
    return rows


def collect_run(path):
    """Parsed tables of one mpiP report."""
    with open(path, errors="replace") as f:
        sections = read_sections(f.read().splitlines())
    return {
        "time": parse_time(find_section(sections, "MPI Time")),
        "callsites": parse_callsites(find_section(sections, "Callsites:")),
        "aggregate": parse_aggregate(find_section(sections, "Aggregate Time")),
        "messages": parse_messages(
            find_section(sections, "Callsite Message Sent statistics")),
    }


def write_table(path, fields, rows):
    """One CSV per application, created on first use."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)


def main():
    reports = sorted(glob.glob(os.path.join(LOG_DIR, "**", "*_mpip", "*.mpiP"),
                               recursive=True))
    if not reports:
        print(f"No mpiP reports found under {LOG_DIR}", file=sys.stderr)
        return 1

    # A rerun into the same directory leaves the previous report behind; mpiP
    # only bumps the trailing report index, so keep the newest file per run.
    newest = {}
    for path in reports:
        run_dir = os.path.dirname(path)
        if run_dir not in newest or (
                os.path.getmtime(path) > os.path.getmtime(newest[run_dir])):
            newest[run_dir] = path
    for run_dir in sorted(newest):
        skipped = len(glob.glob(os.path.join(run_dir, "*.mpiP"))) - 1
        if skipped > 0:
            print(f"{os.path.basename(run_dir)}: {skipped} older report(s) ignored")

    tables = {}
    for run_dir, path in sorted(newest.items()):
        app_variant = os.path.basename(run_dir)[:-len(PROFILER_SUFFIX)]  # "heatdis_aurora" from "heatdis_aurora_mpip"
        app = os.path.join(os.path.basename(os.path.dirname(run_dir)), app_variant)  # "heatdis_aurora_mpip"
        run = RUN_RE.match(os.path.basename(run_dir)).group("run")
        ptag = pass_name(run)
        parsed = collect_run(path)
        table = tables.setdefault(app, {"time": [], "callsites": [],
                                        "aggregate": [], "messages": []})
        for row in parsed["time"]:
            table["time"].append({"run": run, "pass": ptag, **row})
        for row in parsed["callsites"]:
            table["callsites"].append({"run": run, "pass": ptag, **row})
        for row in parsed["aggregate"]:
            table["aggregate"].append({"run": run, "pass": ptag, **row})
        for row in parsed["messages"]:
            table["messages"].append({"run": run, "pass": ptag, **row})
        print(f"{app}: {run}: tasks={len(parsed['time'])} "
              f"callsites={len(parsed['callsites'])} calls={len(parsed['aggregate'])}")

    outputs = {
        "mpip_time.csv": (
            ["run", "pass", "rank", "app_time_s", "mpi_time_s", "mpi_pct"],
            "time"),
        "mpip_callsites.csv": (
            ["run", "pass", "id", "level", "file", "line", "parent", "mpi_call"],
            "callsites"),
        "mpip_aggregate.csv": (
            ["run", "pass", "call", "site", "time_ms", "app_pct", "mpi_pct",
             "count", "cov"], "aggregate"),
        "mpip_messages.csv": (
            ["run", "pass", "call", "site", "rank", "count", "max_bytes",
             "mean_bytes", "min_bytes", "sum_bytes"], "messages"),
    }
    for app in sorted(tables):
        app_dir = os.path.join(OUT_DIR, app)
        for name, (fields, key) in outputs.items():
            write_table(os.path.join(app_dir, name), fields, tables[app][key])

    print(f"Wrote mpiP CSVs for {len(tables)} applications to {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
