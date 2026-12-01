import os
import sys

import matplotlib
import numpy as np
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

HEATMAP_PAGE_BINS = 128   # Page bins on the heatmap y axis (pages ranked by address)
HEATMAP_CMAP = "magma"

# Working-set trend smoothing, in DR time chunks (1M memory references each)
WORKING_SET_WINDOW = 21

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


def load():
    pages = pd.read_csv(os.path.join(CSV_DIR, "dr_pages.csv"))
    reuse = pd.read_csv(os.path.join(CSV_DIR, "dr_reuse.csv"))
    summary = pd.read_csv(os.path.join(CSV_DIR, "dr_summary.csv"))
    return pages, reuse, summary


def heatmap(df, title, path):
    """Pages are ranked by address, then binned, so the y axis is ordered memory."""
    pages = np.sort(df["page"].unique())
    page_index = {p: i for i, p in enumerate(pages)}
    n_bins = min(HEATMAP_PAGE_BINS, len(pages))
    bins = np.minimum((df["page"].map(page_index) * n_bins) // len(pages), n_bins - 1)
    chunks = int(df["chunk"].max()) + 1
    grid = np.zeros((n_bins, chunks))
    np.add.at(grid, (bins.astype(int), df["chunk"].astype(int)), df["accesses"].values)

    fig, ax = plt.subplots(figsize=FIG_SIZE, layout="constrained")
    image = ax.imshow(np.log10(grid + 1), aspect="auto", origin="lower",
                      cmap=HEATMAP_CMAP, interpolation=None)
    ax.grid(False)
    cbar = fig.colorbar(image, ax=ax)
    cbar.set_label("Accesses (log10)", fontsize=FONT_SIZE_AXIS_LABELS)
    cbar.ax.yaxis.set_major_locator(MaxNLocator(nbins=6))
    ax.set_xlabel("Time chunk (1M memory references)")
    ax.set_ylabel(f"Page index ({len(pages)} pages)")
    set_title(ax, title)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def working_set(df, title, path):
    """Distinct pages touched per chunk, smoothed, as the working set over time."""
    pages = df.groupby("chunk")["page"].nunique().sort_index()
    smooth = pages.rolling(WORKING_SET_WINDOW, center=True, min_periods=1).mean()
    fig, ax = plt.subplots(figsize=FIG_SIZE_LINE, layout="constrained")
    ax.plot(smooth.index, smooth.values, linewidth=2, color="#333333")
    ax.set_xlabel("Time chunk (1M memory references)")
    ax.set_ylabel(f"Distinct pages ({WORKING_SET_WINDOW}-chunk mean)")
    set_title(ax, title)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def reuse_curve(df):
    """Fraction of reuses whose distance (in references) is at most 2^bucket."""
    counts = df.groupby("log2_refs_since_last_access")["count"].sum().sort_index()
    return counts.cumsum() / counts.sum()


def reuse(df, title, path):
    cumulative = reuse_curve(df)
    fig, ax = plt.subplots(figsize=FIG_SIZE_LINE, layout="constrained")
    ax.step(cumulative.index, cumulative.values, where="post", marker="o",
            markersize=6, color="#333333")
    ax.set_xlabel("log2(memory references since last access)")
    ax.set_ylabel("Cumulative fraction")
    ax.set_ylim(0, 1.02)
    set_title(ax, title)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def reuse_compare(bench_reuse, runs, title, path):
    """One reuse curve per run, for the same benchmark and rank."""
    fig, ax = plt.subplots(figsize=FIG_SIZE_LINE, layout="constrained")
    markers = ["o", "D", "^", "s", "*", "P"]
    for i, run in enumerate(runs):
        r = bench_reuse[bench_reuse["run"] == run]
        if r.empty:
            continue
        cumulative = reuse_curve(r)
        ax.step(cumulative.index, cumulative.values, where="post",
                marker=markers[i % len(markers)], markersize=6, label=run)
    ax.set_xlabel("log2(memory references since last access)")
    ax.set_ylabel("Cumulative fraction")
    ax.set_ylim(0, 1.02)
    ax.legend(title="Run", loc="best", fontsize=FONT_SIZE_LEGEND)
    set_title(ax, title)
    plt.savefig(path, dpi=DPI)
    plt.close(fig)


def main():
    if not os.path.isdir(CSV_DIR):
        print(f"No CSVs at {CSV_DIR}; run collection/dynamorio_collect.py first",
              file=sys.stderr)
        return 1
    sns.set_theme(style="whitegrid")
    apply_publication_styles()
    os.makedirs(OUTPUT_DIR, exist_ok=True)
    pages, reuse_df, summary = load()
    summary["benchmark"] = summary["run"].str.split("_").str[0]
    pages["benchmark"] = pages["run"].str.split("_").str[0]
    reuse_df["benchmark"] = reuse_df["run"].str.split("_").str[0]

    for bench, bsummary in summary.groupby("benchmark"):
        bench_dir = os.path.join(OUTPUT_DIR, bench)
        os.makedirs(bench_dir, exist_ok=True)
        bpages = pages[pages["benchmark"] == bench]
        breuse = reuse_df[reuse_df["benchmark"] == bench]

        for (run, rank), _ in bsummary.groupby(["run", "rank"]):
            tag = f"{run}_rank{rank}"
            p = bpages[(bpages["run"] == run) & (bpages["rank"] == rank)]
            r = breuse[(breuse["run"] == run) & (breuse["rank"] == rank)]
            if p.empty:
                continue
            heatmap(p, f"{run}: page accesses over time",
                    os.path.join(bench_dir, f"{tag}_heatmap.png"))
            working_set(p, f"{run}: working set",
                        os.path.join(bench_dir, f"{tag}_working_set.png"))
            if not r.empty:
                reuse(r, f"{run}: reuse distance", os.path.join(bench_dir, f"{tag}_reuse.png"))

        for rank in sorted(bsummary["rank"].unique()):
            runs = sorted(bsummary[bsummary["rank"] == rank]["run"].unique())
            reuse_compare(breuse[breuse["rank"] == rank], runs,
                          f"{bench}: reuse distance by run (rank {rank})",
                          os.path.join(bench_dir, f"reuse_compare_rank{rank}.png"))

    print(f"Wrote plots to {OUTPUT_DIR}, one folder per benchmark")
    return 0


if __name__ == "__main__":
    sys.exit(main())
