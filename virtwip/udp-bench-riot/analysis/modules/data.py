# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""Loading the udp-bench-riot measurements (results.csv and rtt.csv of
run_benchmark.py) and summaries of them."""

from pathlib import Path

import polars as pl

ANALYSIS = Path(__file__).resolve().parent.parent  # analysis/
MEASUREMENTS = ANALYSIS.parent / "measurements"

STACK_ORDER = ["gnrc", "lwip", "virtwip"]

# Two loaders, for the two CSV formats of run_benchmark.py. Only one may be
# active: comment out the one you do not use.
#
# NEW (active): sweeps from usb-20261121-120548 on, columns pacing and
# pacing_us. From usb-20261201-113557 on the echo points are paced
# ping-pong (pacing "ping_pong": the next ping once the echo of the previous
# one is processed; pacing_us is only the echo timeout), one point per
# payload size; the figures expect that. Before, they were paced by a delay
# after each send (pacing "delay", one point per delay): a figure of such a
# sweep pools all its delays. Sweeps from usb-20261205 on have no pacing
# columns in rtt.csv (echo points only, always ping-pong): load_rtt takes
# them from results.csv.
# OLD (commented out): sweeps up to usb-20261120-174219 (in
# measurements-archive/), column delay_us. Every point was paced by a delay
# after each send, the one-way points too.
#
# Both give interval_us/interval_ms for the one-way points (null for the echo
# points). With the OLD loader the "interval" of a one-way point is really
# its delay.


def find_csv(arg: str | Path | None) -> Path:
    """results.csv of a measurement directory or file; None: the newest
    below MEASUREMENTS."""
    if arg is None:
        runs = sorted(MEASUREMENTS.glob("*/results.csv"))
        if not runs:
            raise SystemExit(f"no results.csv below {MEASUREMENTS}")
        return runs[-1]
    path = Path(arg)
    return path / "results.csv" if path.is_dir() else path


# --- NEW loader (pacing, pacing_us) -----------------------------------------------

POINT_KEYS = ["stack", "family", "mode", "pacing", "pacing_us", "udp_payload_size",
              "run"]  # one run of a point


def with_pacing(frame: pl.DataFrame) -> pl.DataFrame:
    """interval_us/interval_ms (pacing "interval": a send starts this often;
    the one-way points), null for the echo points (ping-pong: their
    pacing_us is only the echo timeout)."""
    return frame.with_columns(
        pl.when(pl.col("pacing") == "interval").then(pl.col("pacing_us")).alias("interval_us")
    ).with_columns((pl.col("interval_us") / 1000).alias("interval_ms"))


def load(csv: Path) -> pl.DataFrame:
    """Read results.csv: the successful points, with their pacing in µs and ms
    (with_pacing)."""
    return with_pacing(pl.read_csv(csv).filter(pl.col("status") == "ok"))


def load_rtt(csv: Path, points: pl.DataFrame) -> pl.DataFrame:
    """Read rtt.csv next to results.csv: the samples of the points in
    `points`, with the RTT in ms and the pacing in µs and ms (with_pacing).
    An rtt.csv without the pacing columns gets them from `points`."""
    samples = pl.read_csv(csv.parent / "rtt.csv")
    keys = [key for key in POINT_KEYS if key in samples.columns]
    point_keys = points.select(POINT_KEYS).unique()
    if point_keys.filter(pl.col("mode") == "echo").select(keys).is_duplicated().any():
        raise ValueError(f"{csv}: echo points that differ only in their pacing, "
                         "but rtt.csv has no pacing columns")
    return with_pacing(
        samples.join(point_keys, on=keys, how="inner")
        .with_columns((pl.col("rtt_us") / 1000).alias("rtt_ms"))
    )


# --- OLD loader (delay_us) -------------------------------------------------------
#
# POINT_KEYS = ["stack", "family", "mode", "delay_us", "udp_payload_size", "run"]  # one run of a point
#
#
# def with_pacing(frame: pl.DataFrame) -> pl.DataFrame:
#     """interval_us/interval_ms for the one-way points (really their delay,
#     see above)."""
#     return frame.with_columns(
#         pl.when(pl.col("mode") == "one_way").then(pl.col("delay_us")).alias("interval_us"),
#     ).with_columns((pl.col("interval_us") / 1000).alias("interval_ms"))
#
#
# def load(csv: Path) -> pl.DataFrame:
#     """Read results.csv: the successful points, with their pacing in µs and ms
#     (with_pacing)."""
#     return with_pacing(pl.read_csv(csv).filter(pl.col("status") == "ok"))
#
#
# def load_rtt(csv: Path, points: pl.DataFrame) -> pl.DataFrame:
#     """Read rtt.csv next to results.csv: the samples of the points in
#     `points`, with the RTT in ms and the pacing in µs and ms (with_pacing)."""
#     return with_pacing(
#         pl.read_csv(csv.parent / "rtt.csv")
#         .join(points.select(POINT_KEYS), on=POINT_KEYS, how="semi")
#         .with_columns((pl.col("rtt_us") / 1000).alias("rtt_ms"))
#     )


def stacks(data: pl.DataFrame) -> list[str]:
    """The stacks in `data`, in STACK_ORDER."""
    return [stack for stack in STACK_ORDER if stack in data["stack"].unique()]


def runs(data: pl.DataFrame) -> int:
    return data["run"].n_unique()


def run_medians(samples: pl.DataFrame, by: list[str]) -> pl.DataFrame:
    """The median RTT of each run of each group `by`."""
    return samples.group_by(*by, "run").agg(pl.col("rtt_ms").median())


def print_rtt_losses(echo_points: pl.DataFrame) -> None:
    """Per stack and family, over the echo points: the most echoes lost in
    one point (pings the server echoed whose echo the node never counted) and
    the most RTTs not reported (echoes the node counted whose RTT no ping
    carried), each also as a share of the point's pings or echoes."""
    summary = echo_points.with_columns(
        (pl.col("pings_received") - pl.col("echoes_received")).alias("lost")
    ).group_by("stack", "family").agg(
        pl.col("lost").max().alias("lost"),
        (100 * pl.col("lost") / pl.col("pings_received")).max().alias("lost_pct"),
        pl.col("rtts_not_reported").max().alias("not_reported"),
        (100 * pl.col("rtts_not_reported") / pl.col("echoes_received")).max()
        .alias("not_reported_pct"),
    ).sort(pl.col("stack").replace_strict(STACK_ORDER, list(range(len(STACK_ORDER))),
                                          default=len(STACK_ORDER)), "family")
    print("RTT (echo) points, most in one point:")
    print(f"  {'stack':8} {'family':6} {'echoes lost':>16} {'RTTs not reported':>18}")
    for row in summary.iter_rows(named=True):
        print(f"  {row['stack']:8} {row['family']:6} "
              f"{row['lost']:>6} ({row['lost_pct']:5.2f} %) "
              f"{row['not_reported']:>7} ({row['not_reported_pct']:5.2f} %)")
