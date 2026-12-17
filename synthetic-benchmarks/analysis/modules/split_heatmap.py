from __future__ import annotations

from collections.abc import Sequence

import numpy as np
import matplotlib.pyplot as plt
import matplotlib.patheffects as pe
from matplotlib.axes import Axes
from matplotlib.cm import ScalarMappable
from matplotlib.colors import Colormap, Normalize
from matplotlib.patches import FancyArrowPatch, Polygon
from matplotlib.ticker import AutoLocator
from numpy.typing import NDArray


### UTILITY FUNCTIONS ###

def _luminance(rgba: tuple) -> float:
    return 0.299 * rgba[0] + 0.587 * rgba[1] + 0.114 * rgba[2]


def _text_color(bg_rgba: tuple) -> str:
    return "white" if _luminance(bg_rgba) < 0.5 else "black"


def _draw_cell(
    ax: Axes,
    x: int,
    y: int,
    color_upper: tuple,
    color_lower: tuple,
    annot: str,
) -> None:
    x0, y0 = x, y
    x1, y1 = x + 1, y + 1

    # upper-left triangle
    ax.add_patch(Polygon([[x0, y0], [x1, y0], [x0, y1]], color=color_upper, linewidth=0.1))
    # lower-right triangle
    ax.add_patch(Polygon([[x1, y0], [x1, y1], [x0, y1]], color=color_lower, linewidth=0.1))

    avg_bg = np.mean([color_upper, color_lower], axis=0)
    txt_color = _text_color(avg_bg)

    # add a stroke when the two halves have very different luminance,
    # so the centred text stays legible over both.
    if abs(_luminance(color_upper) - _luminance(color_lower)) > 0.5:
        stroke_color = "black" if txt_color == "white" else "white"
        effects = [pe.withStroke(linewidth=2.5, foreground=stroke_color)]
    else:
        effects = []

    ax.text(
        x + 0.5, y + 0.5, annot,
        ha="center", va="center", fontsize=14,
        color=txt_color, fontweight="bold", path_effects=effects,
    )


def _draw_legend_cell(
    fig,
    cb_pos,
    cmap: Colormap,
    annot_label: str,
    orientation: str = "horizontal",
    annot_example: str = "387",
    annot_label_ha: str = "center",
) -> None:
    if orientation == "horizontal":
        cell_size = cb_pos.height * 2.0
        left = cb_pos.x0 - cell_size - 0.02
        bottom = cb_pos.y0 + (cb_pos.height - cell_size) / 2
    else:
        # vertical bar: park the legend cell underneath the colorbar
        cell_size = cb_pos.width * 4.0
        left = cb_pos.x0 + (cb_pos.width - cell_size) / 2
        bottom = cb_pos.y0 - cell_size - 0.02

    legend_ax = fig.add_axes([left, bottom, cell_size, cell_size])

    # upper and lower halves, using representative colors from the cmap
    legend_ax.add_patch(Polygon([[0, 0], [1, 0], [1, 1]], color=cmap(0.3), linewidth=0.1))
    legend_ax.add_patch(Polygon([[0, 0], [0, 1], [1, 1]], color=cmap(0.8), linewidth=0.1))
    # frame
    legend_ax.add_patch(Polygon(
        [[0, 0], [0, 1], [1, 1], [1, 0]], facecolor="none", edgecolor="black", linewidth=1.0
    ))

    legend_ax.set_xlim(-0.1, 1.1)
    legend_ax.set_ylim(-0.1, 1.1)
    legend_ax.set_aspect("equal")
    legend_ax.axis("off")


    if orientation == "horizontal":
        top_half = (0.5, 1.0)
        top_half_end = (2.0, 2.0)
        an = (0.2, 0.5)
        an_end = (-0.9, -0.7)
        an_arc = 0.5
        an_pos = (-0.5, -1.2)
        bottom_half = (0.5, 0.0)
        bottom_half_end = (2.0, -1.0)
    else:
        top_half = (0.0, 0.5)
        top_half_end = (-1.0, 1.5)
        an = (0.5, 0.35)
        an_end = (-0.5, -0.7)
        an_arc = -0.5
        an_pos = (-1.5, -0.5)
        bottom_half = (1.0, 0.5)
        bottom_half_end = (2.0, 1.5)

    # arrows pointing at the three explained features
    arrow_kws = dict(arrowstyle="<-", mutation_scale=15, linewidth=1.5, clip_on=False, color="black")
    legend_ax.add_patch(FancyArrowPatch(top_half, top_half_end, connectionstyle="arc3,rad=-0.5", **arrow_kws))
    legend_ax.add_patch(FancyArrowPatch(bottom_half, bottom_half_end, connectionstyle="arc3,rad=0.5", **arrow_kws))
    if annot_label_ha == "right":
        # wide labels sit further left: the arrow leaves the label horizontally
        # and cuts into the cell from the south west, clear of the number
        an = (0.3, 0.24)
        an_end = (-0.95, an_end[1] + 0.55)
        legend_ax.add_patch(FancyArrowPatch(an, an_end, connectionstyle="angle3,angleA=45,angleB=0", **arrow_kws))
    else:
        legend_ax.add_patch(FancyArrowPatch(an, an_end, connectionstyle=f"arc3,rad={an_arc}", **arrow_kws))

    legend_ax.text(0.5, 0.5, annot_example, ha="center", va="center", fontsize=14, color="black", fontweight="bold")
    if annot_label_ha == "right":
        # wide labels: end just left of the arrow's tail instead of running under it
        an_pos = (an_end[0] - 0.1, an_end[1])
    legend_ax.text(*an_pos, annot_label, ha=annot_label_ha, va="center", fontsize=14, color="black")


def _nice_ticks(norm: Normalize) -> NDArray:
    """Pick sensible tick locations inside the span of ``norm``."""
    lo, hi = float(norm.vmin), float(norm.vmax)
    ticks = AutoLocator().tick_values(min(lo, hi), max(lo, hi))
    return ticks[(ticks >= min(lo, hi)) & (ticks <= max(lo, hi))]


def _draw_split_colorbar(
    ax: Axes,
    cmap: Colormap,
    norm_upper: Normalize,
    norm_lower: Normalize,
    upper_label: str,
    lower_label: str,
    annot_label: str,
    cbar_orientation: str,
    cbar_kws: dict,
    annot_example: str = "387",
    annot_label_ha: str = "center",
):
    if cbar_orientation not in ("horizontal", "vertical"):
        raise ValueError(
            f"cbar_orientation must be 'horizontal' or 'vertical', got {cbar_orientation!r}"
        )

    horizontal = cbar_orientation == "horizontal"
    if not horizontal:
        norm_upper, norm_lower = norm_lower, norm_upper
        upper_label, lower_label = lower_label, upper_label

    # primary axis is driven by the lower-half norm
    sm = ScalarMappable(cmap=cmap, norm=norm_lower)
    defaults = dict(
        orientation=cbar_orientation,
        shrink=1.0,
        pad=0.25 if horizontal else 0.15,
        fraction=0.046 if horizontal else 0.03,
        aspect=30,
    )
    cb = plt.colorbar(sm, ax=ax, **{**defaults, **cbar_kws})
    cb.outline.set_edgecolor("black")
    cb.outline.set_linewidth(1.3)

    # secondary axis is driven by the upper-half norm
    if horizontal:
        cb.ax.set_xlabel(lower_label)

        cb_secondary = cb.ax.twiny()
        cb_secondary.set_xlim(norm_upper.vmin, norm_upper.vmax)
        cb_secondary.set_ylim(cb.ax.get_ylim())
        cb_secondary.set_xticks(_nice_ticks(norm_upper))
        cb_secondary.xaxis.set_ticks_position("top")
        cb_secondary.xaxis.set_label_position("top")
        cb_secondary.set_xlabel(upper_label)
        cb_secondary.tick_params(axis="x", which="both", direction="out")
        cb_secondary.yaxis.set_visible(False)
    else:
        # keep the primary scale on the left so the secondary can own the right
        cb.ax.yaxis.set_ticks_position("left")
        cb.ax.yaxis.set_label_position("left")
        cb.ax.set_ylabel(lower_label)

        cb_secondary = cb.ax.twinx()
        cb_secondary.set_ylim(norm_upper.vmin, norm_upper.vmax)
        cb_secondary.set_xlim(cb.ax.get_xlim())
        cb_secondary.set_yticks(_nice_ticks(norm_upper))
        cb_secondary.yaxis.set_ticks_position("right")
        cb_secondary.yaxis.set_label_position("right")
        cb_secondary.set_ylabel(upper_label)
        cb_secondary.tick_params(axis="y", which="both", direction="out")
        cb_secondary.xaxis.set_visible(False)

    cb_secondary.grid(False)
    for spine in cb_secondary.spines.values():
        spine.set_visible(False)

    if annot_label:
        fig = ax.get_figure()
        fig.canvas.draw()  # make sure the colorbar position is final
        _draw_legend_cell(
            fig, cb.ax.get_position(), cmap, annot_label, orientation=cbar_orientation,
            annot_example=annot_example, annot_label_ha=annot_label_ha,
        )

    return cb, cb_secondary


### PUBLIC API ###

def split_heatmap(
    upper: NDArray,
    lower: NDArray,
    *,
    annot: NDArray | None = None,
    fmt: str = ".3g",
    cmap: str | Colormap = "RdYlGn_r",
    norm_upper: Normalize | None = None,
    norm_lower: Normalize | None = None,
    xticklabels: Sequence[str] | bool = True,
    yticklabels: Sequence[str] | bool = True,
    cbar: bool = True,
    cbar_orientation: str = "horizontal",
    cbar_kws: dict | None = None,
    upper_cbar_label: str = "",
    lower_cbar_label: str = "",
    annot_label: str = "",
    annot_example: str = "387",
    annot_label_ha: str = "center",
    ax: Axes | None = None,
) -> Axes:
    upper = np.asarray(upper, dtype=float)
    lower = np.asarray(lower, dtype=float)
    nrows, ncols = upper.shape

    if ax is None:
        _, ax = plt.subplots()
    if isinstance(cmap, str):
        cmap = plt.get_cmap(cmap)
    if norm_upper is None:
        norm_upper = Normalize(vmin=np.nanmin(upper), vmax=np.nanmax(upper))
    if norm_lower is None:
        norm_lower = Normalize(vmin=np.nanmin(lower), vmax=np.nanmax(lower))

    ### DRAW CELLS ###
    for r in range(nrows):
        for c in range(ncols):
            if annot is None:
                text = ""
            elif annot.dtype.kind in "US":  # already strings
                text = str(annot[r, c])
            else:
                text = format(annot[r, c], fmt)

            _draw_cell(
                ax, c, r,
                color_upper=cmap(norm_upper(upper[r, c])),
                color_lower=cmap(norm_lower(lower[r, c])),
                annot=text,
            )

    ### AXIS CONFIGURATION ###
    ax.set_xlim(0, ncols)
    ax.set_ylim(nrows, 0)
    ax.set_xticks([i + 0.5 for i in range(ncols)])
    ax.set_yticks([i + 0.5 for i in range(nrows)])

    if xticklabels is True:
        xticklabels = [str(i) for i in range(ncols)]
    if xticklabels is not False:
        ax.set_xticklabels(xticklabels, rotation=30, ha="right")
        ax.tick_params(axis="x", pad=0)

    if yticklabels is True:
        yticklabels = [str(i) for i in range(nrows)]
    if yticklabels is not False:
        ax.set_yticklabels(yticklabels, rotation=30, ha="right")
        ax.tick_params(axis="y", pad=0)

    ### COLORBAR & LEGEND ###
    if cbar:
        _draw_split_colorbar(
            ax, cmap, norm_upper, norm_lower,
            upper_label=upper_cbar_label,
            lower_label=lower_cbar_label,
            annot_label=annot_label,
            cbar_orientation=cbar_orientation,
            cbar_kws=cbar_kws or {},
            annot_example=annot_example,
            annot_label_ha=annot_label_ha,
        )

    return ax
