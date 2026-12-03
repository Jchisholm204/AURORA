#!/usr/bin/env python3
"""Collect mpiP text reports into one folder of CSVs per application variant.

Input:  <results>/<bench>_<variant>_mpip/<run>_mpip/*.mpiP
        (restore passes carry "_restore" in the run name)
Output: <output>/<bench>_<variant>/mpip_time.csv        MPI time per task
        <output>/<bench>_<variant>/mpip_callsites.csv   time per MPI call site
        <output>/<bench>_<variant>/mpip_messages.csv    sent bytes per MPI call site

mpiP reports only its top twenty call sites per table, so the call-site CSVs
hold at most twenty rows per pass.
"""

import argparse
import os
import csv
import re
from pathlib import Path

TIME_HEADER = "@--- MPI Time"
TIME_CALLSITES = "@--- Aggregate Time"
MESSAGE_CALLSITES = "@--- Aggregate Sent Message Size"
SECTION_RULE = "@---"


def sections(lines):
    """Yields (title, body lines) for each mpiP section."""
    for index, line in enumerate(lines):
        if not line.startswith(SECTION_RULE):
            continue
        body = []
        for next_line in lines[index + 1:]:
            if next_line.startswith(SECTION_RULE):
                break
            body.append(next_line)
        yield line, body


def table_rows(body):
    """Yields the whitespace-split rows below a section's column header."""
    rows = [line.split() for line in body if line.strip() and not set(line.strip()) <= {"-"}]
    return rows[1:]


def parse_report(path):
    lines = path.read_text(errors="replace").splitlines()
    time_rows, callsite_rows, message_rows = [], [], []
    for title, body in sections(lines):
        if title.startswith(TIME_HEADER):
            for row in table_rows(body):
                if len(row) == 4:
                    task, app_time, mpi_time, mpi_pct = row
                    time_rows.append({"task": task, "app_time_s": app_time,
                                      "mpi_time_s": mpi_time, "mpi_pct": mpi_pct})
        elif title.startswith(TIME_CALLSITES):
            for row in table_rows(body):
                if len(row) == 7:
                    call, site, time_ms, app_pct, mpi_pct, count, cov = row
                    callsite_rows.append({"call": call, "site": site, "time_ms": time_ms,
                                          "app_pct": app_pct, "mpi_pct": mpi_pct,
                                          "count": count, "cov": cov})
        elif title.startswith(MESSAGE_CALLSITES):
            for row in table_rows(body):
                if len(row) == 6:
                    call, site, count, total, avg, sent_pct = row
                    message_rows.append({"call": call, "site": site, "count": count,
                                         "total_bytes": total, "avg_bytes": avg,
                                         "sent_pct": sent_pct})
    return time_rows, callsite_rows, message_rows


def write_csv(path, fieldnames, rows):
    with open(path, "w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(rows)


def collect(results_dir, output_dir):
    for variant_dir in sorted(results_dir.glob("*_mpip")):
        bench_variant = variant_dir.name[: -len("_mpip")]
        out = output_dir / bench_variant
        out.mkdir(parents=True, exist_ok=True)

        time_out, callsite_out, message_out = [], [], []
        for report in sorted(variant_dir.glob("*_mpip/*.mpiP")):
            pass_name = "restore" if "_restore_" in report.parent.name else "checkpoint"
            time_rows, callsite_rows, message_rows = parse_report(report)
            for row in time_rows:
                time_out.append({"pass": pass_name, **row})
            for row in callsite_rows:
                callsite_out.append({"pass": pass_name, **row})
            for row in message_rows:
                message_out.append({"pass": pass_name, **row})

        if time_out:
            write_csv(out / "mpip_time.csv",
                      ["pass", "task", "app_time_s", "mpi_time_s", "mpi_pct"], time_out)
        if callsite_out:
            write_csv(out / "mpip_callsites.csv",
                      ["pass", "call", "site", "time_ms", "app_pct", "mpi_pct", "count", "cov"],
                      callsite_out)
        if message_out:
            write_csv(out / "mpip_messages.csv",
                      ["pass", "call", "site", "count", "total_bytes", "avg_bytes", "sent_pct"],
                      message_out)
        print(f"{bench_variant}: time={len(time_out)} callsites={len(callsite_out)} "
              f"messages={len(message_out)} -> {out}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--results", default=os.environ.get("AURORA_LOG_DIR", "results/0.0.5"), type=Path,
                        help="results folder holding the *_mpip run folders")
    parser.add_argument("--output", default=None, type=Path,
                        help="folder receiving one subfolder per application variant")
    args = parser.parse_args()
    output = args.output or args.results / "profile_csv"
    collect(args.results, output)


if __name__ == "__main__":
    main()
