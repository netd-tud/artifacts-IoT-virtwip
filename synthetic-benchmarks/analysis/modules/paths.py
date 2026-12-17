"""Where the notebooks read their data from.

Defaults to the repo's data/ folder. Set BENCH_DATA_DIR to read another copy,
e.g. BENCH_DATA_DIR=/path/to/other/data jupyter lab
"""
import os
from pathlib import Path

DATA_DIR = Path(os.environ.get("BENCH_DATA_DIR", Path(__file__).resolve().parents[2] / "data"))
FIGURE_DIR = Path(__file__).resolve().parents[1] / "figures"


def data(relative: str) -> str:
    return str(DATA_DIR / relative)


def figure(relative: str) -> str:
    path = FIGURE_DIR / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    return str(path)
