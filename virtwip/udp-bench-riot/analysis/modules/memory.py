# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""The memory figure (memory.ipynb) from memory.csv of run_memory.py: loading,
category order and colors, legends.

One stacked bar per stack for ROM (.text, .rodata) and RAM (.data, .bss),
split into the categories of the mappings file (from the bottom in BAR_ORDER,
then in the order of the file, categories without a mapping last; the Virtwip-*
categories in the virtwip color, told apart by hatch). Unmatched symbols and
fill are not drawn; share_line gives their size relative to the bar total.
"""

from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.patches import Patch
import polars as pl
import yaml

from modules import design
from modules.data import ANALYSIS, MEASUREMENTS, STACK_ORDER

MAPPINGS = ANALYSIS.parent / "symbol-mappings.yml"
MEMORY_KINDS = {  # figure panel -> sections
    "ROM": [".text", ".rodata"],
    "RAM": [".data", ".bss"],
}
KB = 1000  # sizes in kB (1000 B)
FIGURE_HEIGHT = 3.8  # inches; the width is one column
# the legends take the figure above 1 - this (fraction of the height; 0.65 in;
# tight_layout adds its pad below, the gap between the legends and the panels)
LEGEND_HEIGHT = 0.65 / FIGURE_HEIGHT
FILL_CATEGORY = "fill"
VIRTWIP_PREFIX = "Virtwip-"  # categories in the virtwip color, told apart by hatch
VIRTWIP_HATCHES = {"Virtwip-Glue": None, "Virtwip-VM": "\\\\", "Virtwip-Image": "..",
                   "Virtwip-Memory": "//"}
# bar segments from the bottom: kernel, then the network stack (gnrc, LwIP or
# the virtwip parts); other categories above, in the order of the mappings file
BAR_ORDER = ["kernel", "gnrc", "LwIP",
             "Virtwip-Glue", "Virtwip-Memory", "Virtwip-VM", "Virtwip-Image"]
# legend of the colors, column by column (top to bottom); "virtwip" is the
# color of all virtwip categories; categories not listed get a column of their
# own
COLOR_LEGEND_COLUMNS = [
    ["kernel", "gnrc"],
    ["LwIP", "virtwip"],
]
# second legend, right of it: the virtwip categories (their hatch only) in two
# columns under a grey note
COLOR_LEGEND_TITLE = "All"
HATCH_LEGEND_TITLE = "VirtwIP only"
HATCH_LEGEND_COLUMNS = 2
# legend labels of the virtwip categories (default: the name without
# VIRTWIP_PREFIX)
VIRTWIP_LABELS = {"Virtwip-Image": "eBPF binary", "Virtwip-Memory": "mutable data"}
LEGEND_GAP = 0.02  # between the two legends (fraction of the figure width)
LEGEND_TOP_PAD_INCHES = 0.02  # above the legends: their frames stay inside the figure


# symbols without a mapping (run_memory.py: "Unknown (...)")
IS_UNMATCHED = pl.col("category").str.starts_with("Unknown")
IS_FILL = pl.col("category") == FILL_CATEGORY


# categories with a fixed color: the stacks in their colors of the other figures
FIXED_CATEGORY_COLORS = {
    "gnrc": design.STACK_COLORS["gnrc"],
    "LwIP": design.STACK_COLORS["lwip"],
    "kernel": design.PALETTE["blue"],
}


def category_colors(order: list[str]) -> dict[str, str]:
    """Virtwip categories in the virtwip color, the others fixed
    (FIXED_CATEGORY_COLORS) or in the remaining palette colors."""
    colors = {category: color for category, color in FIXED_CATEGORY_COLORS.items()
              if category in order}
    colors.update({category: design.STACK_COLORS["virtwip"] for category in order
                   if category.startswith(VIRTWIP_PREFIX)})
    used = set(colors.values()) | set(design.STACK_COLORS.values())
    remaining = [color for color in design.PALETTE.values() if color not in used]
    others = [category for category in order if category not in colors]
    colors.update(zip(others, remaining * (len(others) // max(len(remaining), 1) + 1)))
    return colors


def share_line(df: pl.DataFrame, stacks: list[str], label: str, selected: pl.Expr) -> str:
    """'label: x.xx / x.xx / ... %': size of the selected categories per stack
    (in the order of the bars), relative to the stack's bar total (without
    unmatched and fill)."""
    shares = []
    for stack in stacks:
        stack_data = df.filter(pl.col("stack") == stack)
        total = stack_data.filter(~(IS_UNMATCHED | IS_FILL))["size"].sum()
        part = stack_data.filter(selected)["size"].sum()
        shares.append(f"{100 * part / total:.2f}" if total else "-")
    return f"{label}: " + " / ".join(shares) + " %"


def category_order(mappings_file: Path) -> list[str]:
    """Categories in the order of the mappings file (all levels, first occurrence)."""
    if not mappings_file.exists():
        return []
    levels = (yaml.safe_load(mappings_file.read_text()) or {}).get("mappings") or {}
    order = []
    for entries in levels.values():
        for entry in entries or []:
            category = entry.get("category")
            if category and category not in order:
                order.append(category)
    return order


def load(csv: Path) -> pl.DataFrame:
    """memory.csv -> size per stack, memory kind (ROM/RAM) and category."""
    df = pl.read_csv(csv)
    kind_of_section = {section: kind for kind, sections in MEMORY_KINDS.items()
                       for section in sections}
    unassigned = set(df["section"].unique()) - kind_of_section.keys()
    if unassigned:
        print(f"ignored sections (neither ROM nor RAM): {sorted(unassigned)}")
    return (
        df.with_columns(pl.col("section").replace_strict(kind_of_section, default=None)
                        .alias("kind"))
        .drop_nulls("kind")
        .group_by("stack", "kind", "category")
        .agg(pl.col("size").sum())
    )


COLOR_LEGEND_ROWS = max(len(column) for column in COLOR_LEGEND_COLUMNS)


def _empty_entry() -> Patch:
    return Patch(facecolor="none", edgecolor="none", label="")


def color_legend_handles(order: list[str], colors: dict[str, str]) -> list[Patch]:
    """Entries of the color legend column by column as in COLOR_LEGEND_COLUMNS
    (matplotlib fills the columns top to bottom), short columns padded with
    empty entries."""
    def entry(name: str) -> Patch | None:
        if name == "virtwip":  # the color of all virtwip categories
            if any(category.startswith(VIRTWIP_PREFIX) for category in order):
                return Patch(facecolor=design.STACK_COLORS["virtwip"], label="virtwip")
            return None
        # a stack's category (gnrc, LwIP) written as the stack in the other figures
        label = design.STACK_LABELS.get(name.lower(), name)
        return Patch(facecolor=colors[name], label=label) if name in order else None

    listed = {name for column in COLOR_LEGEND_COLUMNS for name in column}
    columns = [[handle for name in column if (handle := entry(name))]
               for column in COLOR_LEGEND_COLUMNS]
    unlisted = [entry(category) for category in order
                if category not in listed and category not in VIRTWIP_HATCHES]
    columns += [unlisted[i:i + COLOR_LEGEND_ROWS]
                for i in range(0, len(unlisted), COLOR_LEGEND_ROWS)]
    handles = []
    for column in columns:
        if column:
            handles += column + [_empty_entry()
                                 for _ in range(COLOR_LEGEND_ROWS - len(column))]
    return handles


def hatch_legend_handles(order: list[str]) -> list[Patch]:
    """Entries of the hatch legend: the virtwip categories, white with their
    hatch, row by row in HATCH_LEGEND_COLUMNS columns (reordered for
    matplotlib, which fills the columns top to bottom)."""
    entries = [Patch(facecolor="white", hatch=hatch,
                     label=VIRTWIP_LABELS.get(name, name.removeprefix(VIRTWIP_PREFIX)))
               for name, hatch in VIRTWIP_HATCHES.items() if name in order]
    rows = -(-len(entries) // HATCH_LEGEND_COLUMNS)  # ceiling division
    entries += [_empty_entry() for _ in range(rows * HATCH_LEGEND_COLUMNS - len(entries))]
    return [entries[row * HATCH_LEGEND_COLUMNS + column]
            for column in range(HATCH_LEGEND_COLUMNS) for row in range(rows)]


def legends_above(fig: plt.Figure, order: list[str], colors: dict[str, str]) -> None:
    """The color legend and, right of it, the hatch legend, side by side,
    centered at the top of the figure, with their bottom edges aligned."""
    color_handles = color_legend_handles(order, colors)
    # borderaxespad=0: placed exactly at the anchors computed below (matplotlib
    # otherwise shifts each legend from its anchor by that pad)
    color_legend = fig.legend(handles=color_handles, loc="lower left", borderaxespad=0,
                              ncol=len(color_handles) // COLOR_LEGEND_ROWS,
                              title=COLOR_LEGEND_TITLE)
    color_legend.get_title().set_color(design.ANNOTATION_COLOR)
    legends = [color_legend]
    hatch_handles = hatch_legend_handles(order)
    if hatch_handles:
        hatch_legend = fig.legend(handles=hatch_handles, loc="lower left", borderaxespad=0,
                                  ncol=HATCH_LEGEND_COLUMNS, title=HATCH_LEGEND_TITLE)
        hatch_legend.get_title().set_color(design.ANNOTATION_COLOR)
        legends.append(hatch_legend)
    # sizes in figure coordinates, then place them next to each other; the
    # tallest ends LEGEND_TOP_PAD_INCHES below the top, all share its bottom edge
    renderer = fig.canvas.get_renderer()
    extents = [legend.get_window_extent(renderer) for legend in legends]
    widths = [extent.width / fig.bbox.width for extent in extents]
    bottom = (1 - max(extent.height for extent in extents) / fig.bbox.height
              - LEGEND_TOP_PAD_INCHES / fig.get_figheight())
    left = 0.5 - (sum(widths) + LEGEND_GAP * (len(legends) - 1)) / 2
    for legend, width in zip(legends, widths):
        legend.set_bbox_to_anchor((left, bottom), transform=fig.transFigure)
        left += width + LEGEND_GAP


def find_memory_csv(arg: str | Path | None) -> Path:
    """memory.csv of a memory measurement directory or file; None: the newest
    below MEASUREMENTS."""
    if arg is None:
        runs = sorted(MEASUREMENTS.glob("memory-*/memory.csv"))
        if not runs:
            raise SystemExit(f"no memory-*/memory.csv below {MEASUREMENTS}")
        return runs[-1]
    path = Path(arg)
    return path / "memory.csv" if path.is_dir() else path


def bar_stacks(df: pl.DataFrame) -> list[str]:
    """The stacks in df: STACK_ORDER first, then the others sorted."""
    stacks = [stack for stack in STACK_ORDER if stack in df["stack"].unique()]
    return stacks + sorted(set(df["stack"].unique()) - set(stacks))


def bar_order(df: pl.DataFrame, categories: list[str]) -> list[str]:
    """The drawn categories (without unmatched and fill) from the bottom:
    BAR_ORDER, then `categories` (the mappings file), then the rest sorted."""
    present = set(df.filter(~(IS_UNMATCHED | IS_FILL))["category"].unique())
    order = [category for category in BAR_ORDER + categories if category in present]
    return list(dict.fromkeys(order)) + sorted(present - set(order))


def stacked_bars(ax: plt.Axes, data: pl.DataFrame, stacks: list[str], order: list[str],
                 colors: dict[str, str]) -> list[float]:
    """One stacked bar per stack in kB, the total above each bar. Returns the
    totals."""
    bottoms = [0.0] * len(stacks)
    for category in order:
        sizes = [
            data.filter((pl.col("stack") == stack) & (pl.col("category") == category))
            ["size"].sum() / KB
            for stack in stacks
        ]
        ax.bar(stacks, sizes, bottom=bottoms, color=colors[category],
               hatch=VIRTWIP_HATCHES.get(category),
               edgecolor=design.FRAME_COLOR, linewidth=design.BAR_EDGE_WIDTH)
        bottoms = [bottom + size for bottom, size in zip(bottoms, sizes)]
    for position, total in enumerate(bottoms):
        ax.text(position, total, f"{total:.1f}", ha="center", va="bottom")
    return bottoms
