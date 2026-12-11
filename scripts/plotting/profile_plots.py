#!/usr/bin/env python3
"""Figures for the application characterisation (LIKWID, mpiP, DynamoRIO).

Reads only results/<version>/profile_csv/ (see profile_data.py). Each figure is a
single plot for one series (baseline, AURORA checkpoint, AURORA restore) and is
written with the table it plots, as a CSV next to it:
  profile_plots/likwid/   ops_by_app_<series>.png, ops_percent_<series>.png,
                          arithmetic_intensity_<series>.png,
                          memory_bandwidth_<series>.png, dram_traffic_<series>.png,
                          load_store_counts_<series>.png, ipc_<series>.png,
                          memory_used_<series>.png, load_store_ratio_<series>.png
  profile_plots/mpi/      mpi_time_share_<series>.png, mpi_calls_across_apps_<series>.png,
                          mpi_message_count_<series>.png, mpi_message_sizes_<series>.png
  profile_plots/dynamorio/heatmap_page_accesses_<bench>_<series>.png
"""

import os
import sys

import numpy as np
import pandas as pd
import matplotlib.pyplot as plt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from profile_data import (  # noqa: E402
    BENCH_COLORS, BENCH_LABELS, BENCHES, DRAM_BYTES_PER_COUNT, ELEMENT_COLORS, EVENT_BRANCH, EVENT_CYCLES,
    EVENT_CACHE_DATA_ACCESSES, EVENT_CACHE_DATA_REFILLS, EVENT_DATA_CACHE_ACCESSES,
    EVENT_DRAM_CHANNEL_0, EVENT_DRAM_CHANNEL_1, EVENT_DTLB_L1_MISS_L2_HIT, EVENT_DTLB_L2_MISS,
    EVENT_FLOPS, EVENT_FLOPS_SP, EVENT_ICACHE_FETCHES, EVENT_ICACHE_L2_REFILLS,
    EVENT_ICACHE_SYSTEM_REFILLS,
    EVENT_INSTRUCTIONS, EVENT_LOADS, EVENT_STORES, FIG_SIZE, FONT_SIZE_AXIS_LABELS,
    FONT_SIZE_TITLE, OUTPUT_DIR, SERIES, apply_publication_styles, app_key,
    bandwidth_intervals, dynamorio_footprint_bytes, dynamorio_pages, likwid_events,
    likwid_events_error, mpip_callsites,
    mpip_messages, mpip_time)

HEATMAP_CMAP = "magma"


def bench_labels():
    return [BENCH_LABELS[bench] for bench in BENCHES]


def series_app(series, bench):
    return app_key(bench, series.variant)


def save_plot(fig, area, filename, table):
    """Writes the figure to profile_plots/<area>/<filename> and its table as a CSV."""
    folder = os.path.join(OUTPUT_DIR, area)
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, filename)
    fig.savefig(path, dpi=300)
    table.to_csv(os.path.splitext(path)[0] + ".csv", index=False)
    plt.close(fig)
    print(f"Saved {path}")


def grouped_bars(area, filename, title, ylabel, categories, groups, note=None, yscale="linear"):
    """groups: list of (label, colour, values[, errors]), one bar per group in each category.
    errors, when given, draws error bars of that height on top of each bar."""
    fig, ax = plt.subplots(figsize=FIG_SIZE, layout="constrained")
    x = np.arange(len(categories))
    width = 0.8 / len(groups)
    table = pd.DataFrame({"app": categories})
    for index, group in enumerate(groups):
        label, colour, values = group[:3]
        errors = np.asarray(group[3], dtype=float) if len(group) > 3 else None
        offset = (index - (len(groups) - 1) / 2) * width
        ax.bar(x + offset, np.asarray(values, dtype=float), width=width, label=label, color=colour,
               yerr=errors, capsize=3 if errors is not None else 0,
               error_kw={"elinewidth": 1})
        table[label] = values
        if errors is not None:
            table[f"{label} std"] = errors
    ax.set_xticks(x)
    ax.set_xticklabels(categories)
    ax.set_ylabel(ylabel, fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_title(title, fontsize=FONT_SIZE_TITLE)
    ax.set_yscale(yscale)
    ax.grid(axis="y", alpha=0.3)
    if len(groups) > 1:
        ax.legend()
    if note:
        ax.set_xlabel(note, fontsize=9)
    save_plot(fig, area, filename, table)


def barh_calls(area, filename, title, groups, calls, note=None):
    """Horizontal bars of share of MPI time per MPI call. groups: (label, colour, shares)."""
    fig, ax = plt.subplots(figsize=(9, max(4, 0.5 * len(calls) + 2)), layout="constrained")
    y = np.arange(len(calls))
    height = 0.8 / len(groups)
    for index, (label, colour, shares) in enumerate(groups):
        offset = (index - (len(groups) - 1) / 2) * height
        ax.barh(y + offset, shares, height=height, label=label, color=colour)
    ax.set_yticks(y)
    ax.set_yticklabels(calls)
    ax.invert_yaxis()
    ax.set_xlabel("Share of MPI time (%)" + (f"\n{note}" if note else ""),
                  fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_title(title, fontsize=FONT_SIZE_TITLE)
    ax.grid(axis="x", alpha=0.3)
    if len(groups) > 1:
        ax.legend()
    table = pd.DataFrame({"call": calls, **{label: values for label, _, values in groups}})
    save_plot(fig, area, filename, table)


# ==========================================
# LIKWID
# ==========================================

OPS = [
    ("Branch", EVENT_BRANCH, ELEMENT_COLORS["Branch"]),
    ("FP ops (FLOPS_DP run)", EVENT_FLOPS, ELEMENT_COLORS["FP ops (FLOPS_DP run)"]),
    ("FP ops (FLOPS_SP run)", EVENT_FLOPS_SP, ELEMENT_COLORS["FP ops (FLOPS_SP run)"]),
    ("Loads", EVENT_LOADS, ELEMENT_COLORS["Loads"]),
    ("Stores", EVENT_STORES, ELEMENT_COLORS["Stores"]),
]


def figure_ops(series):
    groups = []
    for label, event, colour in OPS:
        values = [likwid_events(series_app(series, b), event, series.pass_name) / 1e9
                  for b in BENCHES]
        errors = [likwid_events_error(series_app(series, b), event, series.pass_name) / 1e9
                  for b in BENCHES]
        groups.append((label, colour, values, errors))
    grouped_bars("likwid", f"ops_by_app_{series.slug}.png",
                 f"Operation counts: {series.label}", "Events (billions)",
                 bench_labels(), groups)


def figure_ops_percent(series):
    """Each application's operations as a share of its total, one bar per element.

    The total is Branch + FP ops (FLOPS_DP run) + Loads + Stores. FP ops of the
    FLOPS_SP run are shown as their own bar against the same total: both FP groups
    count the same event on this CPU, so the two bars should agree within noise.
    Error bars are the run-to-run spread of each element, carried through the
    division (the total's error is taken as independent between elements).
    """
    elements = [("Branch", EVENT_BRANCH, ELEMENT_COLORS["Branch"]),
                ("FP ops (FLOPS_DP run)", EVENT_FLOPS, ELEMENT_COLORS["FP ops (FLOPS_DP run)"]),
                ("FP ops (FLOPS_SP run)", EVENT_FLOPS_SP, ELEMENT_COLORS["FP ops (FLOPS_SP run)"]),
                ("Loads", EVENT_LOADS, ELEMENT_COLORS["Loads"]),
                ("Stores", EVENT_STORES, ELEMENT_COLORS["Stores"])]
    total_events = [EVENT_BRANCH, EVENT_FLOPS, EVENT_LOADS, EVENT_STORES]

    shares = {label: [] for label, _, _ in elements}
    errors = {label: [] for label, _, _ in elements}
    totals, total_errors = [], []
    for bench in BENCHES:
        app = series_app(series, bench)
        values = [likwid_events(app, event, series.pass_name) for event in total_events]
        spreads = [likwid_events_error(app, event, series.pass_name) for event in total_events]
        total = float(np.sum(values))
        total_error = float(np.sqrt(np.sum(np.square(spreads))))
        totals.append(total)
        total_errors.append(total_error)
        for label, event, _ in elements:
            value = likwid_events(app, event, series.pass_name)
            spread = likwid_events_error(app, event, series.pass_name)
            if not np.isfinite(total) or total <= 0:
                shares[label].append(float("nan"))
                errors[label].append(float("nan"))
                continue
            share = 100 * value / total
            share_error = 100 * np.sqrt((spread / total) ** 2
                                        + (value * total_error / total ** 2) ** 2)
            shares[label].append(share)
            errors[label].append(share_error)

    groups = [(label, colour, shares[label], errors[label]) for label, _, colour in elements]
    grouped_bars("likwid", f"ops_percent_{series.slug}.png",
                 f"Operation mix: {series.label}", "Share of operations (%)", bench_labels(),
                 groups,
                 note="Share of Branch + FP ops (FLOPS_DP run) + Loads + Stores. "
                      "Error bars: run-to-run spread.")


def arithmetic_intensity(app, pass_name):
    """FP ops per byte moved to DRAM (rank 0 holds the socket's DRAM counters)."""
    flops = likwid_events(app, EVENT_FLOPS, pass_name)
    counts = (likwid_events(app, EVENT_DRAM_CHANNEL_0, pass_name)
              + likwid_events(app, EVENT_DRAM_CHANNEL_1, pass_name))
    if not np.isfinite(counts) or counts <= 0:
        return float("nan")
    return flops / (counts * DRAM_BYTES_PER_COUNT)


def figure_arithmetic_intensity(series):
    values = [arithmetic_intensity(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("likwid", f"arithmetic_intensity_{series.slug}.png",
                 f"Arithmetic intensity: {series.label}", "FP ops per DRAM byte",
                 bench_labels(), [(series.label, series.color, values)])


def figure_load_store_counts(series):
    loads = [likwid_events(series_app(series, b), EVENT_LOADS, series.pass_name) / 1e9
             for b in BENCHES]
    stores = [likwid_events(series_app(series, b), EVENT_STORES, series.pass_name) / 1e9
              for b in BENCHES]
    grouped_bars("likwid", f"load_store_counts_{series.slug}.png",
                 f"Full load and store counts: {series.label}", "Events (billions)",
                 bench_labels(),
                 [("Loads", ELEMENT_COLORS["Loads"], loads),
                  ("Stores", ELEMENT_COLORS["Stores"], stores)], yscale="log")


def instructions_per_cycle(app, pass_name):
    instructions = likwid_events(app, EVENT_INSTRUCTIONS, pass_name)
    cycles = likwid_events(app, EVENT_CYCLES, pass_name)
    return instructions / cycles if cycles else float("nan")


def load_store_ratio(app, pass_name):
    stores = likwid_events(app, EVENT_STORES, pass_name)
    return likwid_events(app, EVENT_LOADS, pass_name) / stores if stores else float("nan")


def memory_used_mib(app, pass_name):
    return dynamorio_footprint_bytes(app, pass_name) / 2 ** 20


def dram_bytes(app, pass_name):
    """Bytes moved to and from DRAM by the socket during the run (raw channel counts)."""
    counts = (likwid_events(app, EVENT_DRAM_CHANNEL_0, pass_name)
              + likwid_events(app, EVENT_DRAM_CHANNEL_1, pass_name))
    return counts * DRAM_BYTES_PER_COUNT if np.isfinite(counts) else float("nan")


def bandwidth_stats(app, pass_name):
    """Mean, median and peak DRAM bandwidth (GB/s) over the run's timeline intervals."""
    samples = bandwidth_intervals(app, pass_name)
    if samples is None or samples.empty:
        return float("nan"), float("nan"), float("nan")
    mean = samples["bytes"].sum() / samples["dt_s"].sum() / 1e9
    return mean, float(samples["gbs"].median()), float(samples["gbs"].max())


BANDWIDTH_STATS = [(label, ELEMENT_COLORS[label]) for label in ("Mean", "Median", "Peak")]


def figure_memory_bandwidth(series):
    stats = [bandwidth_stats(series_app(series, b), series.pass_name) for b in BENCHES]
    groups = [(label, colour, [row[index] for row in stats])
              for index, (label, colour) in enumerate(BANDWIDTH_STATS)]
    grouped_bars("likwid", f"memory_bandwidth_{series.slug}.png",
                 f"Memory bandwidth: {series.label}", "DRAM bandwidth (GB/s)",
                 bench_labels(), groups,
                 note="Mean over the run; median and peak of the 100 ms timeline intervals.")


def figure_dram_traffic(series):
    values = [dram_bytes(series_app(series, b), series.pass_name) / 1e9 for b in BENCHES]
    grouped_bars("likwid", f"dram_traffic_{series.slug}.png",
                 f"DRAM traffic: {series.label}", "DRAM traffic (GB)",
                 bench_labels(), [(series.label, series.color, values)],
                 note="Socket-wide DRAM channel counts x 64 B.")


def figure_tlb_misses(series):
    l1 = [likwid_events(series_app(series, b), EVENT_DTLB_L1_MISS_L2_HIT, series.pass_name) / 1e6
          for b in BENCHES]
    walks = [likwid_events(series_app(series, b), EVENT_DTLB_L2_MISS, series.pass_name) / 1e6
             for b in BENCHES]
    grouped_bars("likwid", f"tlb_misses_{series.slug}.png",
                 f"TLB misses: {series.label}", "Misses (millions)", bench_labels(),
                 [("L1 DTLB miss, L2 TLB hit", ELEMENT_COLORS["L1 DTLB miss, L2 TLB hit"], l1),
                  ("L2 DTLB miss (page walk)", ELEMENT_COLORS["L2 DTLB miss (page walk)"], walks)],
                 note="TLB group, summed over all ranks and hardware threads.", yscale="log")


def tlb_miss_rate(app, pass_name, event):
    accesses = likwid_events(app, EVENT_DATA_CACHE_ACCESSES, pass_name)
    misses = likwid_events(app, event, pass_name)
    return 1000 * misses / accesses if accesses else float("nan")


def figure_tlb_miss_rate(series):
    l1 = [tlb_miss_rate(series_app(series, b), series.pass_name, EVENT_DTLB_L1_MISS_L2_HIT)
          for b in BENCHES]
    walks = [tlb_miss_rate(series_app(series, b), series.pass_name, EVENT_DTLB_L2_MISS)
             for b in BENCHES]
    grouped_bars("likwid", f"tlb_miss_rate_{series.slug}.png",
                 f"TLB misses per data access: {series.label}",
                 "Misses per 1000 data cache accesses", bench_labels(),
                 [("L1 DTLB miss, L2 TLB hit", ELEMENT_COLORS["L1 DTLB miss, L2 TLB hit"], l1),
                  ("L2 DTLB miss (page walk)", ELEMENT_COLORS["L2 DTLB miss (page walk)"], walks)],
                 note="Data cache accesses from the TLB group (same run).", yscale="log")


def figure_ipc(series):
    values = [instructions_per_cycle(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("likwid", f"ipc_{series.slug}.png", f"Instructions per cycle: {series.label}",
                 "Instructions per cycle", bench_labels(), [(series.label, series.color, values)])


def figure_memory_used(series):
    values = [memory_used_mib(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("likwid", f"memory_used_{series.slug}.png",
                 f"Memory used: {series.label}",
                 "Distinct pages x page size (MiB)", bench_labels(),
                 [(series.label, series.color, values)])


def figure_load_store_ratio(series):
    values = [load_store_ratio(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("likwid", f"load_store_ratio_{series.slug}.png",
                 f"Load to store ratio: {series.label}", "Loads / stores", bench_labels(),
                 [(series.label, series.color, values)])


def cache_counts(app, pass_name):
    """ICACHE and DCACHE hits and misses of one application, summed over ranks and threads."""
    fetches = likwid_events(app, EVENT_ICACHE_FETCHES, pass_name)
    i_misses = (likwid_events(app, EVENT_ICACHE_L2_REFILLS, pass_name)
                + likwid_events(app, EVENT_ICACHE_SYSTEM_REFILLS, pass_name))
    d_accesses = likwid_events(app, EVENT_CACHE_DATA_ACCESSES, pass_name)
    d_misses = likwid_events(app, EVENT_CACHE_DATA_REFILLS, pass_name)
    return {"ICACHE hits": fetches - i_misses, "ICACHE misses": i_misses,
            "DCACHE hits": d_accesses - d_misses, "DCACHE misses": d_misses}


def hit_ratio(hits, misses):
    total = hits + misses
    return 100 * hits / total if total else float("nan")


def figure_cache_hitmiss(series):
    counts = [cache_counts(series_app(series, b), series.pass_name) for b in BENCHES]
    names = ["ICACHE hits", "ICACHE misses", "DCACHE hits", "DCACHE misses"]
    grouped_bars("likwid", f"cache_hitmiss_{series.slug}.png",
                 f"Cache hits and misses: {series.label}", "Counts (millions)", bench_labels(),
                 [(name, ELEMENT_COLORS[name], [c[name] / 1e6 for c in counts]) for name in names],
                 note="CACHE and ICACHE groups, summed over ranks and hardware threads. "
                      "ICACHE misses are L2 plus system refills; hits are fetches minus misses.",
                 yscale="log")


def figure_cache_hitratio(series):
    counts = [cache_counts(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("likwid", f"cache_hitratio_{series.slug}.png",
                 f"Cache hit ratios: {series.label}", "Hit ratio (%)", bench_labels(),
                 [("ICACHE hit ratio", ELEMENT_COLORS["ICACHE hits"],
                   [hit_ratio(c["ICACHE hits"], c["ICACHE misses"]) for c in counts]),
                  ("DCACHE hit ratio", ELEMENT_COLORS["DCACHE hits"],
                   [hit_ratio(c["DCACHE hits"], c["DCACHE misses"]) for c in counts])],
                 note="Hits / (hits + misses) per application, from the ICACHE and CACHE groups.")


# ==========================================
# mpiP
# ==========================================

def mpi_share_of_time(app, pass_name):
    time = mpip_time(app, pass_name)
    if time is None or time.empty:
        return float("nan")
    return float(time.loc[time["task"].astype(str) == "*", "mpi_pct"].mean())


def figure_mpi_time_share(series):
    values = [mpi_share_of_time(series_app(series, b), series.pass_name) for b in BENCHES]
    grouped_bars("mpi", f"mpi_time_share_{series.slug}.png",
                 f"MPI share of application time: {series.label}",
                 "MPI time (% of application time)", bench_labels(),
                 [(series.label, series.color, values)])


def call_shares(app, pass_name):
    """MPI call -> share of MPI time, summed over mpiP's top twenty call sites."""
    sites = mpip_callsites(app, pass_name)
    if sites is None or sites.empty:
        return pd.Series(dtype=float)
    return sites.groupby("call")["mpi_pct"].sum().sort_values(ascending=False)


def figure_calls_across_apps(series):
    shares = {bench: call_shares(series_app(series, bench), series.pass_name)
              for bench in BENCHES}
    calls = sorted({call for share in shares.values() for call in share.index})
    groups = []
    for bench in BENCHES:
        colour = BENCH_COLORS[bench]
        groups.append((BENCH_LABELS[bench], colour,
                       [float(shares[bench].get(call, 0.0)) for call in calls]))
    barh_calls("mpi", f"mpi_calls_across_apps_{series.slug}.png",
               f"MPI calls across applications: {series.label}", groups, calls,
               note="mpiP top twenty call sites only.")


MESSAGE_SIZE_EDGES = [0, 16, 64, 256, 1024, 4096, 16384, 65536, np.inf]
MESSAGE_SIZE_LABELS = ["<=16 B", "17-64 B", "65-256 B", "257 B-1 KiB", "1-4 KiB",
                       "4-16 KiB", "16-64 KiB", ">64 KiB"]


def message_size_counts(app, pass_name):
    """Messages per size range. mpiP gives one average size per call site, so each
    call site's messages are counted in the range of that average."""
    messages = mpip_messages(app, pass_name)
    if messages is None or messages.empty:
        return [0] * len(MESSAGE_SIZE_LABELS)
    ranges = pd.cut(messages["avg_bytes"], MESSAGE_SIZE_EDGES, labels=MESSAGE_SIZE_LABELS,
                    right=True, include_lowest=True)
    counts = messages.groupby(ranges, observed=False)["count"].sum()
    return [float(counts.get(label, 0)) for label in MESSAGE_SIZE_LABELS]


def message_count(app, pass_name):
    messages = mpip_messages(app, pass_name)
    if messages is None or messages.empty:
        return float("nan")
    return float(messages["count"].sum())


def figure_message_count(series):
    counts = [message_count(series_app(series, bench), series.pass_name) for bench in BENCHES]
    grouped_bars("mpi", f"mpi_message_count_{series.slug}.png",
                 f"Messages sent: {series.label}", "Messages sent", bench_labels(),
                 [(series.label, series.color, counts)],
                 note="mpiP top twenty call sites per table.", yscale="log")


def figure_message_sizes(series):
    groups = []
    for bench in BENCHES:
        counts = np.array(message_size_counts(series_app(series, bench), series.pass_name))
        total = counts.sum()
        share = 100 * counts / total if total else counts * np.nan
        groups.append((BENCH_LABELS[bench], BENCH_COLORS[bench], share))
    grouped_bars("mpi", f"mpi_message_sizes_{series.slug}.png",
                 f"Share of messages sent by size: {series.label}",
                 "Share of messages sent (%)", MESSAGE_SIZE_LABELS, groups,
                 note="mpiP per call site: each call site's messages are counted at its average size.")


# ==========================================
# DynamoRIO page accesses
# ==========================================

def page_heatmap(table, title, path):
    """One row per distinct page, ordered by address; one column per time chunk."""
    pages = np.sort(table["page"].unique())
    page_rank = pd.Series(np.arange(len(pages)), index=pages)
    chunks = int(table["chunk"].max()) + 1
    grid = np.zeros((len(pages), chunks))
    rank = table["page"].map(page_rank).astype(int).values
    np.add.at(grid, (rank, table["chunk"].astype(int).values), table["accesses"].values)

    fig, ax = plt.subplots(figsize=(8, 5), layout="constrained")
    image = ax.imshow(np.log10(grid + 1), aspect="auto", origin="lower",
                      cmap=HEATMAP_CMAP, interpolation="nearest")
    ax.grid(False)
    colorbar = fig.colorbar(image, ax=ax)
    colorbar.set_label("Accesses (log10)", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_xlabel("Time chunk (1M memory references)", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_ylabel(f"Page rank by address ({len(pages)} pages)", fontsize=FONT_SIZE_AXIS_LABELS)
    ax.set_title(title, fontsize=FONT_SIZE_TITLE)
    folder = os.path.dirname(path)
    os.makedirs(folder, exist_ok=True)
    fig.savefig(path, dpi=300)
    plt.close(fig)

    # Long form, nonzero cells only: page_rank, page, chunk, accesses
    cells = (table.assign(page_rank=table["page"].map(page_rank).astype(int))
             .groupby(["page_rank", "page", "chunk"], as_index=False)["accesses"].sum()
             .sort_values(["page_rank", "chunk"]))
    cells.to_csv(os.path.splitext(path)[0] + ".csv", index=False)
    print(f"Saved {path}")


def figure_page_heatmaps(series):
    for bench in BENCHES:
        table = dynamorio_pages(series_app(series, bench), series.pass_name)
        if table is None or table.empty:
            continue
        title = f"Page accesses: {BENCH_LABELS[bench]} ({series.label})"
        path = os.path.join(OUTPUT_DIR, "dynamorio",
                            f"heatmap_page_accesses_{bench}_{series.slug}.png")
        page_heatmap(table, title, path)


def main():
    apply_publication_styles()
    for series in SERIES:
        figure_ops(series)
        figure_ops_percent(series)
        figure_arithmetic_intensity(series)
        figure_load_store_counts(series)
        figure_ipc(series)
        figure_memory_bandwidth(series)
        figure_tlb_misses(series)
        figure_tlb_miss_rate(series)
        figure_cache_hitmiss(series)
        figure_cache_hitratio(series)
        figure_dram_traffic(series)
        figure_memory_used(series)
        figure_load_store_ratio(series)
        figure_mpi_time_share(series)
        figure_calls_across_apps(series)
        figure_message_count(series)
        figure_message_sizes(series)
        figure_page_heatmaps(series)


if __name__ == "__main__":
    main()
