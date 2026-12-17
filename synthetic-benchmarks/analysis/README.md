# Analysis: one notebook per metric

Run with `make jupyter` from the repository root, or `jupyter lab` in this folder;
the notebooks import `modules/` and read `../data/` (the files the pipeline writes).
To look at another copy of the data: `BENCH_DATA_DIR=<path to a data folder> jupyter lab`.
Figures go to `figures/{runtime,memory,gc_pressure}/`.

| Notebook | Metric | Data (pipeline stage) |
|---|---|---|
| `runtime.ipynb` | execution and load time, slowdown vs. Native, WAMR break-even | `runtime/bench_runtime.csv` (4) |
| `load_vs_size.ipynb` | load time vs. binary size heatmaps | `bench_runtime.csv` + `memory/section_sizes.csv` |
| `rom.ipynb` | ROM (.text) per category | `memory/section_sizes.csv` |
| `ram.ipynb` | RAM (.data/.bss + dynamic allocations) | `section_sizes.csv` + `memory/dynamic_memory.csv` (2) |
| `memory_requirements.ipynb` | minimum RIOT stack, heap, interpreter stack | `memory/memory_requirements.csv` (1) |
| `dynamic_memory.ipynb` | bytes allocated per iteration | `memory/dynamic_memory.csv` (2) |
| `gc_pressure.ipynb` | execution/load time vs. heap size (GC runtimes) | `runtime/gc_pressure_runtime.csv` (3) |
| `profiles.ipynb` | benchmark profiles | `benchmark_profiles.csv` |

`modules/importers.py` parses the pipeline's CSVs (also stage 1 and GC pressure) and
converts JerryScript's KiB values to bytes; `modules/paths.py` resolves the data folder.
