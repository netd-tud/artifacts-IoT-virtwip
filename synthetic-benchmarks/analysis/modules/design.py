import matplotlib.pyplot as plt
import numpy as np
from colour import Color
from textwrap import wrap, fill
from typing import List
import matplotlib.ticker as ticker
import matplotlib.lines as mlines

bc_palette = {
    "JerryScript": "#E6AB02",
    "MicroPython": "#66A61E",
    "Lua": "#7570B3",
    "WAMR (fast)": "#D95F02",
    "WAMR": "#A6761E",
    "Femto": "#1B9E77",
    "µBPF": "#E7298A",
    "Native": "#666666"
}

bc_palette_dyn = {k: v for k, v in bc_palette.items() if k in ["JerryScript", "MicroPython", "Lua"]}

def lighter(c):
    tmp = Color(c)
    tmp.set_luminance(max(0, tmp.get_luminance() + 0.1))
    return tmp.hex

def darker(c):
    tmp = Color(c)
    tmp.set_luminance(max(0, tmp.get_luminance() - 0.1))
    return tmp.hex

def lightest(c):
    return lighter(lighter(c))

def darkest(c):
    return darker(darker(c))

def set_hatch(ax: plt.Axes, known_patches, hatch, linewidth: float= 0.75, color:str = "black"):
    for bar in set(ax.patches) - known_patches:
        bar.set_hatch(hatch)
        bar.set_hatch_linewidth(linewidth)
        bar.set_edgecolor(color)
    known_patches.update(ax.patches)


def wrap_and_center(s: List[str], l: int) -> List[str]:
    res = []
    for elem in s:
        res.append(fill("\n".join([line.center(l) for line in wrap(elem, l)]), l))
    return res

def set_yticks(ax: plt.Axes, step: int, minor_step: int | None = None, both_sides: bool = False, start_offset:int = 0) -> None:
    mi, ma = ax.get_ylim()
    if mi > ma:
        mi, ma = ma, mi
    steps = np.arange(mi, ma + 1, step)
    ax.set_yticks(steps[steps >= start_offset])
    # tick_params (not per-tick markers) so ticks matplotlib creates later get
    # the same style: outward on both spines
    ax.tick_params(axis="y", which="major", left=True, right=both_sides, direction="out", length=6, width=1)
    if minor_step is None:
        return
    ax.minorticks_on()
    ax.tick_params(axis="y", which="minor", left=True, right=both_sides, direction="out", length=3, width=1)
    ax.yaxis.set_minor_locator(ticker.MultipleLocator(minor_step))

def set_xticks(ax: plt.Axes, step: int, minor_step: int | None = None, both_sides: bool = False, start_offset:int = 0) -> None:
    mi, ma = ax.get_xlim()
    if mi > ma:
        mi, ma = ma, mi
    steps = np.arange(mi, ma + 1, step)
    ax.set_xticks(steps[steps >= start_offset])
    ax.tick_params(axis="x", which="major", right=False, length=6, width=1)
    for tick in ax.xaxis.get_major_ticks():
        tick.tick1line.set_visible(True)
        tick.tick2line.set_visible(both_sides)
    if minor_step is None:
        return
    ax.minorticks_on()
    ax.tick_params(axis="x", which="minor", right=False, length=3, width=1)
    ax.xaxis.set_minor_locator(ticker.MultipleLocator(minor_step))
    for tick in ax.xaxis.get_minor_ticks():
        tick.tick1line.set_visible(True)
        tick.tick2line.set_visible(both_sides)

def ticks_point_left(fig: plt.Figure) -> None:
    """Make all y ticks (major and minor) point to the left: outward on the
    left spine, inward on the right one. Call it right before savefig: every
    tick_params() call resets the tick markers, and matplotlib creates ticks
    while drawing."""
    fig.canvas.draw()
    for ax in fig.axes:
        for tick in ax.yaxis.get_major_ticks() + ax.yaxis.get_minor_ticks():
            tick.tick1line.set_marker(mlines.TICKLEFT)
            tick.tick2line.set_marker(mlines.TICKLEFT)


def set_frame(ax: plt.Axes, color: str = "black", linewidth: float = 1.0, omit: List[int] = []):
    for i, s in enumerate(ax.spines.values()):
        if i in omit:
            s.set_visible(False)
        s.set_edgecolor(color)
        s.set_linewidth(linewidth)
