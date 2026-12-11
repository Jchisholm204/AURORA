#!/usr/bin/env python3
"""Loads the collected profiler CSVs for the plotting scripts.

Data flow (each stage reads only the output of the stage before it):
  benchmarks              results/<version>/<bench>_<variant>_{likwid,mpip,dynamorio}/
  collection scripts  ->  results/<version>/profile_csv/<bench>_<variant>/
  profile_data.py     ->  pandas tables used by profile_plots.py
  profile_plots.py    ->  results/<version>/profile_plots/<figure>.png + <figure>.csv

Application variants are named <bench>_<variant>, with variant "aurora" for the
AURORA build and "orig" for the baseline.
"""

import os
import sys
from collections import namedtuple

import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402

# ==========================================
# CONFIGURATION
# ==========================================
# Same results folder as the benchmarks and collectors (AURORA_LOG_DIR in scripts/env.sh)
RESULTS_DIR = os.environ.get("AURORA_LOG_DIR", "results/0.0.5")
CSV_DIR = os.path.join(RESULTS_DIR, "profile_csv")
OUTPUT_DIR = os.path.join(RESULTS_DIR, "profile_plots")

BENCHES = ["heatdis", "lulesh", "amg", "minivite", "hpccg", "graph500", "miniweather", "hpl", "hpcg", "lammps"]
VARIANTS = ["orig", "aurora"]
VARIANT_LABELS = {"orig": "Baseline", "aurora": "AURORA"}
BENCH_LABELS = {"heatdis": "Heat dist.", "lulesh": "LULESH", "amg": "AMG", "minivite": "miniVite",
                "hpccg": "HPCCG", "graph500": "Graph500", "miniweather": "miniWeather", "hpl": "HPL",
                "hpcg": "HPCG", "lammps": "LAMMPS"}
VARIANT_COLORS = {"orig": "#7f7f7f", "aurora": "#1f77b4"}

# Element colours: a figure showing several elements uses these in every figure,
# so each element keeps one colour. They are kept apart from the series colours.
ELEMENT_COLORS = {
    "Branch": "#8c564b",
    "FP ops (FLOPS_DP run)": "#9467bd",
    "FP ops (FLOPS_SP run)": "#e377c2",
    "Loads": "#2ca02c",
    "Stores": "#d62728",
    "L1 DTLB miss, L2 TLB hit": "#17becf",
    "L2 DTLB miss (page walk)": "#bcbd22",
    "ICACHE hits": "#1f77b4",
    "ICACHE misses": "#aec7e8",
    "DCACHE hits": "#ff7f0e",
    "DCACHE misses": "#ffbb78",
    "Mean": "#333333",
    "Median": "#8ea8c3",
    "Peak": "#d9b36c",
}
BENCH_COLORS = {"heatdis": "#1f77b4", "lulesh": "#ff7f0e", "amg": "#2ca02c", "minivite": "#d62728",
                "hpccg": "#9467bd", "graph500": "#8c564b", "miniweather": "#e377c2", "hpl": "#bcbd22",
                "hpcg": "#17becf", "lammps": "#393b79"}

# One plotted series per figure: a variant and the pass (checkpoint or restore) of its run.
# slug names the files, label names the legend.
Series = namedtuple("Series", "slug variant pass_name label color")
# Only the original (baseline) runs are plotted. The AURORA and VeLoC variants are
# still collected, but their figures are left out.
SERIES = [
    Series("orig", "orig", "checkpoint", "Baseline", "#7f7f7f"),
]

FIG_SIZE = (11, 5)
FONT_SIZE_AXIS_LABELS = 14
FONT_SIZE_TICKS = 12
FONT_SIZE_TITLE = 15
FONT_SIZE_LEGEND = 11
DPI = 300

# Raw events behind each plotted quantity, as LIKWID names them on this CPU
EVENT_BRANCH = ("BRANCH", "RETIRED_BRANCH_INSTR")
# Zen 2 has no single/double precision split: both groups count all FP ops in the same
# event, so each run gives total FP ops. The run-to-run difference is measurement noise.
EVENT_FLOPS = ("FLOPS_DP", "RETIRED_SSE_AVX_FLOPS_ALL")
EVENT_FLOPS_SP = ("FLOPS_SP", "RETIRED_SSE_AVX_FLOPS_ALL")
EVENT_LOADS = ("DATA", "LS_DISPATCH_LOADS")
EVENT_STORES = ("DATA", "LS_DISPATCH_STORES")
EVENT_INSTRUCTIONS = ("CPI", "RETIRED_INSTRUCTIONS")
EVENT_CYCLES = ("CPI", "CPU_CLOCKS_UNHALTED")
EVENT_DTLB_L1_MISS_L2_HIT = ("TLB", "L1_DTLB_MISS_ANY_L2_HIT")
EVENT_DTLB_L2_MISS = ("TLB", "L1_DTLB_MISS_ANY_L2_MISS")
EVENT_DATA_CACHE_ACCESSES = ("TLB", "DATA_CACHE_ACCESSES")
EVENT_DRAM_CHANNEL_0 = ("MEM", "DRAM_CHANNEL_0")
EVENT_DRAM_CHANNEL_1 = ("MEM", "DRAM_CHANNEL_1")
EVENT_ICACHE_FETCHES = ("ICACHE", "ICACHE_FETCHES")
EVENT_ICACHE_L2_REFILLS = ("ICACHE", "ICACHE_L2_REFILLS")
EVENT_ICACHE_SYSTEM_REFILLS = ("ICACHE", "ICACHE_SYSTEM_REFILLS")
EVENT_CACHE_DATA_ACCESSES = ("CACHE", "DATA_CACHE_ACCESSES")
EVENT_CACHE_DATA_REFILLS = ("CACHE", "DATA_CACHE_REFILLS_ALL")
# One DRAM channel count is one 64-byte transfer. LIKWID's derived "Memory data
# volume" metric applies an extra channel factor that gives ~74 GB/s on this
# two-channel machine, so the raw counts are used instead.
DRAM_BYTES_PER_COUNT = 64


def apply_publication_styles():
    plt.rcParams.update({
        "font.size": FONT_SIZE_TICKS,
        "axes.labelsize": FONT_SIZE_AXIS_LABELS,
        "axes.titlesize": FONT_SIZE_TITLE,
        "xtick.labelsize": FONT_SIZE_TICKS,
        "ytick.labelsize": FONT_SIZE_TICKS,
        "legend.fontsize": FONT_SIZE_LEGEND,
    })


def app_key(bench, variant):
    return f"{bench}_{variant}"


def read_profile_csv(app, name):
    """One CSV from profile_csv/<app>/, or None when the profiler produced none."""
    path = os.path.join(CSV_DIR, app, name)
    if not os.path.exists(path):
        print(f"Warning: missing {path}", file=sys.stderr)
        return None
    return pd.read_csv(path)


def likwid_table(app, group):
    """Rows of likwid_<group>.csv for an application, or None."""
    return read_profile_csv(app, f"likwid_{group}.csv")


def likwid_events(app, event, pass_name="checkpoint"):
    """Values of one raw event on every counted hardware thread, summed over ranks."""
    group, name = event
    table = likwid_table(app, group)
    if table is None:
        return float("nan")
    rows = table[(table["pass"] == pass_name) & (table["table"] == "event")
                 & (table["name"] == name)]
    values = pd.to_numeric(rows["value"], errors="coerce").dropna()
    return float(values.sum()) if len(values) else float("nan")


def likwid_events_error(app, event, pass_name="checkpoint"):
    """Run-to-run standard deviation of one raw event, summed over ranks and threads.

    The counters of different hardware threads are taken as independent, so their
    standard deviations add in quadrature. nan when the run count is below two.
    """
    group, name = event
    table = likwid_table(app, group)
    if table is None or "value_std" not in table.columns:
        return float("nan")
    rows = table[(table["pass"] == pass_name) & (table["table"] == "event")
                 & (table["name"] == name)]
    spreads = pd.to_numeric(rows["value_std"], errors="coerce").dropna()
    return float(np.sqrt((spreads ** 2).sum())) if len(spreads) else float("nan")


def likwid_metric_sum(app, metric, pass_name="checkpoint", rank="0"):
    """A derived metric summed over the hardware threads of one rank."""
    group, name = metric
    table = likwid_table(app, group)
    if table is None:
        return float("nan")
    rows = table[(table["pass"] == pass_name) & (table["table"] == "metric")
                 & (table["name"] == name) & (table["rank"].astype(str) == rank)]
    values = pd.to_numeric(rows["value"], errors="coerce").dropna()
    return float(values.sum()) if len(values) else float("nan")


def bandwidth_intervals(app, pass_name="checkpoint"):
    """Per-interval DRAM traffic of one run, from the BANDWIDTH timeline.

    Each interval covers the time since the previous LIKWID timestamp. The first
    interval (startup) and intervals much shorter than the median are dropped.
    Returns a DataFrame with interval, time_s, dt_s, bytes and gbs, or None.
    """
    table = read_profile_csv(app, "likwid_bandwidth_timeline.csv")
    if table is None:
        return None
    rows = table[table["pass"] == pass_name]
    if rows.empty:
        return None
    rows = rows.assign(value=pd.to_numeric(rows["value"], errors="coerce"))
    per_interval = (rows.groupby(["interval", "time_s"], as_index=False)["value"].sum()
                    .sort_values("time_s").reset_index(drop=True))
    per_interval["dt_s"] = per_interval["time_s"].diff()
    per_interval = per_interval.iloc[1:]
    per_interval = per_interval[per_interval["dt_s"] >= 0.5 * per_interval["dt_s"].median()]
    per_interval = per_interval.assign(
        bytes=per_interval["value"] * DRAM_BYTES_PER_COUNT,
        gbs=per_interval["value"] * DRAM_BYTES_PER_COUNT / per_interval["dt_s"] / 1e9)
    return per_interval[["interval", "time_s", "dt_s", "bytes", "gbs"]].reset_index(drop=True)


def dynamorio_footprint_bytes(app, pass_name="checkpoint"):
    """Bytes of distinct pages touched, summed over ranks (pages x page size)."""
    table = read_profile_csv(app, "dr_summary.csv")
    if table is None:
        return float("nan")
    rows = table[table["pass"] == pass_name]
    if rows.empty:
        return float("nan")
    return float((rows["pages"] * (2 ** rows["page_shift"])).sum())


def mpip_time(app, pass_name="checkpoint"):
    table = read_profile_csv(app, "mpip_time.csv")
    if table is None:
        return None
    return table[table["pass"] == pass_name]


def mpip_callsites(app, pass_name="checkpoint"):
    table = read_profile_csv(app, "mpip_callsites.csv")
    if table is None:
        return None
    return table[table["pass"] == pass_name]


def mpip_messages(app, pass_name="checkpoint"):
    table = read_profile_csv(app, "mpip_messages.csv")
    if table is None:
        return None
    return table[table["pass"] == pass_name]


def dynamorio_pages(app, pass_name="checkpoint"):
    table = read_profile_csv(app, "dr_pages.csv")
    if table is None:
        return None
    return table[table["pass"] == pass_name]


def save_figure(fig, path, data=None):
    """Writes the figure and, when given, the exact table it plots as <figure>.csv."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    fig.savefig(path, dpi=DPI)
    if data is not None:
        data.to_csv(os.path.splitext(path)[0] + ".csv", index=False)
    plt.close(fig)
    print(f"Saved {path}")
