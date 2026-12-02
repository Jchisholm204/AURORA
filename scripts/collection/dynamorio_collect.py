#!/usr/bin/env python3
"""Collects DynamoRIO page_timeline client output into per-application CSVs.

Reads <AURORA_LOG_DIR>/<application>_dynamorio/<run>_dynamorio/rank<r>/
directories written by profilers/dynamorio_client/page_timeline.c, sums the
per-thread files of each rank, and writes three CSVs per application to
<AURORA_LOG_DIR>/profile_csv/<application>/:
  dr_pages.csv    run, pass, rank, chunk, page, accesses
  dr_reuse.csv    run, pass, rank, log2_refs_since_last_access, count
  dr_summary.csv  run, pass, rank, total_refs, chunk_refs, page_shift, chunks, pages
"""

import csv
import glob
import os
import re
import sys
from collections import defaultdict

LOG_DIR = os.environ.get("AURORA_LOG_DIR", os.path.join(os.getcwd(), "results/0.0.5"))
OUT_DIR = os.path.join(LOG_DIR, "profile_csv")

PROFILER_SUFFIX = "_dynamorio"
RUN_RE = re.compile(r"^(?P<run>.+)_dynamorio$")
SUMMARY_RE = re.compile(
    r"total_refs=(\d+) chunk_refs=(\d+) page_shift=(\d+)")


def pass_name(run):
    """Checkpoint or restore pass, from the job name suffix."""
    return "restore" if "_restore" in run else "checkpoint"


def read_rank(rank_dir):
    """Sums the per-thread files of one rank."""
    pages = defaultdict(int)
    reuse = defaultdict(int)
    total_refs = chunk_refs = page_shift = 0
    for path in glob.glob(os.path.join(rank_dir, "pages_t*.csv")):
        with open(path, newline="") as f:
            for row in csv.DictReader(f):
                key = (int(row["chunk"]), int(row["page"]))
                pages[key] += int(row["accesses"])
    for path in glob.glob(os.path.join(rank_dir, "reuse_t*.csv")):
        with open(path) as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                if line.startswith("#"):
                    m = SUMMARY_RE.search(line)
                    if m:
                        total_refs += int(m.group(1))
                        chunk_refs = int(m.group(2))
                        page_shift = int(m.group(3))
                    continue
                if line.startswith("log2"):
                    continue
                bucket, count = line.split(",")
                reuse[int(bucket)] += int(count)
    return pages, reuse, total_refs, chunk_refs, page_shift


def main():
    # Only directories that actually hold rank output are runs; the job
    # directory above them also ends in _dynamorio but has no rank* children.
    rank_dirs = sorted(glob.glob(os.path.join(LOG_DIR, "**", "*_dynamorio", "rank*"),
                                 recursive=True))
    run_dirs = sorted({os.path.dirname(path) for path in rank_dirs})
    if not run_dirs:
        print(f"No DynamoRIO runs found under {LOG_DIR}", file=sys.stderr)
        return 1

    by_app = defaultdict(list)
    for run_dir in run_dirs:
        app_variant = os.path.basename(run_dir)[:-len(PROFILER_SUFFIX)]  # "heatdis_aurora" from "heatdis_aurora_dynamorio"
        app = os.path.join(os.path.basename(os.path.dirname(run_dir)), app_variant)  # "heatdis_aurora_dynamorio"
        by_app[app].append(run_dir)

    for app in sorted(by_app):
        app_dir = os.path.join(OUT_DIR, app)
        os.makedirs(app_dir, exist_ok=True)
        with open(os.path.join(app_dir, "dr_pages.csv"), "w", newline="") as fp, \
                open(os.path.join(app_dir, "dr_reuse.csv"), "w", newline="") as fr, \
                open(os.path.join(app_dir, "dr_summary.csv"), "w", newline="") as fs:
            wp = csv.writer(fp)
            wr = csv.writer(fr)
            ws = csv.writer(fs)
            wp.writerow(["run", "pass", "rank", "chunk", "page", "accesses"])
            wr.writerow(["run", "pass", "rank", "log2_refs_since_last_access", "count"])
            ws.writerow(["run", "pass", "rank", "total_refs", "chunk_refs",
                         "page_shift", "chunks", "pages"])

            for run_dir in by_app[app]:
                run = RUN_RE.match(os.path.basename(run_dir)).group("run")
                ptag = pass_name(run)
                for rank_dir in sorted(glob.glob(os.path.join(run_dir, "rank*"))):
                    rank = int(os.path.basename(rank_dir)[len("rank"):])
                    pages, reuse, total, chunk_refs, page_shift = read_rank(rank_dir)
                    chunks = {c for c, _ in pages}
                    page_set = {p for _, p in pages}
                    for (chunk, page), count in sorted(pages.items()):
                        wp.writerow([run, ptag, rank, chunk, page, count])
                    for bucket, count in sorted(reuse.items()):
                        wr.writerow([run, ptag, rank, bucket, count])
                    ws.writerow([run, ptag, rank, total, chunk_refs, page_shift,
                                 len(chunks), len(page_set)])
                    print(f"{app}: {run} rank{rank}: refs={total} "
                          f"chunks={len(chunks)} pages={len(page_set)}")

    print(f"Wrote DynamoRIO CSVs for {len(by_app)} applications to {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
