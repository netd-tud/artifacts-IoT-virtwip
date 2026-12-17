# udp-bench-riot

Client for RIOT's UDP benchmark (`sys/test_utils/benchmark_udp`) on lwIP in a
femto-container (`pkg/virtwip`), upstream lwIP (`pkg/lwip`) or GNRC. The
server is `bench_server.py`, a port of RIOT's `dist/tools/benchmark_udp`: the
node sends sequence-numbered packets, the server echoes them and shows
goodput, loss and round-trip time. Both sides differ from the stock
benchmark, see [Differences to RIOT's stock benchmark](#differences-to-riots-stock-benchmark).

The stack is built with one IP version, `FAMILY=ipv6` (default) or
`FAMILY=ipv4` (lwip and virtwip only, with ARP; GNRC is IPv6 only), or with
both, `FAMILY=dual` (lwip and virtwip, the whole stack; the benchmark runs over
IPv6). With IPv4 the node gets the static address `192.168.100.10/24` (`BENCH_ADDR`,
`BENCH_NETMASK`, `BENCH_GW`). `benchmark_udp` uses IPv4 when the server is an IPv4 address (RIOT
`b14d67d7c3`), IPv6 otherwise.

## Layout

- `app/`: the RIOT application (`Makefile`, `main.c`, binaries in `app/bin/`)
- `bench_server.py`: the benchmark server (Python port of RIOT's
  `dist/tools/benchmark_udp`, standard library only)
- `run_benchmark.py`: measurement sweep over USB, results in `measurements/`
- `docs/`: class diagram of `run_benchmark.py`
- `usb_setup.sh`: host setup for `UPLINK=usb` (NetworkManager profile, firewall allowlist)
- `run_memory.py`, `symbol-mappings.yml`: static memory usage per stack (cosy)
- `analysis/`: figures from the measurements

## Build

```sh
cd app
make STACK=virtwip            # default; STACK=lwip or STACK=gnrc
make BOARD=native32 STACK=lwip
make STACK=lwip FAMILY=ipv4   # IPv4 instead of IPv6
make STACK=lwip FAMILY=dual   # IPv4 and IPv6, run over IPv6
make benchmark-server         # RIOT's C server -> app/bin/benchmark_server (optional)
```

Binaries go to `app/bin/<board>-<stack>-<family>/`. The virtwip build needs `pyelftools`
(e.g. `PATH=~/.riotvenv/bin:$PATH`).

## Run

Host setup once: `tapsetup -c 1`.

```sh
./bench_server.py :: 12346                           # terminal 1
app/bin/native64-virtwip-ipv6/udp-bench-riot.elf tap0     # terminal 2
```

The node starts the benchmark 3 s after boot towards `ff02::1` (all nodes;
with a single tap device that reaches the server). With `FAMILY=ipv4` it is
`192.168.100.100` (the host's `tapbr0`); the server, bound to
`::`, shows the node as `::ffff:192.168.100.10`. Change it with
`BENCH_SERVER=<addr>` / `BENCH_PORT=<port>` at build time, or build with
`BENCH_AUTOSTART=0` and use the shell: `bench_udp start <addr> [port]`.

The port is 12346 (`BENCH_PORT`), not `benchmark_udp`'s default 12345, which
UHCP uses (prefix distribution of RIOT's border router).

Server options: `-d <µs>` (the C server's `-i`), `-i` interval instead of
ping-pong, `-s <bytes>` UDP payload size of the pings, at least the 16-byte
benchmark header (the C server's `-s` is the padding after it), `-o`
one-way (no echo). By default (ping-pong) the node sends the next ping once
it has received and processed the echo of the previous one, so exactly one
ping is in flight; `-d` is the most it waits for an echo (a lost echo, or
`-o`), 0 does not wait. With `-i` the node starts a send every `-d` µs
instead; a node that cannot keep up skips the starts it missed. Both are
local RIOT changes, see
[Differences](#differences-to-riots-stock-benchmark). `bench_server.py` prints the statistics once
per second and computes the goodput from the arrival times of the first and
last ping (the C server divides by 1 + whole seconds since the
configuration). The pacing and size are sent to the node with the
first reply, so the node must be able to receive.

Stop native nodes with `kill -9`: RIOT native ignores SIGTERM and the process
keeps `tap0` open.

## USB (nrf52840dk)

`UPLINK=usb` connects the node over Ethernet over USB (CDC-ECM, RIOT's
`usbus_cdc_ecm`) on the board's own USB port ("nRF USB"); a second cable to
the host is needed. The console stays on the J-Link UART (115200 Bd), so the
shell does not share the link with the network. All three stacks work:
`pkg/lwip` and `pkg/virtwip` add the CDC-ECM netif in their own auto-init
step right after USB's (`init_devs/auto_init_usbus_cdc_ecm.c`), since
`usbus_cdcecm_init()` clears the device and runs after lwIP's bootstrap.

Host setup once, with the node running (Linux creates the interface
`enx<MAC>` when the node enumerates):

```sh
sudo ./usb_setup.sh            # NetworkManager profile: fe80::1, 192.168.202.1/24, no DHCP; allowlist
sudo ./usb_setup.sh --remove   # undo
```

The allowlist (nftables table `inet virtwip_usb`) lets the host send only the
server's packets (UDP source port 12346, `PORT=...` for another) and IPv6
neighbor discovery to the node; ARP is not filtered. Otherwise the host's
service discovery (WS-Discovery, mDNS) slows pings in the first seconds after
every node reset. It survives node resets, but not a reboot of the host: run
the script again then.

Without the profile NetworkManager tries DHCP on the interface and restarts
it every 45 s. The interface disappears on every node reset and comes back
with the same name; the profile is applied again each time. While the host
checks that `fe80::1` is unused (duplicate address detection, about 1–2 s
after the interface appears), a neighbor query for it from a node without a
confirmed address of its own looks like a second claim, and Linux disables
the address. Hence the sweep starts the benchmark only once the address is
usable.

### Profiling

`PROFILE=1` adds the CPU time of every thread to `ps` (`schedstatistics`, with
thread names), for every stack. With `STACK=virtwip` the shell command
`vmprof` splits each thread's CPU time into time in the VM interpreter and
glue (helpers, flow calls, sock and netdev glue, drivers, the benchmark) and
counts the VM instructions (see `pkg/virtwip/doc.md`). Typed into `make
term`: `vmprof reset`, let the benchmark run, then `vmprof <round trips>` for
the values per round trip. For lwip or gnrc, the difference of two `ps`
outputs gives the same CPU times.

## Sweep

`./run_benchmark.py` (Python 3, standard library only) measures over USB, see
[USB (nrf52840dk)](#usb-nrf52840dk) for the host setup. It flashes every
stack once per address family and runs the server with all combinations of
pacing and UDP payload size (a new server instance hands the running node its
pacing and the padding after the 16-byte header that gives this size), in two
series (column `mode` in `results.csv`, the pacing in `pacing` and
`pacing_us`):

- **`echo`** for the RTT, paced **ping-pong** (`pacing` = `ping_pong`): the
  node sends the next ping as soon as it has received and processed the
  echo of the previous one, so exactly one ping is in flight and the RTT
  holds no queueing in the stack. The server echoes every ping and the node
  reports the RTT of each echo in its next ping. One point per payload size;
  `pacing_us` is the most the node waits for an echo before it sends the
  next ping anyway (`--echo-timeout`, a lost echo).
- **`one_way`** for the goodput, paced by an **interval**: the node starts a
  send every interval, the same offered load for every stack, down to 0
  (back to back). A stack that cannot keep up skips the starts it missed, so
  it sends as fast as it can, without bursts; its send rate then stays below
  1 / interval. The server only counts the pings. Echoes would cost the node
  CPU time on its receive path and share the USB bus, so the goodput would
  mix sending and receiving; a stack that drops echoes would even gain.

Options (`./run_benchmark.py --help`), each also settable through the
environment variable of the same name:

```sh
./run_benchmark.py --stacks "lwip virtwip" --goodput-intervals "2000 0" --sizes "16 1024"
DURATION=10 ./run_benchmark.py --make-args "PKGDIRBASE=... -j8"
```

Defaults: stacks `gnrc lwip virtwip`, families `ipv6` (`--families "ipv6
ipv4"` adds IPv4; each firmware is built with only its family), echo timeout
(`--echo-timeout`) 100 ms, one-way intervals (`--goodput-intervals`)
`1000000 100000 50000 20000 10000 5000 2000 1000 0` µs (the short ones where
the stacks saturate), UDP payload sizes (`--sizes`)
`16 64 256 512 1024` (16: the header only), 3 runs of the echo points
(`--echo-runs`) and 1 of the one-way points (`--goodput-runs`; the node is
reset before every run but the first), 30 s per point
(`--duration`). Echo points
run longer until the node has reported 20 RTTs (`--min-rtt-samples`), at
most 60 s (`--max-duration`); after that window the server waits up to the
echo timeout + 1 s for the echo still in flight, so it does not count as
lost.
After that, lwip and virtwip are built dual-stack once more (`FAMILY=dual`,
family `dual` in the CSV files, run over IPv6) and their echo points measured
at 512 B (`--dual-sizes`, empty: skip) in 1 run (`--dual-runs`): the RTT series
against the IPv6-only build shows what lwIP's IPv4 timers (`etharp_tmr`,
`ip_reass_tmr`) add to the 1 s timer tick.
Console `--tty /dev/ttyACM0` at 115200 Bd. Extra make arguments go to every
build (`--make-args`, recorded in `sweep.env`), e.g. `GNRC_TX_SYNC=0`. The
full default sweep (180 points, plus 2 dual-stack points) takes about 1 h
35 min.

The node is built without autostart. After every flash or reset the sweep
waits for the node's boot message and for the host's address on the new USB
interface (`fe80::1` or `192.168.202.1`, past duplicate address detection),
then starts the benchmark through the shell and waits for its first ping. A
node that cannot send yet right after boot (its own address still being
checked) stops the benchmark after 100 send errors within a fraction of a
second; the sweep then starts it again (up to 5 times). A node that stops
answering or crashes is reset before the next point, as is one whose
benchmark stopped itself after `BENCH_MAX_ERRORS_IN_A_ROW` send or receive
errors in a row (`stopped`).

Results go to `measurements/usb-<date>/`: `results.csv` (one row per point
and run: pings sent and received, goodput, ping rate, errors and crashes
seen in the node output; for echo points also echoes received and RTT
reports), `rtt.csv` (every RTT the node reported at the echo points: `time_since_config_s`, `carrier_seq_no` of the ping that
carried it, `rtt_us`), `sweep.env` (the settings, `UPLINK="usb"`) and
`logs/` (build, flash and node console logs). A ping carries only the RTT of
the node's latest echo; when more than one echo arrives between two pings
the earlier RTTs are lost, which `rtts_not_reported` in `results.csv` counts
(with ping-pong never: the next ping waits for the echo).
The node keeps the send times of the last `RECORD_CACHE_SIZE` pings (64, set
in `app/Makefile`) to match the echoes. The server runs inside the sweep
(`bench_server.py`), so there are no server logs to parse. The classes of
the script are drawn in [`docs/run_benchmark.md`](docs/run_benchmark.md).

The figures come from the notebook `analysis/plots.ipynb` (start Jupyter in
`analysis/`; `MEASUREMENT` selects the sweep, `None` the newest; `FAMILIES`
the address families, IPv6 by default). Every figure is drawn inline in its
own cell; `SAVE = True` also writes them as PDF to `analysis/figures/`. The
RTT figures use the echo points (ping-pong) and show the median and the
5–95 % range of all samples of a point (all runs pooled), over the payload
size (`rtt_vs_size_<family>`), over the measurement time
(`rtt_series_<family>`) and as distribution (`rtt_cdf_<family>`); the
notebook prints, per stack, the most echoes lost and RTTs not reported in
one echo point. `virtwip_overhead_<family>` shows the RTT overhead of
virtwip over lwip against the payload size, with a straight-line fit, and
`rtt_and_overhead_vs_size_<family>` both in one column. Sweeps before
`usb-20261201-113557` paced the echo points by a delay after each send
(`pacing` = `delay`, one point per delay); their RTT figures pool all
delays. The
goodput and send rate figures use the one-way points, are drawn over the
interval and show the median over the runs with the range over the runs:
`goodput_<family>` on a linear axis with the ratio virtwip/lwip on the right
axis, `goodput_<family>_log` on a log axis with the ratio in a row below,
and `send_rate_<family>` the send rate each stack achieved
(`pings_sent_per_s`) against the offered rate, 1 / interval. Loading and
plot helpers are in `analysis/modules/` (`data.py`, `plotting.py`,
`design.py`).
Sweeps up to `usb-20261120-174219` (now in `measurements-archive/`) have a
column `delay_us` instead of `pacing` and `pacing_us` (every point paced by a
delay). `analysis/modules/data.py` has a loader for each format; the new one
is active, the old one commented out. `rtt.csv` has no `pacing`/`pacing_us`
(echo points only, always ping-pong; the echo timeout is in `results.csv`);
sweeps before 2026-12-05 still have them, and the loader reads both.
`analysis/tables.py` prints the RTT (median and IQR of `rtt.csv`) and
goodput tables for this README and the status document.
`analysis/metrics.md` describes every column and metric. Older measurements
are kept, untracked, in `measurements-archive/`.

## Memory

`./run_memory.py` builds the application for every stack (`--stacks`, default
`gnrc lwip virtwip`; `--board nrf52840dk`, `--uplink usb`; the Makefile's
default `FAMILY=ipv6`, so all stacks are IPv6 only) into a fresh
`app/bin/<board>-<stack>-<uplink>-memory/`, runs cosy on it (`make
cosy-output`, cosy is fetched on first use) and sums the symbol sizes per
category and section. The categories come from `symbol-mappings.yml` (path
prefixes; `default`, board- and stack-specific levels, see
`./run_memory.py --help`). Results go to `measurements/memory-<date>/`:
`memory.csv`, `unmatched.csv` (symbols without a category, largest first),
`symbols-<stack>.json` (raw cosy output) and `logs/`. Pass make arguments
with `=`: `--make-args=-j8`. cosy maps a package's symbols only if it is built
in RIOT's default `PKGDIRBASE` (`RIOT/build/pkg`); with another `PKGDIRBASE`
they end up as unmatched. `PKG_SOURCE_LOCAL` packages (femto, lwIP) are copied
there only once: delete their copies after changing them.

The notebook `analysis/memory.ipynb` (`MEASUREMENT` selects the run, `None`
the newest `measurements/memory-*`) draws one stacked bar per stack for ROM
(`.text`, `.rodata`) and RAM (`.data`, `.bss`), split into the categories of
`symbol-mappings.yml` (no category of its own for stacks: a thread's stack
counts to its owner, e.g. the main stack to kernel, lwIP's netdev thread to
LwIP); `SAVE = True` writes it to
[`analysis/figures/memory_nrf52840dk.pdf`](analysis/figures/memory_nrf52840dk.pdf).
It also shows the sizes per stack and category as a table. Unmatched symbols
and fill are left out of the bars; the notebook prints their size relative
to the bar total (at most 0.3 %). Its helpers are in
`analysis/modules/memory.py`.

nrf52840dk, USB (`measurements/memory-20261201-101859`, RIOT `78652376e4`,
the trimmed flow stacks, the VM image without unreachable functions and
with only the looked-up names; gnrc with `gnrc_tx_sync`;
virtwip with `VIRTWIP_NUM_FLOWS=2`):

|     | gnrc    | lwip    | virtwip                                                                  |
|-----|---------|---------|--------------------------------------------------------------------------|
| ROM | 45.7 kB | 52.7 kB | 193.3 kB (eBPF binary 148.1 kB)                                          |
| RAM | 21.2 kB | 22.9 kB | 36.1 kB (Glue 15.8 kB, mostly the flow slots; mutable data 9.0 kB)       |

The VM's mutable data (`_vm_mem`, category Virtwip-Memory, "mutable data" in
the figure) is the image's `.data` and
`.bss` with the lwIP heap (`MEM_SIZE` 6144 B, as lwip's `ram_heap`); since
RIOT `1a08d1abc5` it is a static buffer, so cosy counts it (before it was
`malloc`ed and missing from the table). The flow slots are the BPF stacks and
flow states of the flow pool, counted as Virtwip-Glue: `_call_slots` (8.9 kB, 4
slots of 584 B BPF stack: 2 general, 1 for the RX thread, 1 for nested
calls) and `_thread_slots` (2.2 kB, the tcpip thread's 528 B BPF stack). The tcpip thread's native stack (`_thread_stacks`) is
1280 B. lwip has no BPF stack; its tcpip thread's stack
(`TCPIP_THREAD_STACKSIZE`, 1024 B) is taken from its heap (`MEM_SIZE` =
`TCPIP_THREAD_STACKSIZE` + 6144 B), virtwip's heap holds only the 6144 B.

The call slots' BPF stack (`VIRTWIP_CALL_BPF_STACKSIZE`) is the most any flow
used under the benchmark load plus 10 %: 528 B (IPv6; IPv4 432 B), so 584 B
(before 2048 B, 8.8 kB more RAM). The thread slot's BPF stack
(`VIRTWIP_THREAD_BPF_STACKSIZE`, `TCPIP_THREAD_STACKSIZE` in the VM) is sized
the same way: 480 B used, so 528 B (before 9192 B, 8.7 kB more RAM). Built
with `CFLAGS=-DFEMTO_CONTAINER_STACK_USAGE`, the interpreter records the
deepest stack of every flow, and the shell command `vmstack` prints it per
slot (`vmstack reset` clears it). It also shows how many general slots were in
use at once: a thread takes the first free one, and under the benchmark load
only the first two of the package default of 4 were ever used (send and
listen thread), so the application sets `VIRTWIP_NUM_FLOWS=2` (2.2 kB per
slot); a VM call that finds no free slot fails with `-ENOMEM`. Paths the
benchmark does not take may need more; a flow that runs out of stack stops
the VM. The tcpip thread's native stack went from 1536 to 1280 B (668 B used
under load, `ps` in a DEVELHELP build).

Sizes in kB (1000 B).

cosy reports no separate `.rodata` on Cortex-M (it is counted as `.text`), and
`.data` is counted as RAM only although its initial values are in flash as
well (176–224 B).

## Differences to RIOT's stock benchmark

The results are not directly comparable with measurements of upstream
`benchmark_udp` and its C server. The node runs `benchmark_udp` with six
local RIOT changes (none upstream):

| RIOT commit | Change | Effect on the results |
|---|---|---|
| `b14d67d7c3` | IPv4 servers: IPv4 if the server is an IPv4 address, IPv6 otherwise | Makes the IPv4 points possible; IPv6 unchanged |
| `aab01e08c4` | The receiver waits at least 100 ms for an echo (`BENCH_RECV_TIMEOUT_MIN_US`), not 2 × delay | Makes delay 0 possible: stock, the receive thread busy-loops on `-EAGAIN` and starves the sender. At 10 and 20 ms only the receive timeout grows (20/40 → 100 ms); timeouts are not counted |
| `94f6eb8217` | `ztimer` instead of the deprecated `xtimer` | RTT timestamps from `ZTIMER_USEC`; no intended effect |
| `ccedc509a9` | Stop after `BENCH_MAX_ERRORS_IN_A_ROW` (100) send or receive errors in a row | Only for a stack that fails every call; the sweep marks such a point `stopped` |
| `f865335122` | Interval pacing (`BENCH_FLAG_INTERVAL` in the command packet): a send starts every interval; missed starts are skipped, a failed send uses up its start | Only for the one-way points (`pacing` = `interval`) |
| `ac3e9302bc` | Ping-pong instead of the delay after each send (no `BENCH_FLAG_INTERVAL`): the next ping once the echo of the previous one is processed, at most `delay_us` later | The echo points (`pacing` = `ping_pong`): one ping in flight, no delay to choose; stock, the node sleeps for the delay after every send |

The application and the host side differ as well:

- gnrc is built with `gnrc_tx_sync` (`GNRC_TX_SYNC=1`, `app/Makefile`):
  `sock_udp_send()` returns only after the network interface has handed the
  frame to the driver, as lwIP's does. Without it the send returns once the
  packet is queued; back to back the sender then fills GNRC's 6 kB packet
  buffer, gets `-ENOMEM` (thousands of send errors per point at 1024 B) and
  gains from preparing the next packets while one is being sent.
  `GNRC_TX_SYNC=0` builds the stock behaviour.
- `RECORD_CACHE_SIZE=64` (`app/Makefile`, stock 4): the node keeps 64 send
  times to match echoes. With at most about 2 pings in flight this changes
  nothing measurable (see `analysis/metrics.md`).
- The server is `bench_server.py`, not the C server. Same protocol, but the
  goodput is computed between the first and the last ping (C server:
  received bytes / (1 + whole seconds since the configuration)), it records
  every RTT report (`rtt.csv`) and the ping rate, the sweep's points run
  until they have 20 RTT samples, and echoes still in flight at the end of a
  point are waited for.

## Status

nrf52840dk over USB (CDC-ECM), `DEVELHELP=0`, gnrc with `gnrc_tx_sync`,
virtwip with the trimmed stacks (see [Memory](#memory)), full sweep
`measurements/usb-20261121-162059` (RIOT `914e9090e4`, the trimmed stacks;
its `sweep.env` says `f865335122`, the stacks were not committed yet; 3
runs per point; tables from `analysis/tables.py`).

RTT [ms] at a delay of 100 ms (echo series; median and IQR of all samples,
range of the run medians):

| stack | family | 16 B | 1024 B |
|---|---|---|---|
| gnrc | ipv6 | 1.4 (IQR 1.4–1.5), runs 1.4–1.4 | 5.7 (IQR 5.5–5.8), runs 5.6–5.7 |
| lwip | ipv6 | 1.3 (IQR 1.2–1.3), runs 1.3–1.3 | 5.5 (IQR 5.4–5.6), runs 5.5–5.5 |
| lwip | ipv4 | 1.0 (IQR 1.0–1.1), runs 1.0–1.0 | 5.5 (IQR 5.3–5.6), runs 5.4–5.5 |
| virtwip | ipv6 | 4.5 (IQR 4.5–4.6), runs 4.5–4.6 | 12.4 (IQR 12.3–12.5), runs 12.4–12.4 |
| virtwip | ipv4 | 4.0 (IQR 3.9–4.1), runs 4.0–4.0 | 12.0 (IQR 11.9–12.1), runs 12.0–12.1 |

Goodput at interval 0 (one-way series, back to back; median over the runs,
lowest share of the pings sent that reached the server):

| stack | family | 16 B | 1024 B |
|---|---|---|---|
| gnrc | ipv6 | 43.2 kB/s, 2698 pkt/s (≥ 100 % received) | 397.5 kB/s, 388 pkt/s (≥ 100 % received) |
| lwip | ipv6 | 61.1 kB/s, 3819 pkt/s (≥ 100 % received) | 425.2 kB/s, 415 pkt/s (≥ 100 % received) |
| lwip | ipv4 | 127.3 kB/s, 7956 pkt/s (≥ 100 % received) | 428.2 kB/s, 418 pkt/s (≥ 100 % received) |
| virtwip | ipv6 | 8.0 kB/s, 499 pkt/s (≥ 99 % received) | 176.4 kB/s, 172 pkt/s (≥ 99 % received) |
| virtwip | ipv4 | 9.8 kB/s, 610 pkt/s (≥ 99 % received) | 183.8 kB/s, 180 pkt/s (≥ 100 % received) |

- **RTT:** the VM adds about 3.3 ms (16 B) to 6.9 ms (1024 B) per round
  trip over IPv6 (IPv4: 2.9 to 6.6 ms), within 0.11 ms at every delay. The
  median RTT of every stack stays within 0.13 ms from 1 s to 10 ms delay; no
  echo was lost and every RTT was reported.
- **Goodput:** every stack keeps up with the offered rate down to a 10 ms
  interval at every size. virtwip falls behind first: at 1024 B from 5 ms
  (172 pkt/s), at 256 B from 2 ms (352 pkt/s), at 16 B from 1 ms
  (499 pkt/s). Back to back it reaches 13 % of lwip's goodput at 16 B and
  41 % at 1024 B; the CPU, not the link, limits it.
- **gnrc with `gnrc_tx_sync`:** no send errors any more (before: about 4,800
  per point at 1024 B back to back). Waiting for each send costs goodput:
  at 1024 B gnrc sends 388 pkt/s back to back (93 % of lwip; before 466,
  ahead of lwip), at 16 B 71 % of lwip.
- **Trimmed stacks:** virtwip's results are those of the sweep before with
  2048 B flow stacks and a 1536 B tcpip thread stack
  (`usb-20261121-120548`, now in `measurements-archive/`), within the
  run-to-run spread; no flow ran out of stack.
- No crashes, stopped benchmarks, send or receive errors in the 840 points.
  Once lwip (IPv6) stopped its benchmark right after the start after a reset
  (its address was still being checked); the sweep started it again.

Figures: `analysis/plots.ipynb` (`SAVE = True` writes them to
`analysis/figures/`).

native64 and native32: all stacks pass the benchmark without loss (functional
test). Their goodput and RTT are not reported: a native node is a Linux
process with signal-based preemption, so the numbers say little about the
stacks on a microcontroller.
