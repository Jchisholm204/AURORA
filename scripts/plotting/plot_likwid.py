import os
import re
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

# Columns that are not metrics, or that only describe the measurement
SKIP_METRICS = {"gid", "metricscount", "cpucount", "total_runtime_s", "runtime_rdtsc_s",
                "runtime_unhalted_s", "clock_mhz", "intervals", "interval", "rank",
                "core"}
# Redundant per-second rates; counts and ratios are plotted instead
SKIP_SUFFIXES = ("_request_rate", "_miss_rate", "_misprediction_rate")

# High-contrast publication palette and markers
CUSTOM_PALETTE = ["#1f77b4", "#d62728", "#2ca02c", "#9467bd", "#17becf"]
CUSTOM_MARKERS = ["o", "D", "^", "s", "*", "P"]

# VISUAL CONFIGURATION (Paper-Ready Sizing)
FIG_SIZE = (8, 4)
FIG_SIZE_LINE = (8, 5)
FONT_SIZE_AXIS_LABELS = 16
FONT_SIZE_TICKS = 14
FONT_SIZE_TITLE = 16
FONT_SIZE_LEGEND = 12
DPI = 300
# ==========================================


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


def series_label(run):
    """Baseline, AURORA checkpoint, or AURORA restore, from the job name."""
    if "_orig" in run:
        return "Baseline"
    if "_restore" in run:
        return "AURORA restore"
    return "AURORA checkpoint"


def base_run(run):
    """Run name without the profiler marker and everything after it, so the
    runs of one job can be matched across LIKWID hardware groups."""
    return re.sub(r"_likwid_.*$", "", run)


DISPLAY_NAMES = {
    "cpi": "CPI",
    "ipc": "IPC",
    "cpi_based_on_uops": "CPI (uops)",
    "dp_mflop_s": "DP MFLOP/s",
    "memory_bandwidth_mbytes_s": "Memory bandwidth (MB/s)",
    "memory_data_volume_gbytes": "Memory data volume (GB)",
    "data_cache_requests": "Data cache requests",
    "data_cache_misses": "Data cache misses",
    "data_cache_miss_ratio": "Data cache miss ratio",
    "branch_rate": "Branch rate",
    "branch_misprediction_ratio": "Branch misprediction ratio",
    "instructions_per_branch": "Instructions per branch",
    "l1_dtlb_miss_ratio": "L1 DTLB miss ratio",
    "l2_dtlb_miss_ratio": "L2 DTLB miss ratio",
}


def display_name(metric):
    return DISPLAY_NAMES.get(metric, metric.replace("_", " ").capitalize())


def metric_columns(df):
    """Plottable metric columns for one group, in CSV order."""
    return [c for c in df.columns
            if c not in SKIP_METRICS and c not in ("run", "pass", "group", "benchmark")
            and not c.endswith(SKIP_SUFFIXES)
            and pd.api.types.is_numeric_dtype(df[c])]


def is_sum_metric(name):
    """Counts and rates add across cores; ratios and per-instruction values do not."""
    return any(key in name for key in
               ("bandwidth", "mflop", "gbytes", "volume", "requests", "misses", "rate"))


def ordered_runs(df):
    return sorted(df["run"].unique(), key=lambda r: (series_label(r) != "Baseline", r))


def aggregate_timeline(df, metric):
    """One row per interval: sum for counts, mean with min/max for per-core values."""
    if is_sum_metric(metric):
        agg = df.groupby(["interval", "total_runtime_s"], as_index=False)[metric].sum(
            min_count=1)
        return agg.rename(columns={metric: "value"})
    agg = df.groupby(["interval", "total_runtime_s"], as_index=False)[metric].agg(
        value="mean", low="min", high="max")
    return agg


def timeline_plot(bdf, group, bench, path):
    """One subplot per metric, one line per run, with core spread shaded."""
    gdf = bdf[bdf["group"] == group]
    metrics = [m for m in metric_columns(gdf) if gdf[m].notna().any()]
    if gdf.empty or not metrics:
        return
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, axes = plt.subplots(len(metrics), 1,
                             figsize=(FIG_SIZE[0], 2.4 * len(metrics) + 0.5),
                             sharex=True, layout="constrained")
    if len(metrics) == 1:
        axes = [axes]
    runs = ordered_runs(gdf)
    for ax, metric in zip(axes, metrics):
        for i, run in enumerate(runs):
            r = gdf[gdf["run"] == run]
            agg = aggregate_timeline(r, metric)
            color = CUSTOM_PALETTE[i % len(CUSTOM_PALETTE)]
            ax.plot(agg["total_runtime_s"], agg["value"],
                    marker=CUSTOM_MARKERS[i % len(CUSTOM_MARKERS)], markersize=4,
                    linewidth=2, color=color, label=series_label(run))
            if not is_sum_metric(metric):
                ax.fill_between(agg["total_runtime_s"], agg["low"], agg["high"],
                                color=color, alpha=0.15, linewidth=0)
        ax.set_ylabel(display_name(metric), fontsize=FONT_SIZE_TICKS)
        ax.yaxis.set_major_locator(MaxNLocator(nbins=5))
    axes[-1].set_xlabel("Elapsed time (s)")
    axes[0].legend(title="Version", loc="best", fontsize=FONT_SIZE_LEGEND)
    if SHOW_TITLE:
        fig.suptitle(f"{bench}: {group} timeline", fontsize=FONT_SIZE_TITLE)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def summary_plot(bdf, group, bench, path):
    """Mean of each metric per version, one subplot per metric."""
    gdf = bdf[bdf["group"] == group].copy()
    metrics = [m for m in metric_columns(gdf) if gdf[m].notna().any()]
    if gdf.empty or not metrics:
        return
    gdf["version"] = gdf["run"].map(series_label)
    order = [v for v in ["Baseline", "AURORA checkpoint", "AURORA restore"]
             if v in set(gdf["version"])]
    if not order:
        return
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, axes = plt.subplots(len(metrics), 1, sharex=True,
                             figsize=(FIG_SIZE_LINE[0], 2.2 * len(metrics) + 0.5),
                             layout="constrained")
    if len(metrics) == 1:
        axes = [axes]
    for index, (ax, metric) in enumerate(zip(axes, metrics)):
        if is_sum_metric(metric):
            values = gdf.groupby("version")[metric].sum(min_count=1)
        else:
            values = gdf.groupby("version")[metric].mean()
        values = values.reindex(order)
        ax.bar(range(len(order)), values.values,
               color=CUSTOM_PALETTE[:len(order)], edgecolor="black", width=0.7)
        ax.set_xticks(range(len(order)))
        ax.set_xticklabels(order, rotation=15)
        if index != len(metrics) - 1:
            ax.tick_params(labelbottom=False)
        ax.set_ylabel(display_name(metric), fontsize=FONT_SIZE_TICKS)
        ax.yaxis.set_major_locator(MaxNLocator(nbins=5))
    if SHOW_TITLE:
        fig.suptitle(f"{bench}: {group} summary", fontsize=FONT_SIZE_TITLE)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def core_spread_plot(bdf, bench, path):
    """CPI per core over time, one subplot per version, to expose core variance."""
    gdf = bdf[(bdf["group"] == "CPI") & bdf["cpi"].notna()]
    if gdf.empty:
        return
    runs = ordered_runs(gdf)
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, axes = plt.subplots(len(runs), 1,
                             figsize=(FIG_SIZE[0], 2.4 * len(runs) + 0.5),
                             sharex=True, layout="constrained")
    if len(runs) == 1:
        axes = [axes]
    for ax, run in zip(axes, runs):
        r = gdf[gdf["run"] == run]
        cores = sorted(r["core"].unique())
        for position, core in enumerate(cores):
            rc = r[r["core"] == core].sort_values("interval")
            ax.plot(rc["total_runtime_s"], rc["cpi"], marker="o", markersize=4,
                    linewidth=1.8,
                    color=plt.cm.viridis(position / max(1, len(cores) - 1)),
                    label=f"core {int(core)}")
        ax.set_ylabel("CPI", fontsize=FONT_SIZE_TICKS)
        if SHOW_TITLE:
            ax.set_title(series_label(run), fontsize=FONT_SIZE_TICKS + 1)
        ax.legend(loc="best", ncol=min(4, len(cores)),
                  fontsize=FONT_SIZE_LEGEND - 2)
    axes[-1].set_xlabel("Elapsed time (s)")
    if SHOW_TITLE:
        fig.suptitle(f"{bench}: CPI per core", fontsize=FONT_SIZE_TITLE)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def pick(columns, *needles):
    """First column whose name contains every needle."""
    for c in columns:
        if all(n in c for n in needles):
            return c
    return None


def roofline_plot(summary, bench, path):
    """Arithmetic intensity against achieved FLOP rate, summed across cores."""
    flops = summary[summary["group"] == "FLOPS_DP"].copy()
    mem = summary[summary["group"] == "MEM"].copy()
    if flops.empty or mem.empty:
        return
    flop_col = pick(flops.columns, "mflop")
    bw_col = pick(mem.columns, "bandwidth")
    if flop_col is None or bw_col is None:
        return
    flops = flops.groupby(["run", "pass"], as_index=False)[flop_col].sum(min_count=1)
    mem = mem.groupby(["run", "pass"], as_index=False)[bw_col].sum(min_count=1)
    flops["base"] = flops["run"].map(base_run)
    mem["base"] = mem["run"].map(base_run)
    joined = flops.merge(mem[["base", "pass", bw_col]], on=["base", "pass"], how="inner")
    joined = joined[(joined[bw_col] > 0) & joined[flop_col].notna()]
    if joined.empty:
        return
    joined["gflops"] = joined[flop_col] / 1000.0
    joined["intensity"] = joined[flop_col] / joined[bw_col]
    joined["version"] = joined["run"].map(series_label)

    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE_LINE, layout="constrained")
    markers = {"Baseline": "o", "AURORA checkpoint": "D", "AURORA restore": "^"}
    versions = [v for v in ["Baseline", "AURORA checkpoint", "AURORA restore"]
                if v in set(joined["version"])]
    for i, version in enumerate(versions):
        group = joined[joined["version"] == version]
        ax.scatter(group["intensity"], group["gflops"], s=90,
                   marker=markers.get(version, "o"),
                   color=CUSTOM_PALETTE[i % len(CUSTOM_PALETTE)],
                   label=version, edgecolor="black", zorder=3)
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlabel("Arithmetic intensity (FLOP per byte of DRAM traffic)")
    ax.set_ylabel("Achieved performance (GFLOP/s)")
    ax.legend(title="Version", loc="best", fontsize=FONT_SIZE_LEGEND)
    set_title(ax, f"{bench}: roofline points")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def main():
    timeline_path = os.path.join(CSV_DIR, "likwid_timeline.csv")
    summary_path = os.path.join(CSV_DIR, "likwid_summary.csv")
    if not os.path.exists(timeline_path):
        print(f"No CSVs at {CSV_DIR}; run collection/likwid_collect.py first", file=sys.stderr)
        return 1
    apply_publication_styles()

    timeline = pd.read_csv(timeline_path)
    summary = pd.read_csv(summary_path)
    for df in (timeline, summary):
        df["benchmark"] = df["run"].str.split("_").str[0]

    for bench in sorted(timeline["benchmark"].unique()):
        bench_dir = os.path.join(OUTPUT_DIR, bench)
        os.makedirs(bench_dir, exist_ok=True)
        btl = timeline[timeline["benchmark"] == bench]
        bsum = summary[summary["benchmark"] == bench]
        for group in sorted(btl["group"].unique()):
            timeline_plot(btl, group, bench,
                          os.path.join(bench_dir, f"likwid_{group}_timeline.png"))
            summary_plot(bsum, group, bench,
                         os.path.join(bench_dir, f"likwid_{group}_summary.png"))
        core_spread_plot(btl, bench, os.path.join(bench_dir, "likwid_CPI_cores.png"))
        roofline_plot(bsum, bench, os.path.join(bench_dir, "likwid_roofline.png"))

    print(f"Wrote LIKWID plots to {OUTPUT_DIR}, one folder per benchmark")
    return 0


if __name__ == "__main__":
    sys.exit(main())
