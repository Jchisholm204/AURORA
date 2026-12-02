"""Shared loading, aggregation and styling for the profiler plots.

Collected data lives in <results>/profile_csv/<application>/, one folder per
application variant (heatdis_orig, lulesh_aurora, ...). Each folder holds one
CSV per profiler table, written by the collection scripts:

  likwid_summary.csv   likwid_timeline.csv
  dr_summary.csv       dr_pages.csv      dr_reuse.csv
  mpip_time.csv        mpip_aggregate.csv  mpip_messages.csv

A plot names a list of applications and a statistic from STATISTICS; the
registry maps the statistic to its file, column and aggregation, so the same
selector drives the bar, line and heatmap scripts.
"""

import os
import sys

import matplotlib
import pandas as pd

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import seaborn as sns  # noqa: E402
from matplotlib.ticker import MaxNLocator  # noqa: E402

# ==========================================
# CONFIGURATION - Adjust parameters here
# ==========================================
TESTS_VERSION = "0.0.5"
RESULTS_DIR = f"./results/{TESTS_VERSION}"
CSV_DIR = f"{RESULTS_DIR}/profile_csv"
OUTPUT_DIR = f"{RESULTS_DIR}/profile_plots"

# Show the title on every figure
SHOW_TITLE = True

# High-contrast publication palette and markers
CUSTOM_PALETTE = ["#1f77b4", "#d62728", "#2ca02c", "#9467bd", "#17becf", "#8c564b"]
CUSTOM_MARKERS = ["o", "D", "^", "s", "*", "P", "v", "X"]

# VISUAL CONFIGURATION (Paper-Ready Sizing)
FIG_SIZE = (8, 4)
FIG_SIZE_BAR = (10, 5)
FIG_SIZE_LINE = (9, 5)
FONT_SIZE_AXIS_LABELS = 16
FONT_SIZE_TICKS = 14
FONT_SIZE_TITLE = 16
FONT_SIZE_LEGEND = 12
DPI = 300
# ==========================================

BENCH_LABELS = {
    "heatdis": "Heatdis",
    "lulesh": "LULESH",
    "amg": "AMG",
    "minivite": "miniVite",
}
VARIANT_LABELS = {"orig": "Baseline", "aurora": "AURORA", "veloc": "VELOC"}
PASS_ORDER = ["checkpoint", "restore"]

# Statistics a chart can select. `agg` collapses the per-core/per-rank rows of
# one run: counts and rates add up, ratios and per-instruction values average.
# `scale` converts the stored column into the unit shown on the axis.
STATISTICS = {
    "cpi": {"source": "likwid", "group": "CPI", "column": "cpi",
            "agg": "mean", "label": "CPI", "fmt": ".2f"},
    "ipc": {"source": "likwid", "group": "CPI", "column": "ipc",
            "agg": "mean", "label": "IPC", "fmt": ".2f"},
    "flops_dp": {"source": "likwid", "group": "FLOPS_DP", "column": "dp_mflop_s",
                 "agg": "sum", "label": "DP MFLOP/s", "fmt": ".0f"},
    "memory_bandwidth": {"source": "likwid", "group": "MEM",
                         "column": "memory_bandwidth_mbytes_s",
                         "agg": "sum", "label": "Memory bandwidth", "unit": "MB/s",
                         "fmt": ".0f"},
    "cache_miss_ratio": {"source": "likwid", "group": "CACHE",
                         "column": "data_cache_miss_ratio",
                         "agg": "mean", "label": "Data cache miss ratio",
                         "fmt": ".3f"},
    "branch_misprediction": {"source": "likwid", "group": "BRANCH",
                             "column": "branch_misprediction_ratio",
                             "agg": "mean", "label": "Branch misprediction ratio",
                             "fmt": ".3f"},
    "dram_volume": {"source": "likwid", "group": "MEM",
                    "column": "memory_data_volume_gbytes",
                    "agg": "sum", "label": "Memory data volume", "unit": "GB",
                    "fmt": ".2f"},
    "dtlb_miss_ratio": {"source": "likwid", "group": "TLB",
                        "column": "l1_dtlb_miss_ratio",
                        "agg": "mean", "label": "L1 DTLB miss ratio", "fmt": ".4f"},
    "memory_references": {"source": "dr", "table": "summary",
                          "column": "total_refs", "agg": "sum",
                          "label": "Memory references", "unit": "millions",
                          "scale": 1e-6, "fmt": ".0f"},
    "working_set": {"source": "dr", "table": "summary",
                    "column": "pages", "agg": "sum",
                    "label": "Pages touched", "fmt": ".0f"},
    "mpi_time": {"source": "mpip", "table": "time", "rank": "*",
                 "column": "mpi_pct", "agg": "mean",
                 "label": "MPI time", "unit": "%", "fmt": ".1f"},
    "mpi_bytes": {"source": "mpip", "table": "messages", "rank": "*",
                  "column": "sum_bytes", "agg": "sum",
                  "label": "Data sent", "unit": "MB", "scale": 1e-6, "fmt": ".1f"},
}


def apply_publication_styles():
    """Sets global matplotlib parameters for publication-ready legibility."""
    plt.rcParams.update({
        'font.size': FONT_SIZE_TICKS,
        'axes.labelsize': FONT_SIZE_AXIS_LABELS,
        'axes.titlesize': FONT_SIZE_TITLE,
        'xtick.labelsize': FONT_SIZE_TICKS,
        'ytick.labelsize': FONT_SIZE_TICKS,
        'legend.fontsize': FONT_SIZE_LEGEND,
        'figure.autolayout': False
    })


def set_title(ax, title):
    if SHOW_TITLE:
        ax.set_title(title, fontsize=FONT_SIZE_TITLE)


def split_app(app):
    """Benchmark and variant of an application name, e.g. heatdis_aurora."""
    bench, variant = str(app).rsplit("_", 1)
    return bench, variant


def bench_label(bench):
    return BENCH_LABELS.get(bench, str(bench).capitalize())


def run_label(app, ptag):
    """Baseline, AURORA checkpoint or AURORA restore, without the benchmark."""
    _, variant = split_app(app)
    if variant == "orig":
        return "Baseline"
    return f"{VARIANT_LABELS.get(variant, variant)} {ptag}"


def series_label(app, ptag):
    """Legend label for one application pass, including the benchmark."""
    bench, variant = split_app(app)
    if variant == "orig":
        return f"{bench_label(bench)} baseline"
    return f"{bench_label(bench)} {VARIANT_LABELS.get(variant, variant)} {ptag}"


def ylabel(spec):
    unit = spec.get("unit")
    return f"{spec['label']} ({unit})" if unit else spec["label"]


def csv_path(app, profiler, table):
    return os.path.join(CSV_DIR, app, f"{profiler}_{table}.csv")


def load(app, profiler, table):
    """One application's table, with an `app` column added."""
    path = csv_path(app, profiler, table)
    if not os.path.exists(path):
        print(f"Warning: missing {path}", file=sys.stderr)
        return None
    df = pd.read_csv(path)
    df["app"] = app
    return df


def load_many(apps, profiler, table):
    """All selected applications' rows of one table, in selector order."""
    apps = list(dict.fromkeys(apps))
    frames = [frame for frame in (load(app, profiler, table) for app in apps)
              if frame is not None]
    if not frames:
        return None
    out = pd.concat(frames, ignore_index=True)
    out["app"] = pd.Categorical(out["app"], categories=apps, ordered=True)
    return out


def series_order(table):
    """(application, pass) pairs in selector order, checkpoint before restore."""
    return list(dict.fromkeys(zip(table["app"].astype(str), table["pass"])))


def aggregate_runs(df, spec):
    """One value per application and pass, plus the label columns charts need."""
    column = spec["column"]
    grouped = df.groupby(["app", "pass"], observed=True)[column]
    values = (grouped.sum(min_count=1) if spec["agg"] == "sum" else grouped.mean())
    table = values.rename("value").reset_index().dropna(subset=["value"])
    if table.empty:
        return None
    table["benchmark"] = [split_app(app)[0] for app in table["app"]]
    table["variant"] = [split_app(app)[1] for app in table["app"]]
    table["series"] = [run_label(app, ptag)
                       for app, ptag in zip(table["app"], table["pass"])]
    bench_order = list(dict.fromkeys(split_app(app)[0]
                                     for app in df["app"].cat.categories))
    table["benchmark"] = pd.Categorical(table["benchmark"], categories=bench_order,
                                        ordered=True)
    return table.sort_values(["app", "pass"], kind="stable")


def statistic_table(apps, statistic):
    """Aggregate of one statistic for every selected application and pass."""
    spec = STATISTICS[statistic]
    source = spec["source"]
    if source == "likwid":
        df = load_many(apps, "likwid", "summary")
    elif source == "dr":
        df = load_many(apps, "dr", spec["table"])
    else:
        df = load_many(apps, "mpip", spec["table"])
    if df is None or df.empty:
        return None
    if source == "likwid":
        df = df[df["group"] == spec["group"]]
    elif source == "mpip":
        df = df[df["rank"].astype(str) == spec["rank"]]
    table = aggregate_runs(df, spec)
    if table is None:
        return None
    table["value"] = table["value"] * spec.get("scale", 1.0)
    return table


def likwid_timeline_table(apps, statistic):
    """Per-interval metric, summed or averaged across the ranks and cores."""
    spec = STATISTICS[statistic]
    df = load_many(apps, "likwid", "timeline")
    if df is None or df.empty:
        return None
    df = df[df["group"] == spec["group"]]
    column = spec["column"]
    grouped = df.groupby(["app", "pass", "interval"], observed=True)[column]
    value = (grouped.sum(min_count=1) if spec["agg"] == "sum" else grouped.mean())
    elapsed = df.groupby(["app", "pass", "interval"], observed=True)[
        "total_runtime_s"].mean()
    table = pd.concat([value.rename("value"), elapsed.rename("elapsed")],
                      axis=1).reset_index().dropna(subset=["value"])
    return table.sort_values(["app", "pass", "interval"], kind="stable")


def dr_reuse_table(apps):
    """Cumulative reuse-distance curve of every selected application and pass."""
    df = load_many(apps, "dr", "reuse")
    if df is None or df.empty:
        return None
    rows = []
    for (app, ptag), sub in df.groupby(["app", "pass"], observed=True):
        counts = sub.groupby("log2_refs_since_last_access")["count"].sum().sort_index()
        if counts.sum() <= 0:
            continue
        cumulative = counts.cumsum() / counts.sum()
        for distance, value in cumulative.items():
            rows.append({"app": app, "pass": ptag, "distance": distance,
                         "value": value})
    return pd.DataFrame(rows) if rows else None


def mpip_callsite_table(apps):
    """Cumulative share of MPI time as callsites are added by decreasing cost."""
    df = load_many(apps, "mpip", "aggregate")
    if df is None or df.empty:
        return None
    rows = []
    for (app, ptag), sub in df.groupby(["app", "pass"], observed=True):
        per_call = sub.groupby("call")["time_ms"].sum().sort_values(ascending=False)
        if per_call.sum() <= 0:
            continue
        cumulative = per_call.cumsum() / per_call.sum()
        for position, value in enumerate(cumulative.values, start=1):
            rows.append({"app": app, "pass": ptag, "position": position,
                         "value": value})
    return pd.DataFrame(rows) if rows else None


def grouped_bar_data(table, benchmarks, series):
    """Values of every series at every benchmark, aligned with both orders."""
    return {name: [float(table[(table["benchmark"].astype(str) == bench)
                              & (table["series"] == name)]["value"].iloc[0])
                   if not table[(table["benchmark"].astype(str) == bench)
                                & (table["series"] == name)].empty else 0.0
                   for bench in benchmarks]
            for name in series}


def draw_bars(ax, table, spec, legend=True):
    """Grouped bars: benchmarks on x, one bar per run, or runs on x if only one."""
    benchmarks = list(dict.fromkeys(table["benchmark"].astype(str)))
    series = list(dict.fromkeys(table["series"]))
    values = grouped_bar_data(table, benchmarks, series)

    if len(benchmarks) > 1:
        labels = [bench_label(bench) for bench in benchmarks]
        width = 0.8 / max(1, len(series))
        peak = 0.0
        for index, name in enumerate(series):
            offset = (index - (len(series) - 1) / 2) * width
            ax.bar([i + offset for i in range(len(labels))], values[name],
                   width=width, color=CUSTOM_PALETTE[index % len(CUSTOM_PALETTE)],
                   edgecolor="black", label=name)
            peak = max([peak] + values[name])
        ax.set_xticks(range(len(labels)))
        ax.set_xticklabels(labels)
        ax.set_ylim(0, peak * 1.25 if peak > 0 else 1)
        if legend:
            ax.legend(title=None, loc="best")
    else:
        peak = 0.0
        for index, name in enumerate(series):
            value = values[name][0]
            ax.bar(index, value, width=0.7,
                   color=CUSTOM_PALETTE[index % len(CUSTOM_PALETTE)],
                   edgecolor="black")
            peak = max(peak, value)
        ax.set_xticks(range(len(series)))
        ax.set_xticklabels(series, rotation=15, ha="right")
        ax.set_ylim(0, peak * 1.15 if peak > 0 else 1)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=5))
    ax.set_xlabel("Benchmark" if len(benchmarks) > 1 else "Run",
                  fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_ylabel(ylabel(spec), fontsize=FONT_SIZE_AXIS_LABELS)


def bar_chart(apps, statistic, path):
    """One figure comparing a statistic across the selected applications."""
    table = statistic_table(apps, statistic)
    if table is None or table.empty:
        print(f"No data for {statistic}, skipped", file=sys.stderr)
        return False
    spec = STATISTICS[statistic]
    benchmarks = list(dict.fromkeys(table["benchmark"].astype(str)))
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE_BAR if len(benchmarks) > 1 else FIG_SIZE,
                           layout="constrained")
    draw_bars(ax, table, spec)
    set_title(ax, f"{spec['label']} across applications")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)
    return True


def line_chart(table, path, x, xlabel, ylabel_text, title, ylim=None, step=False):
    """One line per application pass, over a continuous x axis."""
    if table is None or table.empty:
        return False
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE_LINE, layout="constrained")
    for index, (app, ptag) in enumerate(series_order(table)):
        sub = table[(table["app"].astype(str) == app)
                    & (table["pass"] == ptag)].sort_values(x)
        style = {
            "marker": CUSTOM_MARKERS[index % len(CUSTOM_MARKERS)],
            "markersize": 5,
            "linewidth": 2,
            "color": CUSTOM_PALETTE[index % len(CUSTOM_PALETTE)],
            "label": series_label(app, ptag),
        }
        if step:
            ax.step(sub[x], sub["value"], where="post", **style)
        else:
            ax.plot(sub[x], sub["value"], **style)
    ax.set_xlabel(xlabel, fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_ylabel(ylabel_text, fontsize=FONT_SIZE_AXIS_LABELS)
    if ylim is not None:
        ax.set_ylim(*ylim)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=6))
    ax.legend(title=None, loc="best")
    set_title(ax, title)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)
    return True


def ensure_output():
    os.makedirs(OUTPUT_DIR, exist_ok=True)
