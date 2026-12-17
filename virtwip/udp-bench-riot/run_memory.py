#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""Static memory usage of udp-bench-riot per network stack.

For every stack, build the application (app/, UPLINK=usb as in the sweep;
IPv6 only, so lwip and virtwip match GNRC) into a fresh build directory, run cosy (RIOT's dist/tools/cosy, fetched on
first use) on the ELF and map file, and sum the symbol sizes per category and
section (.text, .data, .bss). The categories come from a mappings file (YAML):

    mappings:
      default:              # always used
        - category: Kernel
          prefixes:
            - [core]
            - [sys, ztimer*]   # * at the start/end of the last element: wildcard
      nrf52840dk:           # board-specific, checked before default
        - ...
      virtwip:              # stack-specific, checked before board and default
        - ...

A symbol's path is the cosy path plus the symbol name, e.g.
[pkg, lwip, src, core, udp.c, udp_input]. Within one level the first matching
prefix wins; symbols without a match go to "Unknown (<first path element>)"
and are listed in unmatched.csv.

Output: measurements/memory-<date>/ (or --out) with memory.csv (one row per
stack, category and section), unmatched.csv, symbols-<stack>.json (the raw cosy
output, for writing the mappings) and logs/ with the build and cosy logs.
"""

import argparse
import csv
import json
import os
import shutil
import subprocess
import sys
from datetime import datetime
from pathlib import Path

import yaml

SCRIPT_DIR = Path(__file__).resolve().parent
APP_DIR = SCRIPT_DIR / "app"  # the RIOT application

# cosy's symbol types
SECTIONS = {"t": ".text", "d": ".data", "b": ".bss"}

CSV_FIELDS = ["stack", "board", "category", "section", "size",
              "section_total_size", "total_size"]
UNMATCHED_FIELDS = ["stack", "section", "size", "path"]

Prefix = tuple[str, ...]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0],
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__.split("\n\n", 1)[1],
    )
    parser.add_argument("--stacks", type=str.split, default=["gnrc", "lwip", "virtwip"],
                        help='stacks (default: "%(default)s")')
    parser.add_argument("--board", default="nrf52840dk")
    parser.add_argument("--uplink", default="usb", choices=["usb", "radio"])
    parser.add_argument("--family", default="ipv6", choices=["ipv6", "ipv4", "dual"],
                        help="IP version lwip and virtwip are built with, dual: both "
                        "(default: %(default)s; GNRC is IPv6 only)")
    parser.add_argument("--mappings", type=Path, default=SCRIPT_DIR / "symbol-mappings.yml",
                        help="category mappings (default: symbol-mappings.yml)")
    parser.add_argument("--make-args", type=str.split, default=[],
                        help='extra make arguments, e.g. "DEVELHELP=1 -j8"')
    parser.add_argument("--out", type=Path,
                        help="output directory (default: measurements/memory-<date>)")
    config = parser.parse_args()
    if config.out is None:
        config.out = (SCRIPT_DIR / "measurements"
                      / f"memory-{datetime.now():%Y%m%d-%H%M%S}")
    return config


def load_mappings(mappings_file: Path) -> dict[str, list[tuple[Prefix, str]]]:
    """Mappings file -> {level: [(prefix, category), ...]} in file order;
    level is "default", a board or a stack name."""
    with open(mappings_file) as file:
        data = yaml.safe_load(file) or {}
    levels = data.get("mappings")
    if not isinstance(levels, dict):
        raise SystemExit(f"{mappings_file}: 'mappings' must be a mapping "
                         "keyed by 'default', board or stack names")

    mappings = {}
    for level, entries in levels.items():
        rules = mappings.setdefault(str(level), [])
        for entry in entries or []:
            category = entry.get("category")
            for prefix in entry.get("prefixes") or []:
                if category and isinstance(prefix, list) and prefix:
                    rules.append((tuple(str(element) for element in prefix), category))
    return mappings


def _element_matches(pattern: str, element: str) -> bool:
    """`pattern` with an optional * at its start and/or end."""
    if len(pattern) > 1 and pattern.startswith("*") and pattern.endswith("*"):
        return pattern[1:-1] in element
    if pattern.endswith("*"):
        return element.startswith(pattern[:-1])
    if pattern.startswith("*"):
        return element.endswith(pattern[1:])
    return pattern == element


def _prefix_matches(prefix: Prefix, path: list[str]) -> bool:
    """All elements but the last match exactly, the last one with wildcards."""
    if len(prefix) > len(path):
        return False
    return (list(prefix[:-1]) == path[:len(prefix) - 1]
            and _element_matches(prefix[-1], path[len(prefix) - 1]))


def categorize(path: list[str], rules: list[tuple[Prefix, str]]) -> str | None:
    for prefix, category in rules:
        if _prefix_matches(prefix, path):
            return category
    return None


def process_symbols(symbols: list[dict], mappings: dict, board: str, stack: str
                    ) -> tuple[dict[tuple[str, str], int], list[dict]]:
    """Sum the symbol sizes per (category, section).

    Returns the sums and the unmatched symbols."""
    # stack before board before default
    rules = mappings.get(stack, []) + mappings.get(board, []) + mappings.get("default", [])
    sizes: dict[tuple[str, str], int] = {}
    unmatched = []
    for symbol in symbols:
        size = symbol.get("size", 0)
        if not size:
            continue
        path = list(symbol.get("path") or [])
        if symbol.get("sym"):
            path.append(symbol["sym"])
        section = SECTIONS.get(str(symbol.get("type", "")).lower(), "unknown")

        category = categorize(path, rules)
        if category is None:
            category = f"Unknown ({path[0]})" if path else "Unknown"
            unmatched.append({"stack": stack, "section": section, "size": size,
                              "path": "/".join(path)})
        sizes[(category, section)] = sizes.get((category, section), 0) + size
    return sizes, unmatched


def make(config: argparse.Namespace, stack: str, bindir: Path, target: str,
         logfile: Path) -> bool:
    command = ["make", "-C", str(APP_DIR), f"BOARD={config.board}", f"STACK={stack}",
               f"UPLINK={config.uplink}", f"BINDIR={bindir}",
               f"FAMILY={'ipv6' if stack == 'gnrc' else config.family}",  # GNRC: IPv6 only
               # as run_benchmark.py builds it: the sweep starts the benchmark
               *(["BENCH_AUTOSTART=0"] if config.uplink == "usb" else []),
               *config.make_args, target]
    with open(logfile, "w") as log:
        return subprocess.run(command, stdout=log, stderr=subprocess.STDOUT).returncode == 0


def analyze_stack(config: argparse.Namespace, stack: str, mappings: dict
                  ) -> tuple[list[dict], list[dict]]:
    """Build one stack and run cosy; rows for memory.csv and unmatched.csv."""
    print(f"{stack}: build", flush=True)
    bindir = APP_DIR / "bin" / f"{config.board}-{stack}-{config.uplink}-memory"
    shutil.rmtree(bindir, ignore_errors=True)  # a fresh build, nothing left over
    logs = config.out / "logs"
    if not make(config, stack, bindir, "all", logs / f"build-{stack}.log"):
        print(f"{stack}: build failed, see {logs / f'build-{stack}.log'}")
        return [], []
    print(f"{stack}: cosy", flush=True)
    if not make(config, stack, bindir, "cosy-output", logs / f"cosy-{stack}.log"):
        print(f"{stack}: cosy failed, see {logs / f'cosy-{stack}.log'}")
        return [], []

    symbols_json = config.out / f"symbols-{stack}.json"
    shutil.copy(bindir / "symbols.json", symbols_json)
    symbols = json.loads(symbols_json.read_text())["symbols"]
    sizes, unmatched = process_symbols(symbols, mappings, config.board, stack)

    section_totals: dict[str, int] = {}
    for (_, section), size in sizes.items():
        section_totals[section] = section_totals.get(section, 0) + size
    total = sum(section_totals.values())
    unmatched_size = sum(symbol["size"] for symbol in unmatched)
    print(f"{stack}: {total} B in total, {len(unmatched)} symbols ({unmatched_size} B) "
          "without category")

    rows = [{"stack": stack, "board": config.board, "category": category,
             "section": section, "size": size,
             "section_total_size": section_totals[section], "total_size": total}
            for (category, section), size in sorted(sizes.items())]
    return rows, sorted(unmatched, key=lambda symbol: -symbol["size"])


def write_csv(path: Path, fields: list[str], rows: list[dict]) -> None:
    with open(path, "w", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


def main() -> None:
    config = parse_args()
    venv_bin = Path.home() / ".riotvenv/bin"  # pyelftools for the virtwip build
    if venv_bin.is_dir():
        os.environ["PATH"] = f"{venv_bin}:{os.environ['PATH']}"
    mappings = load_mappings(config.mappings)
    (config.out / "logs").mkdir(parents=True, exist_ok=True)

    rows, unmatched = [], []
    for stack in config.stacks:
        stack_rows, stack_unmatched = analyze_stack(config, stack, mappings)
        rows += stack_rows
        unmatched += stack_unmatched

    write_csv(config.out / "memory.csv", CSV_FIELDS, rows)
    write_csv(config.out / "unmatched.csv", UNMATCHED_FIELDS, unmatched)
    print(f"results: {config.out}")
    if not rows:
        sys.exit(1)


if __name__ == "__main__":
    main()
