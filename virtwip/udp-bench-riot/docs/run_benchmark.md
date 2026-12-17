# run_benchmark.py

Classes and their public methods. `Sweep` drives the loops; `Node` brings
the board to a running benchmark; `Benchmark` measures one point;
`ResultFiles` writes the CSV rows.

```mermaid
classDiagram
  direction LR
  class Settings {
    <<dataclass>>
    stacks, families, rtt_delays, goodput_intervals, sizes
    duration, min_rtt_samples, max_duration, runs
    tty, usb_iface, server_port, ...
    server_address(family) str
  }
  class Sweep {
    run()
  }
  class Firmware {
    name
    build(log_path) bool
    flash(log_path) bool
    reset() bool
  }
  class Console {
    send(line)
    position() int
    output_since(position) str
    wait_for(text, since, deadline) bool
  }
  class UsbLink {
    ifindex() int
    address_state(address) str
    wait_usable(address, old_ifindex, deadline) bool
  }
  class Node {
    <<context manager>>
    flash_and_start(log_path)
    reset_and_start()
    output_position() int
    output_since(position) str
  }
  class Benchmark {
    measure(point) (ClientStats, window_s)
  }
  class BenchmarkServer {
    <<bench_server.py>>
  }
  class Point {
    <<dataclass>>
    stack, family, mode, pacing, pacing_us, udp_payload_size, run
    echoed
  }
  class NodeEvents {
    <<dataclass>>
    crashed, stopped, send_errors, recv_errors
    parse(output)$ NodeEvents
  }
  class PointResult {
    <<dataclass>>
    status
    node_needs_reset
    row() dict
    rtt_rows() list
  }
  class ResultFiles {
    write(result)
    write_failure(stack, family, status)
  }
  class NodeFailure {
    <<exception>>
    status
  }

  Sweep --> Settings
  Sweep *-- Benchmark
  Sweep *-- UsbLink
  Sweep --> ResultFiles
  Sweep ..> Firmware : creates per stack/family
  Sweep ..> Node : creates per stack/family
  Node o-- Firmware
  Node *-- Console : opened after the flash
  Node o-- UsbLink
  Node ..> NodeFailure : raises
  Benchmark ..> BenchmarkServer : one per point, echo or one-way, delay or interval
  Benchmark ..> Point
  PointResult *-- Point
  PointResult *-- NodeEvents
  ResultFiles ..> PointResult : writes
```
