#!/usr/bin/env python3
"""Plots DynamoRIO page_timeline results from the CSVs written by collection/dynamorio_collect.py.

For every benchmark, run and rank, writes to <AURORA_LOG_DIR>/profile_plots/<benchmark>/:
  <run>_rank<r>_heatmap.png   accesses per page (y) over time chunks (x)
  <run>_rank<r>_activity.png  accesses per time chunk
  <run>_rank<r>_reuse.png     cumulative fraction of accesses by reuse distance
Plus one comparison plot per rank across the benchmark's runs: reuse_compare_rank<r>.png
The benchmark is the first token of the run name (heatdis, lulesh, amg, minivite).
"""

import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
import pandas as pd  # noqa: E402

LOG_DIR = os.environ.get("AURORA_LOG_DIR", os.path.join(os.getcwd(), "results/0.0.5"))
CSV_DIR = os.path.join(LOG_DIR, "profile_csv")
PLOT_DIR = os.path.join(LOG_DIR, "profile_plots")

HEATMAP_PAGE_BINS = 128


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
    chunks = df["chunk"].max() + 1
    grid = np.zeros((n_bins, chunks))
    np.add.at(grid, (bins.astype(int), df["chunk"].astype(int)), df["accesses"].values)

    fig, ax = plt.subplots(figsize=(10, 6))
    image = ax.imshow(
        np.log10(grid + 1), aspect="auto", origin="lower", cmap="viridis",
        extent=[0, chunks, 0, n_bins],
    )
    ax.set_xlabel("Time chunk (memory references per chunk)")
    ax.set_ylabel(f"Pages by address ({len(pages)} touched, {n_bins} bins)")
    ax.set_title(title)
    cbar = fig.colorbar(image, ax=ax)
    cbar.set_label("log10(accesses + 1)")
    fig.tight_layout()
    fig.savefig(path, dpi=120)
    plt.close(fig)


def activity(df, title, path):
    per_chunk = df.groupby("chunk")["accesses"].sum()
    fig, ax = plt.subplots(figsize=(10, 4))
    ax.plot(per_chunk.index, per_chunk.values, marker="o")
    ax.set_xlabel("Time chunk")
    ax.set_ylabel("Memory accesses")
    ax.set_title(title)
    ax.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(path, dpi=120)
    plt.close(fig)


def reuse_curve(df):
    """Fraction of reuses whose distance (in references) is at most 2^bucket."""
    counts = df.groupby("log2_refs_since_last_access")["count"].sum().sort_index()
    cumulative = counts.cumsum() / counts.sum()
    return cumulative


def reuse(df, title, path):
    cumulative = reuse_curve(df)
    fig, ax = plt.subplots(figsize=(8, 4.5))
    ax.step(cumulative.index, cumulative.values, where="post", marker="o")
    ax.set_xlabel("log2(memory references since the page was last accessed)")
    ax.set_ylabel("Cumulative fraction of re-accesses")
    ax.set_title(title)
    ax.set_ylim(0, 1.02)
    ax.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(path, dpi=120)
    plt.close(fig)


def main():
    if not os.path.isdir(CSV_DIR):
        print(f"No CSVs at {CSV_DIR}; run collection/dynamorio_collect.py first",
              file=sys.stderr)
        return 1
    pages, reuse_df, summary = load()
    summary["benchmark"] = summary["run"].str.split("_").str[0]
    pages["benchmark"] = pages["run"].str.split("_").str[0]
    reuse_df["benchmark"] = reuse_df["run"].str.split("_").str[0]

    for bench, bsummary in summary.groupby("benchmark"):
        bench_dir = os.path.join(PLOT_DIR, bench)
        os.makedirs(bench_dir, exist_ok=True)
        bpages = pages[pages["benchmark"] == bench]
        breuse = reuse_df[reuse_df["benchmark"] == bench]

        for (run, rank), _ in bsummary.groupby(["run", "rank"]):
            tag = f"{run}_rank{rank}"
            p = bpages[(bpages["run"] == run) & (bpages["rank"] == rank)]
            r = breuse[(breuse["run"] == run) & (breuse["rank"] == rank)]
            if p.empty:
                continue
            heatmap(p, f"{tag}: page accesses over time",
                    os.path.join(bench_dir, f"{tag}_heatmap.png"))
            activity(p, f"{tag}: accesses per time chunk",
                     os.path.join(bench_dir, f"{tag}_activity.png"))
            if not r.empty:
                reuse(r, f"{tag}: reuse distance", os.path.join(bench_dir, f"{tag}_reuse.png"))

        for rank in sorted(bsummary["rank"].unique()):
            fig, ax = plt.subplots(figsize=(8, 4.5))
            for run in sorted(bsummary["run"].unique()):
                r = breuse[(breuse["run"] == run) & (breuse["rank"] == rank)]
                if r.empty:
                    continue
                cumulative = reuse_curve(r)
                ax.step(cumulative.index, cumulative.values, where="post", marker="o", label=run)
            ax.set_xlabel("log2(memory references since the page was last accessed)")
            ax.set_ylabel("Cumulative fraction of re-accesses")
            ax.set_title(f"{bench}: reuse distance by run, rank {rank}")
            ax.set_ylim(0, 1.02)
            ax.grid(alpha=0.3)
            ax.legend(fontsize=7)
            fig.tight_layout()
            fig.savefig(os.path.join(bench_dir, f"reuse_compare_rank{rank}.png"), dpi=120)
            plt.close(fig)

    print(f"Wrote plots to {PLOT_DIR}, one folder per benchmark")
    return 0


if __name__ == "__main__":
    sys.exit(main())
