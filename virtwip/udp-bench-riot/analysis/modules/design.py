"""Figure style shared by the udp-bench-riot plots (plots.ipynb, memory.ipynb).

Usage:
    from modules import design
    design.apply_style()            # once (sets the seaborn theme as well)
    ...                             # draw, using design.STACK_COLORS etc.
    design.finish(fig)              # right before saving
Figures are design.SINGLE_COLUMN_WIDTH or DOUBLE_COLUMN_WIDTH wide
(design.figure_size), saved without bbox_inches="tight".

Style: a black frame around every axes and every bar, no grid, major and minor
ticks on the left, right and bottom (none on top); the ticks on the left and
bottom point out, the ticks on the right point in. A secondary y axis (twinx) keeps its own ticks on the right,
pointing out, and its primary axes then has no ticks on the right.

The data colors are the first five colors of ColorBrewer Accent (PALETTE); annotations
are grey (ANNOTATION_COLOR).
"""

import colorsys
from textwrap import fill, wrap
from typing import Iterable, List

import matplotlib.category as mcategory
import matplotlib.colors as mcolors
import matplotlib.lines as mlines
import matplotlib as mpl
import matplotlib.pyplot as plt
import matplotlib.ticker as ticker
import numpy as np
import seaborn as sns

# the colors for data
PALETTE = {
    "green": "#7fc97f",
    "purple": "#beaed4",
    "orange": "#fdc086",
    "yellow": "#ffff99",
    "blue": "#386cb0",
}
# annotations (reference lines and their labels, the secondary-axis line)
ANNOTATION_COLOR = "#666666"

STACK_COLORS = {
    "gnrc": PALETTE["purple"],
    "lwip": PALETTE["orange"],
    "virtwip": PALETTE["green"],
}
# one marker per stack, the same in every figure (seaborn would hand out its
# markers by the order of the stacks present, e.g. differently without gnrc);
# seaborn's first three: circle, X, square (as a rotated 4-gon)
STACK_MARKERS = {
    "gnrc": "o",
    "lwip": "X",
    "virtwip": (4, 0, 45),
}

# how a stack is written in legends (the data keeps the plain name, see finish)
STACK_LABELS = {
    "gnrc": "GNRC",
    "lwip": "lwIP",
    "virtwip": "VirtwIP",
}

FRAME_COLOR = "black"
FRAME_WIDTH = 1.0
BAR_EDGE_WIDTH = 0.75  # frame around bars and boxes
LINE_WIDTH = 2.0  # data lines (seaborn default 1.5)
MARKER_SIZE = 7.5  # markers on data lines (seaborn default 6)
FONT_FAMILY = "Liberation Serif"
FONT_SCALE = 1.3
# legend spacing (fractions of the font size)
LEGEND_STYLE = {
    "labelspacing": 0.1,
    "handletextpad": 0.4,
    "columnspacing": 0.5,
    "borderaxespad": 0.3,
}

# figure widths in inches: one or two columns of the paper
SINGLE_COLUMN_WIDTH = 7
DOUBLE_COLUMN_WIDTH = 14
MAJOR_TICK_LENGTH = 6
MINOR_TICK_LENGTH = 3


def _with_lightness(color, lightness: float) -> str:
    red, green, blue = mcolors.to_rgb(color)
    hue, _, saturation = colorsys.rgb_to_hls(red, green, blue)
    return mcolors.to_hex(colorsys.hls_to_rgb(hue, min(max(lightness, 0.0), 1.0), saturation))


def _lightness(color) -> float:
    return colorsys.rgb_to_hls(*mcolors.to_rgb(color))[1]


def lighter(color) -> str:
    return _with_lightness(color, _lightness(color) + 0.1)


def darker(color) -> str:
    return _with_lightness(color, _lightness(color) - 0.1)


def lightest(color) -> str:
    return lighter(lighter(color))


def darkest(color) -> str:
    return darker(darker(color))


def shades(color, count: int, darkest_lightness: float = 0.25,
           lightest_lightness: float = 0.7) -> list[str]:
    """`count` shades of `color` (same hue), from dark to light."""
    if count == 1:
        return [mcolors.to_hex(color)]
    return [_with_lightness(color, lightness)
            for lightness in np.linspace(darkest_lightness, lightest_lightness, count)]


def figure_size(columns: int, height: float) -> tuple[float, float]:
    """(width, height) in inches for a figure spanning 1 or 2 columns. Save
    without bbox_inches="tight", which would change the width."""
    if columns not in (1, 2):
        raise ValueError(f"columns must be 1 or 2, not {columns}")
    return (SINGLE_COLUMN_WIDTH if columns == 1 else DOUBLE_COLUMN_WIDTH, height)


def apply_style() -> None:
    """Theme and rcParams for all figures: seaborn theme in Liberation Serif,
    frame, no grid, ticks on all sides, framed bars, compact legends."""
    sns.set_theme(style="whitegrid", font=FONT_FAMILY, font_scale=FONT_SCALE)
    mpl.rcParams["font.family"] = FONT_FAMILY
    plt.rcParams.update({f"legend.{key}": value for key, value in LEGEND_STYLE.items()})
    plt.rcParams.update({
        "patch.force_edgecolor": True,
        "patch.edgecolor": FRAME_COLOR,
        "patch.linewidth": BAR_EDGE_WIDTH,
        "lines.linewidth": LINE_WIDTH,
        "lines.markersize": MARKER_SIZE,
        "axes.grid": False,
        "axes.edgecolor": FRAME_COLOR,
        "axes.linewidth": FRAME_WIDTH,
        "axes.spines.left": True,
        "axes.spines.right": True,
        "axes.spines.top": True,
        "axes.spines.bottom": True,
        "axes.facecolor": "white",
        "figure.facecolor": "white",
        "xtick.color": FRAME_COLOR,
        "ytick.color": FRAME_COLOR,
        "xtick.bottom": True,
        "xtick.top": False,
        "ytick.left": True,
        "ytick.right": True,
        "xtick.major.size": MAJOR_TICK_LENGTH,
        "ytick.major.size": MAJOR_TICK_LENGTH,
        "xtick.minor.size": MINOR_TICK_LENGTH,
        "ytick.minor.size": MINOR_TICK_LENGTH,
        "xtick.major.width": FRAME_WIDTH,
        "ytick.major.width": FRAME_WIDTH,
        "xtick.minor.width": FRAME_WIDTH,
        "ytick.minor.width": FRAME_WIDTH,
    })


def set_hatch(ax: plt.Axes, known_patches, hatch, linewidth: float = 0.75,
              color: str = "black"):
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


def set_frame(ax: plt.Axes, color: str = FRAME_COLOR, linewidth: float = FRAME_WIDTH,
              omit: Iterable[str] = ()) -> None:
    """Frame around the axes; `omit`: spine names ("left", "top", ...) to hide."""
    for name, spine in ax.spines.items():
        spine.set_visible(name not in omit)
        spine.set_edgecolor(color)
        spine.set_linewidth(linewidth)


def _point_ticks(axis, marker) -> None:
    """Both tick lines of every tick with the same marker: for the y axis
    TICKLEFT is out on the left and in on the right, for the x axis TICKDOWN
    out at the bottom and in at the top. New ticks copy the markers of the first
    tick, but tick_params resets them, so call this last."""
    for tick in axis.get_major_ticks() + axis.get_minor_ticks():
        tick.tick1line.set_marker(marker)
        tick.tick2line.set_marker(marker)


def _auto_minor_ticks(axis) -> None:
    """Minor ticks on a linear axis with automatic major ticks; fixed or
    categorical axes keep what the plot set (none, or explicit minor ticks)."""
    if axis.get_scale() != "linear":
        return
    if isinstance(axis.get_major_locator(),
                  (ticker.FixedLocator, mcategory.StrCategoryLocator)):
        return
    if isinstance(axis.get_minor_locator(), ticker.NullLocator):
        axis.set_minor_locator(ticker.AutoMinorLocator())


def _is_secondary_y(ax: plt.Axes) -> bool:
    """A twinx axes (its y axis is on the right)."""
    return ax.yaxis.get_label_position() == "right"


def _has_secondary_y(ax: plt.Axes) -> bool:
    return any(other is not ax and _is_secondary_y(other)
               for other in ax.get_shared_x_axes().get_siblings(ax))


def style_axes(ax: plt.Axes, mirror_y: bool = True) -> None:
    """Frame, no grid, minor ticks, ticks on the left, right and bottom
    (left/bottom out, right in, none on top). `mirror_y=False`: no ticks on
    the right."""
    set_frame(ax)
    ax.grid(False, which="both")
    _auto_minor_ticks(ax.xaxis)
    _auto_minor_ticks(ax.yaxis)
    ax.tick_params(axis="x", which="both", bottom=True, top=False)
    ax.tick_params(axis="y", which="both", left=True, right=mirror_y)
    _point_ticks(ax.xaxis, mlines.TICKDOWN)
    _point_ticks(ax.yaxis, mlines.TICKLEFT)


def style_secondary_y(ax: plt.Axes) -> None:
    """A twinx axes: its ticks only on the right, pointing out."""
    ax.grid(False, which="both")
    _auto_minor_ticks(ax.yaxis)
    ax.tick_params(axis="y", which="both", left=False, right=True)
    _point_ticks(ax.yaxis, mlines.TICKRIGHT)


def finish(fig: plt.Figure) -> None:
    """Apply the axes style to every axes of `fig` and write the stacks in its
    legends as in STACK_LABELS (call right before saving)."""
    for ax in fig.get_axes():
        if _is_secondary_y(ax):
            style_secondary_y(ax)
        else:
            style_axes(ax, mirror_y=not _has_secondary_y(ax))
    relabel_legends(fig)


def relabel_legends(fig: plt.Figure) -> None:
    """Entries of all legends of `fig` (figure and axes legends, insets too)
    that are exactly a stack name: as in STACK_LABELS."""
    legends = list(fig.legends) + [ax.get_legend() for ax in fig.get_axes()]
    for legend in legends:
        if legend is None:
            continue
        for text in legend.get_texts():
            text.set_text(STACK_LABELS.get(text.get_text(), text.get_text()))
