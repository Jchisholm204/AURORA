#!/usr/bin/env python3
"""Heatmaps of profiler data across applications.

Three matrices share this script, each with its own input pattern:

  * page accesses   one application pass per figure (DynamoRIO)
  * LIKWID          applications x metrics, and applications x cores
  * MPI calls       calls x applications, share of MPI time

The application list below is the selector; page heatmaps are emitted once per
application pass because the address space of each run is its own matrix.
"""

import os
import sys

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
import seaborn as sns

from profile_data import (FONT_SIZE_AXIS_LABELS, FONT_SIZE_TICKS, OUTPUT_DIR,
                          STATISTICS, apply_publication_styles, ensure_output,
                          load_many, series_label, set_title, split_app,
                          statistic_table)

# Applications to include in the cross-application matrices
APPS = [
    "heatdis_orig", "heatdis_aurora",
    "lulesh_orig", "lulesh_aurora",
    "amg_orig", "amg_aurora",
    "minivite_orig", "minivite_aurora",
]

# Page bins on the heatmap y axis (pages ranked by address)
HEATMAP_PAGE_BINS = 128
HEATMAP_CMAP = "magma"

# LIKWID statistics that make up the application fingerprint
FINGERPRINT_METRICS = [
    "cpi", "ipc", "flops_dp", "memory_bandwidth",
    "cache_miss_ratio", "branch_misprediction", "dram_volume", "dtlb_miss_ratio",
]


def heatmap_slug(app, ptag):
    """File-name fragment of one application pass, e.g. heatdis_aurora_restore."""
    bench, variant = split_app(app)
    if variant == "orig":
        return f"{bench}_baseline"
    return f"{bench}_{variant}_{ptag}"


def page_heatmap(df, title, path):
    """Pages are ranked by address, then binned, so the y axis is ordered memory."""
    pages = np.sort(df["page"].unique())
    page_index = {page: index for index, page in enumerate(pages)}
    n_bins = min(HEATMAP_PAGE_BINS, len(pages))
    bins = np.minimum((df["page"].map(page_index) * n_bins) // len(pages),
                      n_bins - 1)
    chunks = int(df["chunk"].max()) + 1
    grid = np.zeros((n_bins, chunks))
    np.add.at(grid, (bins.astype(int), df["chunk"].astype(int)), df["accesses"].values)

    fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
    image = ax.imshow(np.log10(grid + 1), aspect="auto", origin="lower",
                      cmap=HEATMAP_CMAP, interpolation=None)
    ax.grid(False)
    colorbar = fig.colorbar(image, ax=ax)
    colorbar.set_label("Accesses (log10)", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_xlabel("Time chunk (1M memory references)")
    ax.set_ylabel(f"Page index ({len(pages)} pages)")
    set_title(ax, title)
    plt.savefig(path, dpi=300)
    plt.close(fig)


def fingerprint(apps, path):
    """Applications x statistics, each column scaled to its own range."""
    order = []
    values = {}
    for metric in FINGERPRINT_METRICS:
        table = statistic_table(apps, metric)
        if table is None or table.empty:
            continue
        for _, row in table.iterrows():
            pair = (str(row["app"]), row["pass"])
            if pair not in values:
                values[pair] = {}
                order.append(pair)
            values[pair][metric] = row["value"]
    metrics = [metric for metric in FINGERPRINT_METRICS
               if any(metric in values[pair] for pair in order)]
    if not order or not metrics:
        return False

    frame = pd.DataFrame(
        [[values[pair].get(metric) for metric in metrics] for pair in order],
        index=[series_label(*pair) for pair in order],
        columns=[STATISTICS[metric]["label"] for metric in metrics])
    norm = frame.astype(float).copy()
    for column, metric in zip(frame.columns, metrics):
        low, high = frame[column].min(), frame[column].max()
        norm[column] = 0.0 if high == low else (frame[column] - low) / (high - low)
    annot = frame.astype(float).copy()
    for column, metric in zip(frame.columns, metrics):
        annot[column] = frame[column].map(
            lambda value: format(value, STATISTICS[metric]["fmt"]))

    sns.set_theme(style="white")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=(max(9.0, 1.1 * len(metrics) + 2.5),
                                    max(3.5, 0.45 * len(frame) + 2.0)),
                           layout="constrained")
    sns.heatmap(norm, annot=annot, fmt="", cmap="viridis",
                linewidths=0.5, linecolor="white", ax=ax,
                cbar_kws={"label": "Relative magnitude (per statistic)"})
    ax.set_xlabel("")
    ax.set_ylabel("Application", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.tick_params(axis="x", rotation=30)
    ax.tick_params(axis="y", labelsize=FONT_SIZE_TICKS - 2)
    set_title(ax, "Hardware profile fingerprint")
    plt.savefig(path, dpi=300)
    plt.close(fig)
    return True


def core_heatmap(apps, statistic, path):
    """Applications x core for one statistic, showing per-rank balance."""
    spec = STATISTICS[statistic]
    df = load_many(apps, "likwid", "summary")
    if df is None or df.empty:
        return False
    df = df[df["group"] == spec["group"]]
    per_core = df.groupby(["app", "pass", "core"], observed=True)[
        spec["column"]].mean()
    frame = per_core.unstack("core")
    if frame.empty:
        return False
    frame.index = [series_label(app, ptag) for app, ptag in frame.index]
    frame.columns = [f"core {int(core)}" for core in frame.columns]

    sns.set_theme(style="white")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=(max(8.0, 0.9 * len(frame.columns) + 3.0),
                                    max(3.5, 0.45 * len(frame) + 2.0)),
                           layout="constrained")
    sns.heatmap(frame, annot=True, fmt=spec["fmt"], cmap="viridis",
                linewidths=0.5, linecolor="white", ax=ax,
                cbar_kws={"label": spec["label"]})
    ax.set_xlabel("")
    ax.set_ylabel("Application", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.tick_params(axis="x", rotation=0)
    ax.tick_params(axis="y", labelsize=FONT_SIZE_TICKS - 2)
    set_title(ax, f"{spec['label']} per core")
    plt.savefig(path, dpi=300)
    plt.close(fig)
    return True


def mpi_call_heatmap(apps, path):
    """MPI calls x applications, share of MPI time."""
    df = load_many(apps, "mpip", "aggregate")
    if df is None or df.empty:
        return False
    df = df[df["mpi_pct"].notna()].copy()
    if df.empty:
        return False
    df["series"] = [series_label(app, ptag)
                    for app, ptag in zip(df["app"], df["pass"])]
    order = list(dict.fromkeys(df["series"]))
    pivot = df.pivot_table(index="call", columns="series", values="mpi_pct",
                           aggfunc="sum", fill_value=0)
    pivot = pivot[[name for name in order if name in pivot.columns]]
    pivot = pivot.loc[pivot.sum(axis=1).sort_values(ascending=False).index]

    sns.set_theme(style="white")
    apply_publication_styles()
    fig, ax = plt.subplots(figsize=(max(9.0, 0.8 * len(pivot.columns) + 3.0),
                                    max(3.5, 0.55 * len(pivot) + 2.0)),
                           layout="constrained")
    sns.heatmap(pivot, annot=True, fmt=".1f", cmap="viridis",
                linewidths=0.5, linecolor="white", ax=ax,
                cbar_kws={"label": "MPI time (%)"})
    ax.set_xlabel("")
    ax.set_ylabel("MPI call", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.tick_params(axis="x", rotation=30)
    ax.tick_params(axis="y", labelsize=FONT_SIZE_TICKS - 2)
    set_title(ax, "Share of MPI time by call")
    plt.savefig(path, dpi=300)
    plt.close(fig)
    return True


def main():
    ensure_output()
    apply_publication_styles()
    written = 0

    pages = load_many(APPS, "dr", "pages")
    if pages is not None and not pages.empty:
        for (app, ptag), sub in pages.groupby(["app", "pass"], observed=True):
            ranks = sorted(sub["rank"].unique())
            if len(ranks) > 1:
                print(f"{app} {ptag}: {len(ranks)} ranks, using rank {ranks[0]}")
            sub = sub[sub["rank"] == ranks[0]]
            path = os.path.join(
                OUTPUT_DIR,
                f"heatmap_page_accesses_{heatmap_slug(app, ptag)}.png")
            page_heatmap(sub, f"{series_label(app, ptag)}: page accesses over time",
                         path)
            written += 1

    written += 1 if fingerprint(APPS, os.path.join(
        OUTPUT_DIR, "heatmap_likwid_fingerprint.png")) else 0
    written += 1 if core_heatmap(APPS, "cpi", os.path.join(
        OUTPUT_DIR, "heatmap_likwid_cpi_per_core.png")) else 0
    written += 1 if mpi_call_heatmap(APPS, os.path.join(
        OUTPUT_DIR, "heatmap_mpi_call_share.png")) else 0

    if not written:
        print("No heatmaps written; run the collection scripts first",
              file=sys.stderr)
        return 1
    print(f"Wrote {written} heatmaps to {OUTPUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
