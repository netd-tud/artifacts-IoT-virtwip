# Artifacts for the Real-World Example

This repository provides a reproducible pipeline for benchmarking the lwIP network stack running
inside the Femto-Container eBPF interpreter on RIOT (`virtwip`), against native lwIP and RIOT's
GNRC.
The workflow is containerized and produces round-trip time, goodput and memory artifacts.

## Requirements

- Possess a [nrf52840-dk](https://www.nordicsemi.com/Products/Development-hardware/nRF52840-DK)
  and two USB cables (J-Link and the board's own "nRF USB" port)
- Docker
- dialout group membership (debian)
- [SEGGER J-Link Software](https://www.segger.com/downloads/jlink/) installed under `/opt/SEGGER`
  (not redistributable, so not part of the image)
- NetworkManager and nftables on the host (USB network setup)

## Quick Start

> [!CAUTION]
> Running the full sweep takes around 1 h 35 min and flashes your board 5 times.
>
> Sweep: 180 points plus 2 dual-stack points, 30 s each <br>
> Memory: a few minutes, no flashing

The host's network setup is not containerized, it changes the host's network. With the board
connected and running, run once (again after every host reboot):

```shell
sudo udp-bench-riot/usb_setup.sh
```

To launch the artifact pipeline in the pre-configured Docker container and start the Jupyter Lab
server, run:

```shell
make all
```

The first run builds the Docker image (around 15 minutes).

## Workflow Overview

The pipeline consists of two sequential stages:

**Stage 1** - Sweep:

- Purpose: Measure the round-trip time and goodput of every stack over Ethernet over USB
  (CDC-ECM). Each stack is built and flashed once per address family; the benchmark server
  (`bench_server.py`) hands the running node its pacing and payload size. Two series:
  - `echo`: ping-pong, exactly one ping in flight, the node reports the RTT of each echo
    (3 runs per point, payload sizes 16 to 1024 B)
  - `one_way`: the node sends at a fixed interval from 1 s down to back to back, the server only
    counts (goodput)

  Afterwards lwip and virtwip are built dual-stack (IPv4 and IPv6) and their echo points measured
  at 512 B.
- Output: `udp-bench-riot/measurements/usb-<date>/`
  - `results.csv`: Pings sent and received, goodput, ping rate, errors and crashes per point and run
  - `rtt.csv`: Every RTT the node reported at the echo points
  - `sweep.env`: The settings of the sweep
  - `logs/`: Build, flash and node console logs

**Stage 2** - Memory:

- Purpose: Build every stack for the nrf52840dk over USB and measure its static memory with Cosy,
  split into categories (kernel, lwIP, virtwip glue, VM memory, ...)
- Output: `udp-bench-riot/measurements/memory-<date>/`
  - `memory.csv`: ROM and RAM per stack, category and section
  - `unmatched.csv`: Symbols without a category, largest first
  - `symbols-<stack>.json`: Raw Cosy output

## Viewing Results:

To start the Jupyter Lab server on http://127.0.0.1:8888 and record any missing artifacts, run:

```shell
make all
```

A stage counts as missing when `udp-bench-riot/measurements/` holds no finished run of it: for
Stage 1 a `usb-*` folder with `results.csv` and without `INCOMPLETE` (written before the sweep,
removed once it succeeded), for Stage 2 a `memory-*` folder with `memory.csv`. Stage 2 runs first,
it needs no board.

`plots.ipynb` draws the RTT and goodput figures of the newest sweep, `memory.ipynb` the memory
figure; `SAVE = True` writes them to `udp-bench-riot/analysis/figures/`. The tables of the
newest sweep are printed by:

```shell
make tables
```

## Rerunning Parts

Use the following make targets to rerun specific pipeline stages or parts of them:

| Command          | Effect                                                                                 |
| ---------------- | -------------------------------------------------------------------------------------- |
| `make results`   | Records the missing artifacts without starting Jupyter Lab.                           |
| `make sweep`     | Runs Stage 1 again into a new `measurements/usb-<date>/`.                              |
| `make memory`    | Runs Stage 2 again into a new `measurements/memory-<date>/`.                           |
| `make build`     | Builds the firmware of all stacks.                                                     |
| `make flash`     | Flashes one stack to the board; `make term` opens its console.                         |
| `make native`    | Runs one stack on native64 over `tap0` (host: `tapsetup -c 1`), with `make server`.    |
| `make shell`     | Opens a shell in the container.                                                        |
| `make clean`     | Removes the firmware builds (`udp-bench-riot/app/bin`).                                |
| `make mrproper`  | Removes all build outputs, RIOT's package cache (`RIOT/build`) and the Docker image.   |

Measurements, figures and `analysis/.venv` are never removed. The notebooks show the newes
measurement, so after `make sweep` or `make memory` run `make` to view it. `make help` lists the
targets.

The targets take these variables (`make <target> VAR=value`):

| Variable                    | Default                    | Effect                                                         |
| --------------------------- | -------------------------- | -------------------------------------------------------------- |
| `BOARD`, `UPLINK`, `FAMILY` | `nrf52840dk`, `usb`, `ipv6` | Target of `build`, `flash`, `term` (`FAMILY` also `native`)   |
| `STACKS`                    | `gnrc lwip virtwip`        | Stacks of `build` (gnrc is IPv6 only)                          |
| `STACK`                     | `virtwip`                  | Stack of `flash`, `term`, `native`                             |
| `NATIVE_BOARD`              | `native64`                 | Board of `native`                                              |
| `JOBS`                      | `nproc`                    | Parallel jobs of the firmware builds (`make -j` does not reach them) |
| `APP_ARGS`                  |                            | Extra make arguments of the firmware builds, e.g. `PROFILE=1`  |
| `SWEEP_ARGS`                |                            | Arguments of `run_benchmark.py`, e.g. `--stacks "lwip virtwip"` |
| `MEMORY_ARGS`               |                            | Arguments of `run_memory.py`                                   |
| `SERVER_ARGS`               | `:: 12346`                 | Arguments of `bench_server.py`                                 |
| `TABLES_ARGS`               |                            | Arguments of `tables.py`                                       |
| `LAB_PORT`                  | `8888`                     | Port of Jupyter Lab                                            |
| `IMAGE`                     | `virtwip-build`            | Name of the Docker image                                       |

## Internal Working

### Repositories:

| Directory          | Content                                                                                   |
| ------------------ | ----------------------------------------------------------------------------------------- |
| `RIOT/`            | RIOT with `pkg/virtwip` (lwIP in the VM) and `pkg/femto-container`                        |
| `femto-container/` | The eBPF interpreter (`PKG_SOURCE_LOCAL` of `pkg/femto-container`)                        |
| `lwip/`            | lwIP 2.2.1 (`PKG_SOURCE_LOCAL` of `pkg/virtwip`)                                          |
| `udp-bench-riot/`  | The benchmark application, server, sweep and analysis, see its README                     |

### Container:

The `Dockerfile` reproduces the toolchain of the development host: Ubuntu 26.04, clang/LLVM
21.1.8 (eBPF image), arm-none-eabi-gcc 14.2.1 with newlib 4.6, gcc 15 with multilib (native32),
OpenOCD 0.12 and Python with pyelftools 0.33 and `udp-bench-riot/analysis/requirements.txt`.
The image is rebuilt when one of its files changes (stamp `.virtwip-image`).

The `virtwip-docker` script runs a command in it (`./virtwip-docker [--hw] [cmd...]`, default
`bash`; `./virtwip-docker build [--analysis]` builds the image). The workspace is mounted at its
host path and the command runs with the host user's uid, so outputs land in the host tree and
host and container builds can share `app/bin` and `RIOT/build`. `--hw` adds the host network
(the node's USB interface, `tap0`), the USB and serial devices and `/opt/SEGGER`.
`VIRTWIP_DOCKER_ARGS` passes extra `docker run` options.

### Executing Benchmarks:

The `run_benchmark.py` script flashes the board, waits for the node and the host's USB address,
starts the benchmark through the node's shell and runs `bench_server.py` for every point. A node
that crashes or stops is reset before the next point. All options are listed by
`./run_benchmark.py --help`.

### Static Memory Analyzes:

The `run_memory.py` script builds every stack and analyzes its memory footprint using Cosy.
Cosy is a RIOT tool for binary analyzes which matches the symbols
from the compiler generated symbol table to their sections.
The `symbol-mappings.yml` specifies which symbols belong to which category.
