#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""Markdown tables of a sweep for the README and the status document.

Usage:
    .venv/bin/python tables.py [MEASUREMENT_DIR_OR_CSV] [--interval MS] [--sizes "16 1024"]

Without an argument the newest ../measurements/*/results.csv is used.

RTT (echo points, ping-pong): median and interquartile range of all RTT
samples of a point (rtt.csv, all runs together), and the range of the run medians if the
point was measured more than once. Goodput and achieved send rate (one-way
points): the median over the runs, and the lowest share of pings received.
"""

import argparse

import polars as pl

from modules.data import find_csv, load, load_rtt, stacks


def _range(low: float, high: float, digits: int) -> str:
    return f"{low:.{digits}f}–{high:.{digits}f}"


def rtt_table(samples: pl.DataFrame, sizes: list[int]) -> str:
    """RTT [ms] per stack and family (rows) and UDP payload size (columns)."""
    data = samples
    per_point = data.group_by("stack", "family", "udp_payload_size").agg(
        pl.col("rtt_ms").median().alias("median"),
        pl.col("rtt_ms").quantile(0.25).alias("p25"),
        pl.col("rtt_ms").quantile(0.75).alias("p75"),
        pl.col("run").n_unique().alias("runs"),
    )
    run_medians = (
        data.group_by("stack", "family", "udp_payload_size", "run").agg(pl.col("rtt_ms").median())
        .group_by("stack", "family", "udp_payload_size")
        .agg(pl.col("rtt_ms").min().alias("run_min"), pl.col("rtt_ms").max().alias("run_max"))
    )
    per_point = per_point.join(run_medians, on=["stack", "family", "udp_payload_size"])

    lines = ["| stack | family | " + " | ".join(f"{size} B" for size in sizes) + " |",
             "|---|---|" + "---|" * len(sizes)]
    for stack in stacks(per_point):
        for family in sorted(per_point.filter(pl.col("stack") == stack)["family"].unique(),
                             reverse=True):  # ipv6 first
            cells = []
            for size in sizes:
                row = per_point.filter((pl.col("stack") == stack) & (pl.col("family") == family)
                                       & (pl.col("udp_payload_size") == size))
                if row.is_empty():
                    cells.append("")
                    continue
                r = row.row(0, named=True)
                cell = f"{r['median']:.1f} (IQR {_range(r['p25'], r['p75'], 1)})"
                if r["runs"] > 1:
                    cell += f", runs {_range(r['run_min'], r['run_max'], 1)}"
                cells.append(cell)
            lines.append(f"| {stack} | {family} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def rate_table(points: pl.DataFrame, interval_ms: float, sizes: list[int]) -> str:
    """Goodput [kB/s] and achieved send rate [pkt/s] of the one-way points,
    median over the runs."""
    data = (
        points.filter((pl.col("mode") == "one_way") & (pl.col("interval_ms") == interval_ms))
        .with_columns((pl.col("goodput_Bps") / 1000).alias("kBps"),
                      pl.col("pings_sent_per_s").alias("pkt_s"),
                      (100 * pl.col("pings_received") / pl.col("pings_sent"))
                      .floor().cast(pl.Int64).alias("received_pct"))
        .group_by("stack", "family", "udp_payload_size")
        .agg(pl.col("kBps").median(), pl.col("pkt_s").median(),
             pl.col("received_pct").min().alias("received_pct_min"))
    )
    lines = ["| stack | family | " + " | ".join(f"{size} B" for size in sizes) + " |",
             "|---|---|" + "---|" * len(sizes)]
    for stack in stacks(data):
        for family in sorted(data.filter(pl.col("stack") == stack)["family"].unique(),
                             reverse=True):
            cells = []
            for size in sizes:
                row = data.filter((pl.col("stack") == stack) & (pl.col("family") == family)
                                  & (pl.col("udp_payload_size") == size))
                if row.is_empty():
                    cells.append("")
                    continue
                r = row.row(0, named=True)
                cells.append(f"{r['kBps']:.1f} kB/s, {r['pkt_s']:.0f} pkt/s "
                             f"(≥ {r['received_pct_min']} % received)")
            lines.append(f"| {stack} | {family} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("measurement", nargs="?",
                        help="measurement directory or results.csv (default: newest)")
    parser.add_argument("--interval", type=float, default=0,
                        help="interval of the goodput table in ms (default: %(default)s)")
    parser.add_argument("--sizes", type=lambda text: [int(n) for n in text.split()],
                        help="UDP payload sizes (default: the smallest and the largest "
                             "measured)")
    args = parser.parse_args()

    csv = find_csv(args.measurement)
    points = load(csv)
    samples = load_rtt(csv, points)
    if args.sizes is None:
        args.sizes = sorted({points["udp_payload_size"].min(), points["udp_payload_size"].max()})
    print(f"<!-- {csv} -->\n")
    print("RTT [ms] (ping-pong):\n")
    print(rtt_table(samples, args.sizes) + "\n")
    print(f"Goodput at interval {args.interval:g} ms:\n")
    print(rate_table(points, args.interval, args.sizes))


if __name__ == "__main__":
    main()
