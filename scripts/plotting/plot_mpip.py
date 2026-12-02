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

VERSION_ORDER = ["Baseline", "AURORA checkpoint", "AURORA restore"]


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


def ordered_versions(df):
    present = set(df["version"])
    return [version for version in VERSION_ORDER if version in present]


def load(prefix):
    path = os.path.join(CSV_DIR, prefix)
    if not os.path.exists(path):
        print(f"No CSV at {path}; run collection/mpip_collect.py first", file=sys.stderr)
        return None
    return pd.read_csv(path)


def grouped_bars(ax, data, order, xlabel, ylabel):
    """One bar per category and version, in the shared version order."""
    categories = list(dict.fromkeys(data["category"]))
    width = 0.8 / max(1, len(order))
    peak = 0.0
    for index, version in enumerate(order):
        series = data[data["version"] == version]
        values = [series.loc[series["category"] == c, "value"].sum()
                  for c in categories]
        peak = max([peak] + values)
        offset = (index - (len(order) - 1) / 2) * width
        ax.bar([i + offset for i in range(len(categories))], values,
               width=width, color=CUSTOM_PALETTE[index],
               edgecolor="black", label=version)
    ax.set_xticks(range(len(categories)))
    ax.set_xticklabels(categories, rotation=20, ha="right")
    ax.set_xlabel(xlabel, fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_ylabel(ylabel, fontsize=FONT_SIZE_AXIS_LABELS)
    ax.yaxis.set_major_locator(MaxNLocator(nbins=5))
    # Headroom so the legend never covers the tallest bar
    ax.set_ylim(0, peak * 1.35 if peak > 0 else 1)
    ax.legend(title=None, loc="best")


def mpi_fraction_plot(time_df, bench, path):
    """MPI time share of every task, one bar series per version."""
    tdf = time_df[time_df["rank"] != "*"].copy()
    tdf = tdf[tdf["mpi_pct"].notna()]
    if tdf.empty:
        return
    tdf["version"] = tdf["run"].map(series_label)
    tdf["category"] = tdf["rank"].astype(int).map(lambda r: f"task {r}")
    order = ordered_versions(tdf)
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE, layout="constrained")
    grouped_bars(ax, tdf.rename(columns={"mpi_pct": "value"}), order,
                 "MPI task", "MPI time (%)")
    set_title(ax, "MPI time fraction per task")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def aggregate_time_plot(aggregate_df, bench, path):
    """MPI time summed over the top callsites of each call."""
    adf = aggregate_df[aggregate_df["time_ms"].notna()].copy()
    if adf.empty:
        return
    adf["version"] = adf["run"].map(series_label)
    adf["category"] = adf["call"]
    totals = adf.groupby("category")["time_ms"].sum().sort_values(ascending=False)
    adf["category"] = pd.Categorical(adf["category"], categories=totals.index,
                                     ordered=True)
    order = ordered_versions(adf)
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE, layout="constrained")
    grouped_bars(ax, adf.rename(columns={"time_ms": "value"}), order,
                 "MPI call", "MPI time (ms)")
    set_title(ax, "MPI time by call")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def message_plot(message_df, bench, path):
    """Bytes sent by each MPI call, summed over the tasks."""
    mdf = message_df[message_df["rank"] != "*"].copy()
    mdf = mdf[mdf["sum_bytes"].notna()]
    if mdf.empty:
        return
    mdf["version"] = mdf["run"].map(series_label)
    mdf["category"] = mdf["call"]
    mdf["value"] = mdf["sum_bytes"] / 1e6
    totals = mdf.groupby("category")["value"].sum().sort_values(ascending=False)
    mdf["category"] = pd.Categorical(mdf["category"], categories=totals.index,
                                     ordered=True)
    order = ordered_versions(mdf)
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=FIG_SIZE, layout="constrained")
    grouped_bars(ax, mdf, order, "MPI call", "Data sent (MB)")
    set_title(ax, "MPI data sent by call")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def heatmap_plot(aggregate_df, bench, path):
    """Share of MPI time per call and version, as a heatmap."""
    adf = aggregate_df[aggregate_df["mpi_pct"].notna()].copy()
    if adf.empty:
        return
    adf["version"] = adf["run"].map(series_label)
    table = adf.pivot_table(index="call", columns="version", values="mpi_pct",
                            aggfunc="sum", fill_value=0)
    order = [v for v in ordered_versions(adf) if v in table.columns]
    table = table[order]
    table = table.loc[table.sum(axis=1).sort_values(ascending=False).index]
    sns.set_theme(style="white")
    apply_publication_styles()
    height = max(2.8, 0.9 * len(table) + 1.5)
    fig, ax = plt.subplots(figsize=(FIG_SIZE[0] * 0.7 + 0.6 * len(order), height),
                           layout="constrained")
    sns.heatmap(table, annot=True, fmt=".1f", cmap="viridis",
                linewidths=0.5, linecolor="white", ax=ax,
                cbar_kws={"label": "MPI time (%)"})
    ax.set_xlabel("")
    ax.set_ylabel("MPI call", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.tick_params(axis="x", rotation=0)
    ax.tick_params(axis="y", labelsize=FONT_SIZE_TICKS - 2)
    set_title(ax, "Share of MPI time by call")
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def main():
    time_df = load("mpip_time.csv")
    aggregate_df = load("mpip_aggregate.csv")
    message_df = load("mpip_messages.csv")
    if time_df is None or aggregate_df is None or message_df is None:
        return 1
    apply_publication_styles()

    for df in (time_df, aggregate_df, message_df):
        df["benchmark"] = df["run"].str.split("_").str[0]

    for bench in sorted(time_df["benchmark"].unique()):
        bench_dir = os.path.join(OUTPUT_DIR, bench)
        os.makedirs(bench_dir, exist_ok=True)
        mpi_fraction_plot(time_df[time_df["benchmark"] == bench], bench,
                          os.path.join(bench_dir, "mpip_mpi_fraction.png"))
        aggregate_time_plot(aggregate_df[aggregate_df["benchmark"] == bench], bench,
                            os.path.join(bench_dir, "mpip_aggregate_time.png"))
        message_plot(message_df[message_df["benchmark"] == bench], bench,
                     os.path.join(bench_dir, "mpip_message_bytes.png"))
        heatmap_plot(aggregate_df[aggregate_df["benchmark"] == bench], bench,
                     os.path.join(bench_dir, "mpip_heatmap.png"))

    print(f"Wrote mpiP plots to {OUTPUT_DIR}, one folder per benchmark")
    return 0


if __name__ == "__main__":
    sys.exit(main())
