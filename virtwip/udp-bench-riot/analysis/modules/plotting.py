# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""Building blocks of the udp-bench-riot figures (plots.ipynb):
axes, legends, RTT lines and saving."""

from pathlib import Path

import matplotlib
import matplotlib.pyplot as plt
import numpy as np
import polars as pl
import seaborn as sns

from modules import design
from modules.data import runs

SIZE_PANELS = [16, 256, 1024]  # UDP payload sizes [B] with a panel of their own
# one-way points: a send starts this often (or back to back if it cannot)
INTERVAL_LABEL = "interval [ms]"
# one-way points on the goodput axis: the offered rate, 1 / interval
RATE_LABEL = "send rate [packets/s]"
# interval 0 (back to back) has no finite rate: drawn this factor right of the
# largest finite rate and labelled BACK_TO_BACK_LABEL
BACK_TO_BACK_FACTOR = 3
BACK_TO_BACK_LABEL = "max"
FIGURE_FORMATS = ["pdf"]  # add "png" for PNG files as well
LEGEND_PAD_INCHES = 0.135  # between the x axis labels and a legend below
RATIO_COLOR = design.ANNOTATION_COLOR
GOODPUT_TICKS = 8  # major ticks of the goodput axis: round steps, about this many
OFFERED_GOODPUT_POINTS = 200  # of the payload / interval curve
# a stack saturates at the first rate where its goodput falls below this share
# of payload x rate (goodput_zoom); not 0.95: at 1 packet/s the goodput is
# rounded, 16 B: 0.015 of 0.016 kB/s
SATURATION_SHARE = 0.9
# goodput_zoom inset: x, y, width, height in the panel, the first one no line
# of the panel crosses (ZOOM_LABEL_ROOM included)
ZOOM_PLACES = [(0.5, 0.14, 0.47, 0.4), (0.12, 0.56, 0.47, 0.4)]
ZOOM_LABEL_ROOM = 0.08  # left of and below an inset, for its tick labels (panel fraction)
ZOOM_MARGIN = 0.1  # goodput_zoom: above and below the goodput, share of its range
ZOOM_TICK_SCALE = 0.7  # inset tick length, relative to the main axes
ZOOM_LABEL_SIZE = 0.75  # inset tick labels, relative to the font size


def over_runs(data: pl.DataFrame) -> dict:
    """seaborn arguments for one row per run and x value: the median over the
    runs and their range as the band (no band with a single run)."""
    return {"estimator": "median", "errorbar": ("pi", 100) if runs(data) > 1 else None}


def rtt_lineplot(ax: plt.Axes, data: pl.DataFrame, x: str, stacks: list[str],
                 legend: bool = True) -> None:
    """RTT over `x`, one line per stack: the median and the 5-95 % percentile
    interval of all samples of a point, all runs pooled."""
    count = runs(data)
    sns.lineplot(
        data=data.select("stack", x, "rtt_ms").to_dict(as_series=False),
        x=x,
        y="rtt_ms",
        hue="stack",
        hue_order=stacks,
        palette=design.STACK_COLORS,
        style="stack",
        markers=design.STACK_MARKERS,
        dashes=False,
        ax=ax,
        legend=legend,
        estimator="median",
        errorbar=("pi", 90),
    )
    ax.set_ylabel("median RTT [ms]\n5–95 % of all samples" + (f" ({count} runs)" if count > 1 else ""))


def pacing_axis(ax: plt.Axes, data: pl.DataFrame, column: str) -> None:
    """Interval axis (`column`: interval_ms), decreasing
    from left to right. With 0 (back to back) in the data symlog, so that 0
    fits next to the logarithmic values (linear below the smallest non-zero
    value); without 0 logarithmic, with no empty linear part on the right."""
    values = sorted(data[column].drop_nulls().unique())
    nonzero = [i for i in values if i > 0]
    linthresh = min(nonzero) if nonzero else 1
    has_zero = len(nonzero) < len(values)
    if has_zero:
        ax.set_xscale("symlog", linthresh=linthresh, linscale=0.5)
    else:
        ax.set_xscale("log")
    ax.set_xticks(values, [f"{i:g}" for i in values])
    # minor ticks at 2..9 x 10^k in the logarithmic part
    if nonzero:
        decades = range(int(np.floor(np.log10(linthresh))), int(np.ceil(np.log10(max(nonzero)))) + 1)
        ax.set_xticks([factor * 10.0 ** decade for decade in decades for factor in range(2, 10)
                       if linthresh < factor * 10.0 ** decade < max(nonzero)], minor=True)
        ax.xaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())  # log: labels them
    # inverted, with a small margin so the markers at the ends stay visible
    ax.set_xlim(max(values) * 1.2, -0.15 * linthresh if has_zero else min(nonzero) / 1.2)


def with_offered_rate(one_way: pl.DataFrame) -> pl.DataFrame:
    """Add rate_pps, the offered rate of each one-way point, 1000 / interval_ms
    [packets/s]; interval 0 (back to back) at BACK_TO_BACK_FACTOR times the
    largest finite rate (see rate_axis), and back_to_back to tell it apart."""
    finite = 1000 / pl.col("interval_ms")
    largest = one_way.filter(pl.col("interval_ms") > 0)["interval_ms"].min()
    return one_way.with_columns(
        (pl.col("interval_ms") == 0).alias("back_to_back"),
        pl.when(pl.col("interval_ms") > 0).then(finite)
        .otherwise(BACK_TO_BACK_FACTOR * 1000 / largest).alias("rate_pps"),
    )


def rate_label(data: pl.DataFrame) -> dict[float, str]:
    """Tick label of every rate_pps of `data`: the rate, BACK_TO_BACK_LABEL
    for back to back."""
    return {
        rate: BACK_TO_BACK_LABEL if b2b else f"{rate:g}"
        for rate, b2b in data.select("rate_pps", "back_to_back").unique().iter_rows()
    }


def rate_axis(ax: plt.Axes, data: pl.DataFrame) -> None:
    """Offered rate axis (rate_pps of with_offered_rate), logarithmic and
    increasing from left to right, back to back on the right as
    BACK_TO_BACK_LABEL. The same axis for every panel of `data`. Labelled at
    the decades and back to back (the rates in between would collide)."""
    labels = rate_label(data)
    rates = sorted(labels)
    finite = [rate for rate in rates if labels[rate] != BACK_TO_BACK_LABEL]
    ax.set_xscale("log")
    major = [rate for rate in rates
             if labels[rate] == BACK_TO_BACK_LABEL or np.log10(rate).is_integer()]
    ax.set_xticks(major, [labels[rate] for rate in major])
    # minor ticks at 2..9 x 10^k between the finite rates only
    decades = range(int(np.floor(np.log10(min(finite)))), int(np.ceil(np.log10(max(finite)))) + 1)
    ax.set_xticks([factor * 10.0 ** decade for decade in decades for factor in range(2, 10)
                   if min(finite) < factor * 10.0 ** decade < max(finite)], minor=True)
    ax.xaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())
    # a margin so the markers at the ends clear the inward ticks of the frame
    ax.set_xlim(min(rates) / 1.35, max(rates) * 1.35)


def save(fig: plt.Figure, out: Path, name: str) -> None:
    """Style the figure, write it to out/<name>.<format> and close it."""
    out.mkdir(parents=True, exist_ok=True)
    design.finish(fig)
    for ext in FIGURE_FORMATS:
        fig.savefig(out / f"{name}.{ext}", dpi=200)  # no tight bbox: keep the column width
    plt.close(fig)
    print("wrote " + ", ".join(str(out / f"{name}.{ext}") for ext in FIGURE_FORMATS))


def layout_above_legend(fig: plt.Figure, legend) -> None:
    """Lay out the panels directly above a figure legend at the bottom: reserve
    just its height plus LEGEND_PAD_INCHES, minus the padding tight_layout adds
    anyway (1.08 font sizes)."""
    legend_height = (legend.get_window_extent(fig.canvas.get_renderer()).height
                     / fig.bbox.height)
    layout_pad = 1.08 * plt.rcParams["font.size"] / 72 / fig.get_figheight()
    pad = LEGEND_PAD_INCHES / fig.get_figheight()
    fig.tight_layout(rect=(0, legend_height - layout_pad + pad, 1, 1))


def legend_below(fig: plt.Figure, axes) -> None:
    """Replace the legend of the first panel by one figure legend in one row
    below all panels, and lay out the panels directly above it."""
    legend = axes[0].get_legend()
    if legend is None:
        fig.tight_layout()
        return
    handles = legend.legend_handles
    labels = [text.get_text() for text in legend.get_texts()]
    for ax in axes:
        if ax.get_legend() is not None:
            ax.get_legend().remove()
    layout_above_legend(fig, fig.legend(handles, labels, loc="lower center",
                                        ncol=len(labels)))


def legend_above(fig: plt.Figure, axes) -> None:
    """Replace the legend of the first panel by one figure legend in one row
    above all panels, and lay out the panels directly below it."""
    legend = axes[0].get_legend()
    if legend is None:
        fig.tight_layout()
        return
    handles = legend.legend_handles
    labels = [text.get_text() for text in legend.get_texts()]
    for ax in axes:
        if ax.get_legend() is not None:
            ax.get_legend().remove()
    legend = fig.legend(handles, labels, loc="upper center", ncol=len(labels))
    legend_height = (legend.get_window_extent(fig.canvas.get_renderer()).height
                     / fig.bbox.height)
    layout_pad = 1.08 * plt.rcParams["font.size"] / 72 / fig.get_figheight()
    pad = LEGEND_PAD_INCHES / fig.get_figheight()
    fig.tight_layout(rect=(0, 0, 1, 1 - legend_height + layout_pad - pad))


def saturation_start(panel: pl.DataFrame, size: int) -> float:
    """The rate one step before the first one at which a stack of `panel` (one
    payload size) saturates: its median goodput below SATURATION_SHARE of
    payload x rate (always at back to back)."""
    medians = panel.group_by("stack", "rate_pps", "back_to_back").agg(
        pl.col("goodput_kBps").median())
    saturated = medians.filter(
        pl.col("back_to_back")
        | (pl.col("goodput_kBps") < SATURATION_SHARE * size * pl.col("rate_pps") / 1000))
    first = saturated["rate_pps"].min()
    before = panel.filter(pl.col("rate_pps") < first)["rate_pps"]
    return before.max() if not before.is_empty() else first


def free_place(ax: plt.Axes) -> tuple[float, float, float, float]:
    """The first of ZOOM_PLACES (with ZOOM_LABEL_ROOM left and below) that no
    line of `ax` runs through; the last one if each is crossed."""
    to_panel = ax.transData + ax.transAxes.inverted()
    points = np.concatenate([to_panel.transform(line.get_xydata()) for line in ax.get_lines()])
    for x, y, width, height in ZOOM_PLACES:
        inside = ((points[:, 0] > x - ZOOM_LABEL_ROOM) & (points[:, 0] < x + width)
                  & (points[:, 1] > y - ZOOM_LABEL_ROOM) & (points[:, 1] < y + height))
        if not inside.any():
            return x, y, width, height
    return ZOOM_PLACES[-1]


def goodput_zoom(ax: plt.Axes, panel: pl.DataFrame, data: pl.DataFrame, size: int,
                 stacks: list[str]) -> plt.Axes:
    """Inset in the lower right of a goodput panel `ax` (log-log, rate_axis):
    the goodput of `panel` (one payload size, all its stacks) from one rate
    before the first stack saturates (saturation_start) to back to back, with
    a linear goodput axis; the same logarithmic rate axis as `ax`, payload x
    rate dashed. A box in `ax` marks the zoomed region. Call it once the limits
    of `ax` are final (it places the inset where no line of `ax` runs, see
    ZOOM_PLACES). Returns the inset; style it with design.style_axes
    (design.finish does not reach insets)."""
    start = saturation_start(panel, size)
    zoomed = panel.filter(pl.col("rate_pps") >= start)
    inset = ax.inset_axes(free_place(ax))
    offered_goodput_line(inset, data, size)
    sns.lineplot(
        data=zoomed.to_dict(as_series=False),
        x="rate_pps", y="goodput_kBps",
        hue="stack", hue_order=stacks, palette=design.STACK_COLORS,
        style="stack", markers=design.STACK_MARKERS, dashes=False,
        markersize=0.7 * design.MARKER_SIZE, linewidth=0.75 * design.LINE_WIDTH,
        ax=inset, legend=False, **over_runs(zoomed),
    )
    inset.set_xscale("log")
    labels = rate_label(zoomed)
    rates = sorted(labels)
    # labelled at the decades and back to back (as rate_axis; the rates in
    # between collide in the small inset), the other rates as minor ticks
    major = [rate for rate in rates
             if labels[rate] == BACK_TO_BACK_LABEL or np.log10(rate).is_integer()]
    inset.set_xticks(major, [labels[rate] for rate in major])
    inset.set_xticks([rate for rate in rates if rate not in major], minor=True)
    inset.xaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())
    inset.set_xlim(min(rates) / 1.25, max(rates) * 1.25)
    low, high = zoomed["goodput_kBps"].min(), zoomed["goodput_kBps"].max()
    margin = ZOOM_MARGIN * (high - low)
    inset.set_ylim(low - margin, high + margin)
    inset.yaxis.set_major_locator(matplotlib.ticker.MaxNLocator(4))
    inset.set_xlabel("")
    inset.set_ylabel("")
    inset.tick_params(labelsize=ZOOM_LABEL_SIZE * plt.rcParams["font.size"])
    inset.tick_params(which="major", length=ZOOM_TICK_SCALE * design.MAJOR_TICK_LENGTH)
    inset.tick_params(which="minor", length=ZOOM_TICK_SCALE * design.MINOR_TICK_LENGTH)
    ax.indicate_inset_zoom(inset, edgecolor=design.ANNOTATION_COLOR, alpha=1)
    return inset


def goodput_ratio_axis(ax: plt.Axes, panel: pl.DataFrame,
                       stack: str = "virtwip", baseline: str = "lwip") -> plt.Axes | None:
    """Secondary y axis: goodput of `stack` in % of `baseline` per
    offered rate (100 %: as fast, 50 %: half the goodput). Nothing if one of the two
    stacks is missing. Returns the secondary axis."""
    by_stack = {
        name: panel.filter(pl.col("stack") == name)
        .group_by("rate_pps").agg(pl.col("goodput_kBps").median().alias(name))
        for name in (stack, baseline)
    }
    ratio = (
        by_stack[stack].join(by_stack[baseline], on="rate_pps")
        .filter(pl.col(baseline) > 0)
        .with_columns((pl.col(stack) / pl.col(baseline) * 100).alias("ratio_pct"))
        .sort("rate_pps")
    )
    if ratio.is_empty():
        return None
    twin = ax.twinx()
    twin.plot(ratio["rate_pps"], ratio["ratio_pct"], color=RATIO_COLOR,
              linestyle=":", marker="D", markersize=0.7 * design.MARKER_SIZE,
              linewidth=0.75 * design.LINE_WIDTH,
              label=f"{design.STACK_LABELS.get(stack, stack.capitalize())} Goodput (right axis)")
    twin.set_ylabel(f"{stack.capitalize()} Goodput [%]", color=RATIO_COLOR)
    twin.tick_params(axis="y", which="both", colors=RATIO_COLOR)
    # from 0 to 100 %, higher only if virtwip was faster (the goodput figure
    # unifies the panels)
    twin.set_ylim(0, max(ratio["ratio_pct"].max(), 100) + 2)
    return twin


def offered_goodput_line(ax: plt.Axes, data: pl.DataFrame, size: int) -> None:
    """Dashed: the goodput if every send started on time, UDP payload size x
    offered rate (B x 1/s / 1000 = kB/s), from the smallest to the largest
    finite rate_pps of `data` (not back to back: infinite). It does not
    change the y limits (it goes far above the measured goodput at high rates)
    and is drawn above the stacks, which follow it until they saturate."""
    finite = data.filter(~pl.col("back_to_back"))["rate_pps"]
    # evenly spaced on the logarithmic rate axis
    rates = np.geomspace(finite.min(), finite.max(), OFFERED_GOODPUT_POINTS)
    ax.plot(rates, size * rates / 1000,
            color=design.ANNOTATION_COLOR, linestyle="--", linewidth=1, gid="reference",
            label="send rate × payload", scaley=False, zorder=3)


def log_goodput_axis(ax: plt.Axes) -> None:
    """Logarithmic goodput axis with a major tick at every decade and minor
    ticks at 2..9 x 10^k. Set explicitly: matplotlib's automatic log ticks
    skip decades and drop the minor ticks on a short axis."""
    ax.set_yscale("log")
    ax.yaxis.set_major_locator(matplotlib.ticker.LogLocator(base=10, numticks=100))
    ax.yaxis.set_minor_locator(matplotlib.ticker.LogLocator(
        base=10, subs=range(2, 10), numticks=100))
    ax.yaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())


def goodput_ticks(ax: plt.Axes) -> None:
    """Major ticks of a goodput axis at round steps, about GOODPUT_TICKS."""
    ax.yaxis.set_major_locator(
        matplotlib.ticker.MaxNLocator(GOODPUT_TICKS, steps=[1, 2, 2.5, 5, 10]))
