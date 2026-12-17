"""Loads the pipeline's CSV files into polars data frames.

Every parser translates the environment names (env_translation) and the
benchmark names (benchmark_translation), so all frames join on the same keys.
Paths default to the files the Makefile writes (see modules/paths.py).
"""
from functools import cache
from typing import Tuple

import polars as pl
from polars import DataFrame

from modules.data import b_order, benchmark_translation, env_translation, classify_ram_category, classify_rom_category
from modules.design import bc_palette
from modules.paths import data

US_TO_MS = 1 / 1_000
# jerryscript's HEAP and STACK are in KiB (JERRY_GLOBAL_HEAP_SIZE, JERRY_STACK_LIMIT)
KIB = 1024
GC_ENVIRONMENTS = ["JerryScript", "MicroPython", "Lua"]


def update_env(df: pl.DataFrame) -> pl.DataFrame:
    return df.with_columns(environment=pl.col("environment").replace(env_translation))


def update_benchmark(df: pl.DataFrame) -> pl.DataFrame:
    return df.with_columns(benchmark=pl.col("benchmark").replace(benchmark_translation))


def check_completeness(df: pl.DataFrame, environments=bc_palette.keys()):
    difference = set(df["environment"].unique().to_list()).symmetric_difference(environments)
    if difference:
        raise ValueError(f"Environments missing or unknown: {difference}")


def check_correctness(df: pl.DataFrame):
    wrong = df.filter(~pl.col("correct"))
    if wrong.height:
        raise ValueError("Correctness check failed:\n"
                         f"{wrong.select('benchmark', 'environment').unique()}")


def sort_benchmarks(df: pl.DataFrame) -> pl.DataFrame:
    return df.sort(pl.col("benchmark").cast(pl.Enum(b_order)))


@cache
def parse_benchmark_df(path: str = data("runtime/bench_runtime.csv")) -> pl.DataFrame:
    """One row per environment and benchmark: load and execution times per
    iteration (lists, ms), their means and the slowdowns against Native."""
    benchmark_df = update_benchmark(update_env(pl.read_csv(path)))
    check_correctness(benchmark_df)
    check_completeness(benchmark_df)

    native = lambda col: pl.col(col).filter(pl.col("environment") == "Native").first().over("benchmark")
    benchmark_df = (
        benchmark_df.lazy()
        .with_columns(
            load_program_ms=pl.col("load_program_us") * US_TO_MS,
            init_runtime_ms=pl.col("init_runtime_us") * US_TO_MS,
            execution_time_ms=pl.col("execution_time_us") * US_TO_MS,
        )
        .group_by(["environment", "benchmark"])
        .agg(
            load=pl.col("init_runtime_ms") + pl.col("load_program_ms"),
            exec=pl.col("execution_time_ms"),
        )
        .with_columns(
            total=pl.col("load") + pl.col("exec"),
            load_avg=pl.col("load").list.mean(),
            exec_avg=pl.col("exec").list.mean(),
        )
        .with_columns(total_avg=pl.col("total").list.mean())
        .with_columns(
            exec_rel=pl.col("exec_avg") / native("exec_avg"),
            total_rel=pl.col("total_avg") / native("total_avg"),
            load_fraction=pl.col("load_avg") / pl.col("total_avg"),
        )
        .collect()
    )
    return sort_benchmarks(benchmark_df)


@cache
def parse_mem_df(path: str = data("memory/section_sizes.csv")) -> pl.DataFrame:
    mem_df = update_benchmark(update_env(pl.read_csv(path)))
    check_completeness(mem_df)
    return mem_df


@cache
def parse_requirements_df(path: str = data("memory/memory_requirements.csv")) -> pl.DataFrame:
    """Stage 1 minimums (without the 1.1 margin stage 2 adds), in bytes:
    riot_stack (all), heap (GC runtimes), stack (interpreter stack of Femto,
    WAMR and JerryScript). Missing values are null (not applicable, or the
    measurement failed and stage 2 kept the config value)."""
    df = update_benchmark(update_env(pl.read_csv(path)))
    df = df.rename({c: c.lower() for c in df.columns if c.isupper()})
    is_jerry = pl.col("environment") == "JerryScript"
    df = df.with_columns(
        pl.when(is_jerry).then(pl.col(c) * KIB).otherwise(pl.col(c)).alias(c)
        for c in ("heap", "stack") if c in df.columns
    )
    check_completeness(df)
    return sort_benchmarks(df)


def parse_stack_heap_df(path: str = data("memory/memory_requirements.csv")) -> Tuple[pl.DataFrame, pl.DataFrame]:
    """The RIOT stack and heap minimums in the shape build_ram_df's callers used."""
    df = parse_requirements_df(path)
    stack_df = (
        df.select(["benchmark", "board", "environment", "riot_stack"])
        .with_columns(category=pl.lit("Stack"), type=pl.lit("os"))
    )
    heap_df = (
        df.select(["benchmark", "board", "environment", "heap"])
        .filter(pl.col("heap").is_not_null() & (pl.col("heap") != 0))
    )
    return stack_df, heap_df


@cache
def parse_dyn_mem_df(path: str = data("memory/dynamic_memory.csv")) -> pl.DataFrame:
    """Mean bytes allocated per iteration (malloc_monitor), one row per
    environment and benchmark, shaped like section_sizes rows."""
    dyn_mem_df = update_benchmark(update_env(pl.read_csv(path)))
    return (
        dyn_mem_df
        .group_by(["benchmark", "board", "environment"])
        .agg(category=pl.lit("Runtime"), type=pl.lit("dynamic"),
             size=pl.col("allocated").mean().cast(pl.Int64))
    )


@cache
def parse_dyn_mem_raw_df(path: str = data("memory/dynamic_memory.csv")) -> pl.DataFrame:
    """Bytes allocated per iteration, one row per iteration."""
    return sort_benchmarks(update_benchmark(update_env(pl.read_csv(path))))


@cache
def parse_gc_pressure_df(path: str = data("runtime/gc_pressure_runtime.csv")) -> pl.DataFrame:
    """Load and execution time per heap size of the GC runtimes.

    heap is in bytes. *_rel are percentages: times relative to the slowest
    heap of the benchmark, heap relative to the smallest heap that ran."""
    df = update_benchmark(update_env(pl.read_csv(path)))
    check_correctness(df)
    check_completeness(df, GC_ENVIRONMENTS)
    df = df.with_columns(
        heap=pl.when(pl.col("environment") == "JerryScript").then(pl.col("heap") * KIB).otherwise(pl.col("heap"))
    )
    over = ["environment", "benchmark"]
    return (
        df.lazy()
        .with_columns(
            load_ms=(pl.col("load_program_us") + pl.col("init_runtime_us")) * US_TO_MS,
            exec_ms=pl.col("execution_time_us") * US_TO_MS,
        )
        .group_by(["benchmark", "environment", "heap"])
        .agg(
            load=pl.col("load_ms").mean(),
            load_std=pl.col("load_ms").std(),
            exec=pl.col("exec_ms").mean(),
            exec_std=pl.col("exec_ms").std(),
        )
        .with_columns(
            max_exec=pl.col("exec").max().over(over),
            max_load=pl.col("load").max().over(over),
            min_heap=pl.col("heap").min().over(over),
        )
        .with_columns(
            exec_rel=pl.col("exec") / pl.col("max_exec") * 100,
            load_rel=pl.col("load") / pl.col("max_load") * 100,
            # the std shading is drawn around exec_rel/load_rel: same scale
            exec_rel_std=pl.col("exec_std") / pl.col("max_exec") * 100,
            load_rel_std=pl.col("load_std") / pl.col("max_load") * 100,
            heap_rel=pl.col("heap") / pl.col("min_heap") * 100,
        )
        .sort(["environment", "benchmark", "heap"])
        .collect()
    )


def build_rom_df(mem_df: pl.DataFrame) -> DataFrame:
    """.text per category (Multi-Purpose OS, Runtime, Application, Other), wide."""
    return (
        mem_df
        .filter(pl.col("type") == ".text")
        .with_columns(pl.col("category").map_elements(classify_rom_category, return_dtype=pl.String))
        .group_by(["benchmark", "board", "environment", "category"])
        .agg(pl.col("size").sum())
        .sort(pl.col("benchmark").cast(pl.Enum(b_order)))
        .pivot(on="category", values="size").fill_null(0)
    )


def build_ram_df(mem_df: pl.DataFrame, dyn_mem_df: pl.DataFrame) -> DataFrame:
    """.data + .bss per category plus the dynamic allocations (as Runtime), wide."""
    return (
        mem_df.filter(pl.col("type").is_in([".bss", ".data"]))
        .select(["benchmark", "board", "environment", "category", "type", "size"])
        .extend(dyn_mem_df.select(["benchmark", "board", "environment", "category", "type", "size"]))
        .with_columns(pl.col("category").map_elements(classify_ram_category, return_dtype=pl.String))
        .group_by(["benchmark", "board", "environment", "category"])
        .agg(pl.col("size").sum())
        .sort(pl.col("benchmark").cast(pl.Enum(b_order)))
        .pivot(on="category", values="size").fill_null(0)
    )
