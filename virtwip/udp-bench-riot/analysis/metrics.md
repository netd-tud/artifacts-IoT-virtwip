# Measurement data and metrics

## How the data is collected

The node's `benchmark_udp` and the server differ from RIOT's stock benchmark; see "Differences to RIOT's stock benchmark" in `../README.md`.

- **Node (client).** The node runs RIOT's `sys/test_utils/benchmark_udp`.
  - A send thread sends sequence-numbered pings to the server: a 16-byte header and padding up to the configured UDP payload size.
  - The pings are sent in one of two ways, set by the server per point (column `pacing`):
    - **`ping_pong`:** no pacing. The node sends the next ping once it has received and processed the echo of the previous one, so exactly one ping is in flight and the RTT holds no queueing behind the node's own pings. If the echo does not come, the node sends the next ping after the echo timeout (`pacing_us`); that ping is lost to the benchmark.
    - **`interval`:** the node starts a send every configured interval, the same offered load for every stack. A send that ends after the next start skips the starts it missed instead of catching up in a burst; 0: back to back. Flag `BENCH_FLAG_INTERVAL` in the command packet.
  - A listen thread receives the echoes and measures their round-trip time (RTT).
  - Each ping carries the node's counters: `seq_no`, `replies` (the echoes it received), and `rtt_last`, the RTT of the latest echo.
- **Server.** `bench_server.py` runs on the host.
  - A node it does not know yet gets a command packet with the pacing (ping-pong with its echo timeout, or the interval), the padding (UDP payload size − 16) and the server's cookie.
  - The node then resets its counters.
  - From then on, the server counts every ping until the measurement window ends, and echoes it in echo mode.
- **Sweep.** `run_benchmark.py` builds and flashes each stack once per address family (`FAMILY` of `app/Makefile`: the firmware has only that IP version); the node is connected over USB (CDC-ECM).
  - It starts a new server instance for every combination of pacing and UDP payload size, in two series (column `mode`):
    - **`echo`** (for the RTT): the server echoes every ping. Pacing `ping_pong`, echo timeout `--echo-timeout` (100 ms): one point per UDP payload size.
    - **`one_way`** (for the goodput): the server only counts the pings. Pacing `interval`, at `--goodput-intervals` (default 1 s down to 1 ms, and 0: back to back). The same interval is the same offered load for every stack; a stack that cannot keep up sends as fast as it can. Without echoes the node spends no CPU time on receiving and the link carries one direction only, so the goodput is that of the send path.
  - The new cookie reconfigures the running node.
  - **The measurement window** lasts `--duration` seconds per point. Echo points run longer until the node has reported `--min-rtt-samples` RTTs, up to `--max-duration` seconds. Only the pings up to the last one received in the window count.
  - **After the window** (echo points only) the server neither counts nor echoes new pings, but reads the node's echo count and RTT reports from them. It does so until the node has reported an echo for every ping of the window, at most for the echo timeout + 1 s. Echoes still in flight at the end of the window are therefore counted, not lost.
  - The echo points are measured `--echo-runs` times (3), the one-way points `--goodput-runs` times (1); the node is reset before every run but the first.
  - **Dual-stack points.** After that, lwip and virtwip are built once more with IPv4 and IPv6 (`FAMILY=dual`, family `dual`, run over IPv6) and only their echo points are measured, at `--dual-sizes` (512 B), `--dual-runs` times (1). Against the IPv6-only build they show what the IPv4 part of lwIP (its timers among it) costs.
  - The sweep writes one row per point and run to `results.csv`, and every RTT report to `rtt.csv`.
  - It also scans the node's console output for errors.
- **Figures.** The notebook `plots.ipynb` reads both CSVs and derives the metrics in the figures (loading in `modules/data.py`); `tables.py` prints tables.
  - When loading, `modules/data.py` adds `interval_us`/`interval_ms` for the one-way points (null for the echo points, whose `pacing_us` is only the echo timeout).
  - Older formats: sweeps up to `usb-20261120-174219` (in `measurements-archive/`) have a single column `delay_us` instead of `pacing` and `pacing_us`; `modules/data.py` holds a loader for each format, the new one active, the old one commented out. Sweeps before `usb-20261201-113557` paced the echo points by a delay after each send (pacing `delay`, one point per delay). Sweeps before the change of 2026-12-05 also have `pacing` and `pacing_us` in `rtt.csv`; the loader reads both.

Times on the node come from `ZTIMER_USEC`. Times on the server come from `time.monotonic()`. Sizes are in bytes.

## Collected metrics

Where a value comes from:
- **node:** measured on the node and reported in its pings.
- **server:** measured or counted by the server.
- **sweep:** set or counted by the sweep script.

### `results.csv`, one row per measurement point and run

| Column | Where | Meaning and how it is obtained |
|---|---|---|
| `stack`, `family` | sweep | Stack (`gnrc`, `lwip`, `virtwip`) and address family of the build: `ipv6` or `ipv4` (the firmware has only that IP version), `dual` (lwip and virtwip with IPv4 and IPv6, run over IPv6). |
| `mode` | sweep | `echo`: the server echoed every ping (RTT points); `one_way`: it only counted them (goodput points). |
| `pacing` | sweep | `ping_pong` (echo points): no pacing, the next ping once the echo of the previous one is processed, or after `pacing_us` if it is lost. `interval` (one-way points): the node starts a send every `pacing_us`, or back to back if it cannot keep up. |
| `pacing_us` | sweep | `ping_pong`: the echo timeout in µs. `interval`: the interval in µs (0: back to back). |
| `run` | sweep | Number of the run, from 0. |
| `udp_payload_size` | sweep | Configured UDP payload size of the pings: the 16-byte benchmark header and padding, so at least 16. Without UDP and IP headers. |
| `duration_s` | sweep | Length of the measurement window. It includes the configuration exchange at the start and the node's wait from the previous point (its interval or echo timeout) before its first ping. |
| `pings_sent` | node | Pings the node sent in the window: the `seq_no` of the last ping the server received in the window, + 1. `seq_no` counts only sends that returned without error (failed ones: `ping_send_errors`). |
| `pings_received` | server | Pings of the window the server received. `pings_sent − pings_received` were lost node → server. |
| `echoes_received` | node | Echo points only. Echoes of the window's pings the node received: its `replies` counter, read until every echo is accounted for or the grace time after the window is over. `pings_received − echoes_received` were lost server → node, or the node could not receive them (`echo_recv_errors`). |
| `goodput_Bps` | server | Received UDP payload bytes per second between the first and the last ping: `(pings_received − 1) * udp_payload_size / (t_last − t_first)`, where `t_first` and `t_last` are the server's receive times. N pings span N − 1 gaps, so the first ping's bytes are not counted. Without UDP and IP headers, one direction (node → server). 0 with fewer than two pings. |
| `pings_sent_per_s` | server | Pings the node sent per second between the first and the last ping received: `(seq_no_last − seq_no_first) / (t_last − t_first)`; lost pings count as sent. Not `pings_sent / duration_s`, which is too low because of the configuration exchange and the wait from the previous point. With pacing `interval`, below `1 / interval` means the stack could not keep up; with `ping_pong` it is 1 / (RTT + the node's processing between echo and next send). |
| `rtts_reported` | server | Echo points only. Number of rows of this point in `rtt.csv`. |
| `rtts_not_reported` | server | Echo points only. Echoes the node received whose RTT it never reported. A ping carries only the latest RTT: if `replies` went up by k > 1 since the previous ping, k − 1 RTTs are not reported. This is the sum of all k − 1. With ping-pong every ping carries the RTT of the previous ping's echo, so it is normally 0. |
| `ping_send_errors` | sweep (node output) | Number of `Error sending message` lines the node printed during the point. These pings are not in `pings_sent`. With `ping_pong` the node tries again right away; with `interval` a failed send uses up its start. |
| `echo_recv_errors` | sweep (node output) | Number of `Error receiving message` lines the node printed during the point (e.g. `-ENOBUFS`; receive timeouts are not errors). |
| `status` | sweep | `ok`; `no_data`: no ping arrived; `no_config`: pings arrived, but none with the server's cookie (the node never took the configuration); `build_failed`, `flash_failed`, `no_boot`: the stack's whole run failed (one row). The node is reset after every status but `ok`. |
| `crashed` | sweep (node output) | 1 if the node printed an assert, hard fault, panic or reboot message during the point. The node is reset afterwards. |
| `stopped` | sweep (node output) | 1 if the benchmark stopped itself after `BENCH_MAX_ERRORS_IN_A_ROW` send or receive errors in a row. The node is reset afterwards. |

### `rtt.csv`, one row per RTT report

Echo points only, so always pacing `ping_pong` (its echo timeout is in `results.csv`).

| Column | Where | Meaning and how it is obtained |
|---|---|---|
| `stack`, `family`, `mode`, `udp_payload_size`, `run` | sweep | The measurement point and run (`mode` always `echo`). Sweeps before 2026-12-05 also have `pacing` and `pacing_us`. |
| `time_since_config_s` | server | When the server received the report, in seconds since it configured the node. |
| `carrier_seq_no` | node | Sequence number of the ping that carried the report, not of the ping whose echo the RTT belongs to (with ping-pong: the next one). |
| `rtt_us` | node | See "How the node measures the RTT" below. |

**How the node measures the RTT:**
- **Send time.** The send thread stores the send time of each `seq_no` in a cache of `RECORD_CACHE_SIZE` entries (64, set in `app/Makefile`; `benchmark_udp`'s default is 4). It takes the time just before `sock_udp_send()`, so the node's own send processing is included.
- **Receive time.** When an echo arrives, the listen thread computes *now − send time*, if that `seq_no` is still in the cache. Otherwise it keeps the previous value. With ping-pong only one ping is in flight, so the cache never runs out.
- **Reported value.** The next ping carries the result as `rtt_last`.
- **What becomes a sample.** The server records a sample when `replies` increased since the previous ping and `rtt_last` ≠ 0, also from pings after the window. After a lost echo `replies` does not increase, so the lost ping adds no sample.

### `sweep.env`

These are the sweep's settings: `BOARD`, `STACKS`, `FAMILIES`, `ECHO_TIMEOUT`, `GOODPUT_INTERVALS`, `SIZES`, `DURATION`, `MIN_RTT_SAMPLES`, `MAX_DURATION`, `ECHO_RUNS`, `GOODPUT_RUNS`, `DUAL_SIZES`, `DUAL_RUNS`, `UPLINK`, `DEVELHELP`, the `RIOT` commit and `MAKE_ARGS` (e.g. `GNRC_TX_SYNC=0`).

## Derived metrics (`plots.ipynb`, `tables.py`)

The RTT figures use the echo points (over the UDP payload size or the time), the goodput and send rate figures and the goodput table the one-way points (over the offered rate, 1 / interval; back to back drawn to the right of the highest rate). The figures show the families in `FAMILIES` of `plots.ipynb` (IPv6 only for now), so the `dual` points are in none of them. RTT figures over the size pool the samples of all runs of a point: the line is their median, the band the 5–95 % percentile interval. Every other figure with several runs per point shows the median over the runs of the per-run value and the range over the runs as the band. `rtt_series_*` shows the first run only; `rtt_cdf_*` pools all runs.

| Metric | Figure | How it is calculated |
|---|---|---|
| Median RTT and 5–95 % interval | `rtt_vs_size_*`, `rtt_and_overhead_vs_size_*` (top) | Median and 5–95 % percentile interval of all `rtt.csv` samples of a point, all runs pooled. |
| RTT table | `tables.py` | Median and IQR of all samples of a point (all runs together), and the range of the run medians. |
| RTT over time | `rtt_series_*` | Every sample of the first run over `time_since_config_s`, at one UDP payload size (`SERIES_SIZE`). Shows the slow pings of lwIP's 1 s timer tick. |
| RTT standard deviation | printed below `rtt_series_*` | Standard deviation of the samples of the first run, per stack and UDP payload size of `SIZE_PANELS`. |
| RTT distribution | `rtt_cdf_*` | Empirical CDF of the samples per point, one panel per UDP payload size. |
| Echoes lost, RTTs not reported | printed by `plots.ipynb` | Per stack and family, the most in one echo point: `pings_received − echoes_received` and `rtts_not_reported`, each also in % of the point's pings received or echoes received. |
| RTT overhead | `virtwip_overhead_*`, `rtt_and_overhead_vs_size_*` (bottom) | Median RTT of virtwip − median RTT of lwip per UDP payload size (per point: the median over the runs of each run's median), over the size. Dashed: straight-line fit, `fixed + per_byte × size`; the legend gives both values. |
| Goodput | `goodput_*`, `goodput_*_log`, `goodput_*_log_1col`, `goodput_*_lin` | `goodput_Bps / 1000`, in kB/s, over the offered rate. Dashed: the theoretical goodput, offered rate × payload. `_log`: log axis with an inset on the saturation; `_log_1col`: all sizes in one panel; `_lin`: linear axis. |
| Relative goodput | right axis of `goodput_*`, row below the others; table printed below each | `100 * goodput(virtwip) / goodput(lwip)` per offered rate, from the medians over the runs. |
| Ping rate | `send_rate_*`, `tables.py` | `pings_sent_per_s`. The dashed line is `1 / interval`, the offered rate; a stack below it could not keep up. |
| Pings received | `tables.py` | `100 * pings_received / pings_sent` of the one-way points, the lowest over the runs. |
