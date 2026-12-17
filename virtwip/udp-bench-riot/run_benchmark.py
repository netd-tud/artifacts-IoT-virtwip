#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""UDP benchmark sweep over USB (nrf52840dk).

For every stack and address family, build and flash udp-bench-riot
(UPLINK=usb) once, then run the benchmark server with every combination of
pacing and UDP payload size, in two series:

  echo     the server echoes every ping and the node reports the RTTs.
           Pacing "ping_pong": the node sends the next ping once it has
           received and processed the echo of the previous one (at most
           --echo-timeout later, if the echo is lost), so exactly one ping
           is in flight and the RTT holds no queueing. One point per UDP
           payload size. A point lasts --duration seconds, or longer (up to
           --max-duration) until the node has reported --min-rtt-samples
           RTTs.
  one_way  the server only counts the pings: the goodput of the node's send
           path, without the echoes taking CPU time on the node and bandwidth
           on the link. Pacing "interval": the node starts a send every
           --goodput-intervals, the same offered load for every stack; a
           stack that cannot keep up skips the starts it missed (0: back to
           back). A point lasts --duration seconds.

Every firmware is built with only the IP version it runs (FAMILY=ipv6 or
ipv4). After that the sweep measures lwip and virtwip once more built
dual-stack (FAMILY=dual: IPv4 with ARP and IPv6, run over IPv6, family "dual"
in the CSV files): only echo points, --dual-sizes, --dual-runs times. Their
RTT series show what lwIP's IPv4 timers add to the 1 s timer tick.

A new server instance has a new cookie, so the running node takes over the
new pacing and size with the server's first reply; no reflash between the
measurement points. The echo points are measured --echo-runs times, the
one-way points --goodput-runs times; the node is reset before every run but
the first, a run measures the series that still need it.

The node is connected over Ethernet over USB (CDC-ECM) on the board's own
USB port; its console stays on the J-Link UART. The host interface needs to
be configured once, with the node running: sudo ./usb_setup.sh. The node is
built without autostart: after every boot the sweep waits until the host's
address on the new USB interface is usable (past duplicate address
detection) and then starts the benchmark through the shell.

The benchmark server runs in this process (bench_server.py), so its
statistics are read directly.

Output: measurements/usb-<date>/ (or --out) with
  results.csv  one row per measurement point and run (columns: see
               analysis/metrics.md)
  rtt.csv      every RTT the node reported, one row per sample (see
               bench_server.ClientStats for what "every" means); echo points
               only, so without the pacing columns of results.csv
  sweep.env    the settings of the sweep
  logs/        build, flash and node (console) logs of every stack/family

Every option can also be set through the environment variable of the same
name in upper case (e.g. STACKS="lwip virtwip", DURATION=10).
"""

import argparse
import csv
import itertools
import json
import os
import re
import select
import shlex
import signal
import socket
import subprocess
import sys
import termios
import threading
import time
import tty
from dataclasses import asdict, dataclass
from datetime import datetime
from pathlib import Path

from bench_server import HEADER_SIZE, UDP_PAYLOAD_SIZE_MAX, BenchmarkServer, ClientStats

SWEEP_DIR = Path(__file__).resolve().parent
APP_DIR = SWEEP_DIR / "app"  # the RIOT application
RIOT_VENV_BIN = Path.home() / ".riotvenv/bin"  # pyelftools for the virtwip build

UNSUPPORTED = {("gnrc", "ipv4"), ("gnrc", "dual")}  # GNRC is built IPv6 only
DUAL = "dual"  # family of the dual-stack builds (IPv4 and IPv6), run over IPv6


def log(message: str) -> None:
    print(f"[{datetime.now():%H:%M:%S}] {message}", file=sys.stderr, flush=True)


class NodeFailure(Exception):
    """The node could not be built, flashed or brought to a running benchmark.

    `status` goes into results.csv."""

    def __init__(self, status: str, message: str) -> None:
        super().__init__(message)
        self.status = status


# --- settings ---------------------------------------------------------------

@dataclass(frozen=True)
class Settings:
    """Everything the command line (or the environment) sets."""
    stacks: list[str]
    families: list[str]
    echo_timeout: int              # µs the node waits at most for an echo, echo points
    goodput_intervals: list[int]   # µs between two sends, one-way points, 0: back to back
    sizes: list[int]            # UDP payload sizes of the pings in bytes
    duration: int               # minimum seconds per point
    min_rtt_samples: int        # ... longer until the node reported this many RTTs
    max_duration: int           # ... but at most this many seconds
    echo_runs: int              # runs of the echo points
    goodput_runs: int           # runs of the one-way points
    dual_sizes: list[int]       # UDP payload sizes of the dual-stack echo points
    dual_runs: int              # runs of the dual-stack echo points
    boot_timeout: int
    board: str
    tty: str
    console_baudrate: int
    usb_iface: str
    server_port: int
    server_v6: str
    server_v4: str
    develhelp: str
    make_args: list[str]
    riotbase: Path
    out: Path

    def server_address(self, family: str) -> str:
        """The host's address on the USB link that the node sends to (dual:
        over IPv6)."""
        return self.server_v4 if family == "ipv4" else self.server_v6


def _int_list(text: str) -> list[int]:
    """Space separated integers, e.g. "16 64 256"."""
    return [int(number) for number in text.split()]


def parse_settings() -> Settings:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0],
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__.split("\n\n", 1)[1],
    )

    def option(name: str, default: str, help: str | None = None, **kwargs) -> None:
        """--name, default from the environment variable NAME. argparse runs
        string defaults through `type` like command line values."""
        env_name = name.upper().replace("-", "_")
        parser.add_argument(f"--{name}", default=os.environ.get(env_name, default),
                            help=help and f"{help} (default: %(default)s)", **kwargs)

    option("stacks", "gnrc lwip virtwip", "stacks", type=str.split)
    option("families", "ipv6", "address families (ipv6 ipv4), every stack is built "
           "with only the one it runs, gnrc is IPv6 only", type=str.split)
    option("echo-timeout", "100000", "echo (RTT) points: the most the node waits for "
           "the echo of a ping before it sends the next one, in µs (a lost echo)",
           type=int)
    option("goodput-intervals", "1000000 100000 50000 20000 10000 5000 2000 1000 0",
           "intervals between two sends in µs of the one-way (goodput) points, 0: "
           "back to back", type=_int_list)
    option("sizes", "16 64 256 512 1024", f"UDP payload sizes of the pings in bytes, "
           f"{HEADER_SIZE} (the header) to {UDP_PAYLOAD_SIZE_MAX}", type=_int_list)
    option("duration", "30", "minimum seconds per measurement point", type=int)
    option("min-rtt-samples", "20", "a point runs longer than --duration until it has "
           "this many RTT samples", type=int)
    option("max-duration", "60", "... but at most this many seconds", type=int)
    option("echo-runs", "3", "runs of the echo (RTT) points, the node is reset before "
           "every run but the first", type=int)
    option("goodput-runs", "1", "runs of the one-way (goodput) points", type=int)
    option("dual-sizes", "512", "UDP payload sizes of the echo points of lwip and "
           "virtwip built dual-stack (IPv4 and IPv6, run over IPv6), empty: none",
           type=_int_list)
    option("dual-runs", "1", "runs of the dual-stack echo points", type=int)
    option("boot-timeout", "40", "seconds from a reset until the benchmark runs", type=int)
    option("board", "nrf52840dk", "board")
    option("tty", "/dev/ttyACM0", "the node's console (J-Link VCOM)")
    option("console-baudrate", "115200", "baud rate of the node's console", type=int)
    option("usb-iface", "", "host's network interface of the node's USB link, empty: "
           f"the one of the USB device with vendor ID {UsbLink.RIOT_VENDOR_ID}")
    option("server-port", "12346", "UDP port of the benchmark server", type=int)
    option("server-v6", "fe80::1", "host's IPv6 address on the USB link")
    option("server-v4", "192.168.202.1", "host's IPv4 address on the USB link")
    option("develhelp", "0", "DEVELHELP of the build")
    option("make-args", "", 'extra make arguments, e.g. "PKGDIRBASE=/path -j8"',
           type=shlex.split)
    option("riotbase", str(SWEEP_DIR.parent / "RIOT"),
           "RIOT tree to build against; its commit goes into sweep.env", type=Path)
    option("out", "", "output directory, empty: measurements/usb-<date>")

    args = parser.parse_args()
    args.riotbase = args.riotbase.resolve()
    args.out = (Path(args.out) if args.out
                else SWEEP_DIR / "measurements" / f"usb-{datetime.now():%Y%m%d-%H%M%S}")
    return Settings(**vars(args))


# --- host side of the node ---------------------------------------------------

class Firmware:
    """The application built for one stack and address family, and the make
    targets that put it on the board."""

    def __init__(self, settings: Settings, stack: str, family: str) -> None:
        self.name = f"{stack}-{family}"
        self._settings = settings
        self._variables = [
            f"RIOTBASE={settings.riotbase}", f"BOARD={settings.board}",
            f"PORT={settings.tty}", "UPLINK=usb", f"STACK={stack}", f"FAMILY={family}",
            # the sweep starts the benchmark once the host's address is usable
            "BENCH_AUTOSTART=0",
            f"BENCH_SERVER={settings.server_address(family)}",
            f"BENCH_PORT={settings.server_port}", f"DEVELHELP={settings.develhelp}",
            f"BINDIR={APP_DIR}/bin/{settings.board}-{stack}-usb-{family}",
        ]

    def build(self, log_path: Path) -> bool:
        return self._make("all", log_path)

    def flash(self, log_path: Path) -> bool:
        return self._make("flash-only", log_path)

    def reset(self) -> bool:
        return self._make("reset", None)

    def _make(self, target: str, log_path: Path | None) -> bool:
        command = ["make", "-C", str(APP_DIR), *self._variables,
                   *self._settings.make_args, target]
        with open(log_path or os.devnull, "w") as output:
            return subprocess.run(command, stdout=output,
                                  stderr=subprocess.STDOUT).returncode == 0


class Console:
    """The node's console on the J-Link UART. A background thread copies all
    output into a log file; positions in that file mark where to look for
    the node's reaction to something."""

    def __init__(self, tty_path: str, baudrate: int, log_path: Path) -> None:
        self.log_path = log_path
        _refresh_line_speed(tty_path)
        self._fd = os.open(tty_path, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self._fd)
        _set_speed(self._fd, baudrate)
        self._log = open(log_path, "wb")
        self._stopping = threading.Event()
        self._reader = threading.Thread(target=self._copy_to_log, daemon=True)
        self._reader.start()

    def __enter__(self) -> "Console":
        return self

    def __exit__(self, *exc_info) -> None:
        self._stopping.set()
        self._reader.join()
        os.close(self._fd)
        self._log.close()

    def send(self, line: str) -> None:
        os.write(self._fd, f"{line}\n".encode())

    def position(self) -> int:
        """The current end of the output, for output_since() and wait_for()."""
        return self.log_path.stat().st_size

    def output_since(self, position: int) -> str:
        with open(self.log_path, "rb") as log_file:
            log_file.seek(position)
            return log_file.read().decode(errors="replace").replace("\r", "")

    def wait_for(self, text: str, since: int, deadline: float) -> bool:
        """Whether `text` appears in the output after `since` before `deadline`."""
        while time.monotonic() < deadline:
            if text in self.output_since(since):
                return True
            time.sleep(0.2)
        return False

    def _copy_to_log(self) -> None:
        while not self._stopping.is_set():
            # wake up regularly so __exit__ does not wait for node output
            if not select.select([self._fd], [], [], 0.2)[0]:
                continue
            data = os.read(self._fd, 4096)
            if not data:
                return
            self._log.write(data)
            self._log.flush()


def _set_speed(fd: int, baudrate: int) -> None:
    attributes = termios.tcgetattr(fd)
    attributes[4] = attributes[5] = getattr(termios, f"B{baudrate}")  # in and out
    termios.tcsetattr(fd, termios.TCSANOW, attributes)


def _refresh_line_speed(tty_path: str) -> None:
    """Set the serial port to another speed for a moment. The J-Link's virtual
    serial port takes over a speed only when the host changes it: when the
    port was already set to the console's speed, the J-Link stayed at the
    speed of an earlier session and the node's output did not arrive. After
    this the following open always changes the speed."""
    fd = os.open(tty_path, os.O_RDWR | os.O_NOCTTY)
    try:
        _set_speed(fd, 9600)
    finally:
        os.close(fd)


class UsbLink:
    """The host's network interface of the node's USB link (CDC-ECM).

    The interface disappears on every node reset and comes back with the
    same name but a new index. Right after it appears the host's addresses
    are in duplicate address detection; a neighbor query for fe80::1 from a
    node without a confirmed address of its own looks like a second claim
    and Linux disables the address ("dadfailed")."""

    RIOT_VENDOR_ID = "1209"  # RIOT's development USB IDs (pid.codes)

    def __init__(self, iface: str = "") -> None:
        self._iface = iface

    def ifindex(self) -> int | None:
        """Index of the current interface, None while there is none."""
        return self._ip_addr()[0]

    def address_state(self, address: str) -> str:
        """"valid", "tentative" (duplicate address detection running),
        "dadfailed" or "missing" (no interface, or not assigned yet)."""
        for entry in self._ip_addr()[1]:
            if entry.get("local") == address:
                if entry.get("dadfailed"):
                    return "dadfailed"
                if entry.get("tentative"):
                    return "tentative"
                return "valid"
        return "missing"

    def wait_usable(self, address: str, old_ifindex: int | None, deadline: float) -> bool:
        """Wait until `address` is usable on an interface other than
        `old_ifindex` (the one before the reset, which may still exist for a
        moment). False on timeout, or if duplicate address detection failed:
        only a new interface (another reset) gets a new check."""
        while time.monotonic() < deadline:
            ifindex = self.ifindex()
            if ifindex is not None and ifindex != old_ifindex:
                state = self.address_state(address)
                if state == "valid":
                    return True
                if state == "dadfailed":
                    return False
            time.sleep(0.1)
        return False

    def _iface_name(self) -> str | None:
        if self._iface:
            return self._iface
        for device in Path("/sys/class/net").iterdir():
            vendor = device / "device" / ".." / "idVendor"
            if vendor.exists() and vendor.read_text().strip() == self.RIOT_VENDOR_ID:
                # looked up every time: the kernel first names a new interface
                # usb0, and udev renames it (enx<MAC>) a moment later
                return device.name
        return None

    def _ip_addr(self) -> tuple[int | None, list[dict]]:
        """(interface index, addresses) from `ip -json addr`. An address has
        "tentative"/"dadfailed": true only while that holds."""
        iface = self._iface_name()
        if iface is None:
            return None, []
        result = subprocess.run(["ip", "-json", "addr", "show", "dev", iface],
                                capture_output=True, text=True)
        if result.returncode != 0:
            return None, []
        links = json.loads(result.stdout)
        if not links:
            return None, []
        return links[0]["ifindex"], links[0].get("addr_info", [])


class Node:
    """The board with one firmware and its console: (re)starts it until the
    benchmark runs. The console is opened once the firmware is flashed, so
    its log holds only output of this firmware; it is closed on leaving the
    `with` block."""

    BOOT_MARK = "bench: stack="  # printed by the node at boot
    STOPPED_RE = re.compile(r"bench_udp: stopped after", re.I)
    # Right after boot the node may not be able to send yet (its own address
    # still in duplicate address detection, neighbor discovery of the server):
    # the benchmark then stops itself after BENCH_MAX_ERRORS_IN_A_ROW send
    # errors within a fraction of a second, and is started again.
    START_ATTEMPTS = 5

    def __init__(self, settings: Settings, firmware: Firmware, link: UsbLink,
                 family: str, console_log: Path) -> None:
        self._firmware = firmware
        self._link = link
        self._server = settings.server_address(family)
        self._port = settings.server_port
        self._boot_timeout = settings.boot_timeout
        self._tty = settings.tty
        self._console_baudrate = settings.console_baudrate
        self._console_log = console_log
        self._console: Console | None = None

    def __enter__(self) -> "Node":
        return self

    def __exit__(self, *exc_info) -> None:
        if self._console:
            self._console.__exit__(*exc_info)

    def flash_and_start(self, log_path: Path) -> None:
        """Raises NodeFailure if the flash failed or the benchmark does not run.

        The console is not open yet and misses the boot message: the new
        firmware runs once its USB interface is up."""
        old_ifindex = self._link.ifindex()
        if not self._firmware.flash(log_path):
            raise NodeFailure("flash_failed", f"flash failed, see {log_path}")
        deadline = time.monotonic() + self._boot_timeout
        self._wait_link(old_ifindex, deadline)
        self._console = Console(self._tty, self._console_baudrate, self._console_log)
        time.sleep(1)  # give the J-Link a moment to take over the console's speed
        self._start_benchmark(deadline)

    def reset_and_start(self) -> None:
        """Raises NodeFailure if the benchmark does not run again."""
        since = self._console.position()
        old_ifindex = self._link.ifindex()
        if not self._firmware.reset():
            raise NodeFailure("no_boot", "reset failed")
        deadline = time.monotonic() + self._boot_timeout
        if not self._console.wait_for(self.BOOT_MARK, since, deadline):
            raise NodeFailure("no_boot", f"node did not boot, see {self._console_log}")
        self._wait_link(old_ifindex, deadline)
        self._start_benchmark(deadline)

    def output_position(self) -> int:
        """The current end of the console output, for output_since()."""
        return self._console.position()

    def output_since(self, position: int) -> str:
        return self._console.output_since(position)

    def _wait_link(self, old_ifindex: int | None, deadline: float) -> None:
        if not self._link.wait_usable(self._server, old_ifindex, deadline):
            raise NodeFailure("no_boot", f"host address {self._server} not usable on the "
                              f"USB link ({self._link.address_state(self._server)})")

    def _start_benchmark(self, deadline: float) -> None:
        for attempt in range(1, self.START_ATTEMPTS + 1):
            since = self._console.position()
            self._console.send(f"bench_udp start {self._server} {self._port}")
            if self._wait_first_ping(since, deadline):
                return
            log(f"{self._firmware.name}: benchmark stopped right after the start, starting again "
                f"({attempt}/{self.START_ATTEMPTS})")
        raise NodeFailure("no_boot", f"benchmark stopped {self.START_ATTEMPTS} times "
                          f"right after the start, see {self._console_log}")

    def _wait_first_ping(self, since: int, deadline: float) -> bool:
        """True once a ping arrives, False if the benchmark stopped itself.
        Raises NodeFailure at the deadline."""
        while time.monotonic() < deadline:
            if _datagram_arrives(self._port, timeout_s=1.0):
                return True
            if self.STOPPED_RE.search(self._console.output_since(since)):
                return False
        raise NodeFailure("no_boot", f"no ping from the node, see {self._console_log}")


def _datagram_arrives(port: int, timeout_s: float) -> bool:
    """Whether a datagram arrives on `port` within `timeout_s`."""
    with socket.socket(socket.AF_INET6, socket.SOCK_DGRAM) as sock:
        sock.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        sock.bind(("::", port))
        sock.settimeout(timeout_s)
        try:
            sock.recvfrom(64)
        except TimeoutError:
            return False
    return True


# --- one measurement point ---------------------------------------------------

ECHO = "echo"         # the server echoes every ping: RTTs
ONE_WAY = "one_way"   # the server only counts the pings: goodput

PING_PONG = "ping_pong"  # the next send once the echo arrived, at most pacing_us later
INTERVAL = "interval"   # the node starts a send every pacing_us


@dataclass(frozen=True)
class Point:
    """One measurement point: these columns start every row of both CSV files."""
    stack: str
    family: str
    mode: str           # ECHO or ONE_WAY
    pacing: str         # PING_PONG or INTERVAL
    pacing_us: int
    udp_payload_size: int
    run: int

    @property
    def name(self) -> str:
        return (f"{self.stack}-{self.family}-{self.mode}-{self.pacing[0]}{self.pacing_us}"
                f"-s{self.udp_payload_size}-r{self.run}")

    @property
    def echoed(self) -> bool:
        return self.mode == ECHO



@dataclass(frozen=True)
class NodeEvents:
    """What the node printed during a point."""
    crashed: bool       # crashed or restarted
    stopped: bool       # the benchmark stopped itself after too many errors
    send_errors: int
    recv_errors: int

    CRASH_RE = re.compile(r"assert|hard ?fault|panic|mpu|overflow|this is riot", re.I)
    SEND_ERROR_RE = re.compile(r"error sending", re.I)
    RECV_ERROR_RE = re.compile(r"error receiving", re.I)

    @classmethod
    def parse(cls, output: str) -> "NodeEvents":
        return cls(crashed=bool(cls.CRASH_RE.search(output)),
                   stopped=bool(Node.STOPPED_RE.search(output)),
                   send_errors=len(cls.SEND_ERROR_RE.findall(output)),
                   recv_errors=len(cls.RECV_ERROR_RE.findall(output)))


class Benchmark:
    """Runs the benchmark server for one measurement point.

    One-way: the window lasts `duration` seconds.

    Echo: the window lasts `duration` seconds, longer if the node has
    reported fewer than `min_rtt_samples` RTTs by then, but at most
    `max_duration` seconds. After the window the server serves on until the
    node has reported an echo for every ping of the window, or for the
    pacing plus ECHO_GRACE_S: echoes still in flight at the end of the window are
    not lost (see bench_server.py)."""

    # RTTs are at most ~0.2 s, even saturated
    ECHO_GRACE_S = 1.0

    def __init__(self, settings: Settings) -> None:
        self._port = settings.server_port
        self._duration = settings.duration
        self._min_rtt_samples = settings.min_rtt_samples
        self._max_duration = max(settings.max_duration, settings.duration)

    def measure(self, point: Point) -> tuple[ClientStats | None, float]:
        """The server's view of the node (None: no ping arrived) and the
        length of the window in seconds."""
        with BenchmarkServer(self._port, point.pacing_us, point.udp_payload_size,
                             one_way=not point.echoed,
                             interval=point.pacing == INTERVAL) as server:
            started = time.monotonic()
            if not point.echoed:
                server.serve(self._duration)
                return server.busiest_client(), time.monotonic() - started

            def enough_samples(server: BenchmarkServer) -> bool:
                client = server.busiest_client()
                return (time.monotonic() - started >= self._duration and client is not None
                        and len(client.rtt_samples) >= self._min_rtt_samples)

            def all_echoes_in(server: BenchmarkServer) -> bool:
                client = server.busiest_client()
                return client is None or client.echoes_received >= client.pings_received

            server.serve(self._max_duration, done=enough_samples)
            window_s = time.monotonic() - started
            server.end_window()
            server.serve(point.pacing_us / 1e6 + self.ECHO_GRACE_S, done=all_echoes_in)
            return server.busiest_client(), window_s


@dataclass(frozen=True)
class PointResult:
    point: Point
    client: ClientStats | None
    window_s: float
    events: NodeEvents

    @property
    def status(self) -> str:
        if self.client is None:
            return "no_data"
        if not self.client.got_config:
            return "no_config"
        return "ok"

    @property
    def node_needs_reset(self) -> bool:
        """The node stopped answering, restarted or stopped the benchmark."""
        return self.status != "ok" or self.events.crashed or self.events.stopped

    def row(self) -> dict:
        """The row for results.csv."""
        row = {**asdict(self.point), "duration_s": f"{self.window_s:.1f}",
               "status": self.status, "crashed": int(self.events.crashed),
               "stopped": int(self.events.stopped),
               "ping_send_errors": self.events.send_errors,
               "echo_recv_errors": self.events.recv_errors}
        if self.status == "ok":
            client = self.client
            row.update({
                "pings_sent": client.pings_sent, "pings_received": client.pings_received,
                "goodput_Bps": client.goodput_Bps(),
                "pings_sent_per_s": f"{client.pings_sent_per_s():.2f}",
            })
            if self.point.echoed:
                row.update({
                    "echoes_received": client.echoes_received,
                    "rtts_reported": len(client.rtt_samples),
                    "rtts_not_reported": client.rtts_not_reported,
                })
        return row

    def rtt_rows(self) -> list[dict]:
        """The rows for rtt.csv: echo points only, so without the pacing (always
        ping-pong, at most the echo timeout; it is in results.csv)."""
        if self.status != "ok" or not self.point.echoed:
            return []
        point = {key: value for key, value in asdict(self.point).items()
                 if key in ResultFiles.RTT_FIELDS}
        return [{**point,
                 "time_since_config_s": f"{sample.time_since_config_s:.6f}",
                 "carrier_seq_no": sample.carrier_seq_no, "rtt_us": sample.rtt_us}
                for sample in self.client.rtt_samples]


# --- output files -------------------------------------------------------------

class ResultFiles:
    """results.csv (one row per measurement point and run) and rtt.csv (one
    row per RTT sample)."""

    RESULT_FIELDS = [
        "stack", "family", "mode", "pacing", "pacing_us", "udp_payload_size", "run",
        "duration_s",
        "pings_sent", "pings_received", "echoes_received", "goodput_Bps",
        "pings_sent_per_s", "rtts_reported", "rtts_not_reported", "ping_send_errors",
        "echo_recv_errors", "status", "crashed", "stopped",
    ]
    RTT_FIELDS = ["stack", "family", "mode", "udp_payload_size", "run",
                  "time_since_config_s", "carrier_seq_no", "rtt_us"]

    def __init__(self, out_dir: Path) -> None:
        self.results_path = out_dir / "results.csv"
        self._results_file = open(self.results_path, "w", newline="")
        self._rtt_file = open(out_dir / "rtt.csv", "w", newline="")
        self._results = csv.DictWriter(self._results_file, fieldnames=self.RESULT_FIELDS)
        self._rtt = csv.DictWriter(self._rtt_file, fieldnames=self.RTT_FIELDS)
        self._results.writeheader()
        self._rtt.writeheader()

    def __enter__(self) -> "ResultFiles":
        return self

    def __exit__(self, *exc_info) -> None:
        self._results_file.close()
        self._rtt_file.close()

    def write(self, result: PointResult) -> None:
        self._write(result.row(), result.rtt_rows())

    def write_failure(self, stack: str, family: str, status: str) -> None:
        """A stack/family without measurement points (build, flash or boot failed)."""
        self._write({"stack": stack, "family": family, "status": status}, [])

    def _write(self, row: dict, rtt_rows: list[dict]) -> None:
        self._rtt.writerows(rtt_rows)
        self._results.writerow(row)
        self._rtt_file.flush()
        self._results_file.flush()


def write_settings(settings: Settings) -> None:
    """sweep.env: the settings of this sweep, for the record."""
    riot_commit = subprocess.run(
        ["git", "-C", str(settings.riotbase), "rev-parse", "--short", "HEAD"],
        capture_output=True, text=True).stdout.strip()
    values = {
        "BOARD": settings.board, "STACKS": " ".join(settings.stacks),
        "FAMILIES": " ".join(settings.families),
        "ECHO_TIMEOUT": str(settings.echo_timeout),
        "GOODPUT_INTERVALS": " ".join(map(str, settings.goodput_intervals)),
        "SIZES": " ".join(map(str, settings.sizes)), "DURATION": settings.duration,
        "MIN_RTT_SAMPLES": settings.min_rtt_samples, "MAX_DURATION": settings.max_duration,
        "ECHO_RUNS": settings.echo_runs,
        "GOODPUT_RUNS": settings.goodput_runs,
        "DUAL_SIZES": " ".join(map(str, settings.dual_sizes)), "DUAL_RUNS": settings.dual_runs,
        "UPLINK": "usb", "DEVELHELP": settings.develhelp,
        "RIOT": riot_commit, "MAKE_ARGS": " ".join(settings.make_args),
    }
    (settings.out / "sweep.env").write_text(
        "".join(f'{key}="{value}"\n' for key, value in values.items()))


def print_table(csv_path: Path) -> None:
    """The CSV file as a table with aligned columns."""
    with open(csv_path, newline="") as csv_file:
        rows = list(csv.reader(csv_file))
    column_widths = [max(len(row[column]) if column < len(row) else 0 for row in rows)
                     for column in range(len(rows[0]))]
    for row in rows:
        print("  ".join(cell.ljust(width)
                        for cell, width in zip(row, column_widths)).rstrip())


# --- the sweep ------------------------------------------------------------------

class Sweep:
    """Every stack/family: build, flash, then every run of every point; then
    the dual-stack echo points."""

    # printed per point
    LOG_FIELDS = ["duration_s", "pings_sent", "pings_received", "echoes_received",
                  "goodput_Bps", "rtts_reported", "rtts_not_reported", "ping_send_errors",
                  "echo_recv_errors", "status", "crashed", "stopped"]

    def __init__(self, settings: Settings, results: ResultFiles) -> None:
        self._settings = settings
        self._results = results
        self._benchmark = Benchmark(settings)
        self._link = UsbLink(settings.usb_iface)

    def run(self) -> None:
        settings = self._settings
        sweep = ((ECHO, PING_PONG, [settings.echo_timeout], settings.echo_runs),
                 (ONE_WAY, INTERVAL, settings.goodput_intervals, settings.goodput_runs))
        for stack, family in itertools.product(settings.stacks, settings.families):
            self._run_firmware(stack, family, sweep, settings.sizes)
        if settings.dual_sizes and settings.dual_runs > 0:
            dual = ((ECHO, PING_PONG, [settings.echo_timeout], settings.dual_runs),)
            for stack in settings.stacks:
                self._run_firmware(stack, DUAL, dual, settings.dual_sizes)

    def _run_firmware(self, stack: str, family: str, series: tuple, sizes: list[int]) -> None:
        if (stack, family) in UNSUPPORTED:
            return
        try:
            self._sweep_firmware(stack, family, series, sizes)
        except NodeFailure as failure:
            log(f"{stack}-{family}: {failure}")
            self._results.write_failure(stack, family, failure.status)

    def _log_path(self, kind: str, firmware: Firmware) -> Path:
        """logs/<kind>-<stack>-<family>.log (kind: build, flash, node)."""
        return self._settings.out / "logs" / f"{kind}-{firmware.name}.log"

    def _sweep_firmware(self, stack: str, family: str, series: tuple,
                        sizes: list[int]) -> None:
        """series: (mode, pacing, pacing values, runs) per series, every
        pacing value with every size."""
        settings = self._settings
        firmware = Firmware(settings, stack, family)

        log(f"{firmware.name}: build")
        if not firmware.build(self._log_path("build", firmware)):
            raise NodeFailure("build_failed",
                              f"build failed, see {self._log_path('build', firmware)}")

        with Node(settings, firmware, self._link, family,
                  self._log_path("node", firmware)) as node:
            log(f"{firmware.name}: flash")
            node.flash_and_start(self._log_path("flash", firmware))

            for run in range(max(runs for *_, runs in series)):
                if run > 0:
                    log(f"{firmware.name}: reset for run {run}")
                    node.reset_and_start()  # every run starts from a fresh node
                for mode, pacing, values, runs in series:
                    if run >= runs:
                        continue
                    for pacing_us, size in itertools.product(values, sizes):
                        self._measure(Point(stack, family, mode, pacing, pacing_us, size, run),
                                      node)

    def _measure(self, point: Point, node: Node) -> None:
        since = node.output_position()
        client, window_s = self._benchmark.measure(point)
        events = NodeEvents.parse(node.output_since(since))
        result = PointResult(point, client, window_s, events)
        self._results.write(result)

        row = result.row()
        log(f"{point.name}: " + ",".join(f"{field}={row.get(field, '')}"
                                         for field in self.LOG_FIELDS))
        if result.node_needs_reset:
            # the following points start from a clean state
            log(f"{point.name}: resetting the node")
            try:
                node.reset_and_start()
            except NodeFailure as failure:
                log(f"{point.name}: node did not restart: {failure}")


# --- main ---------------------------------------------------------------------------

def check_setup(settings: Settings) -> None:
    if not Path(settings.tty).exists():
        sys.exit(f"serial port {settings.tty} missing (--tty)")
    for size in settings.sizes + settings.dual_sizes:
        if not HEADER_SIZE <= size <= UDP_PAYLOAD_SIZE_MAX:
            sys.exit(f"UDP payload size {size} not in {HEADER_SIZE}..{UDP_PAYLOAD_SIZE_MAX}")


def _raise_keyboard_interrupt(signum, frame):
    """SIGTERM -> KeyboardInterrupt, so the console is closed then as well."""
    raise KeyboardInterrupt


def main() -> None:
    settings = parse_settings()
    check_setup(settings)
    if RIOT_VENV_BIN.is_dir():
        os.environ["PATH"] = f"{RIOT_VENV_BIN}:{os.environ['PATH']}"

    (settings.out / "logs").mkdir(parents=True, exist_ok=True)
    write_settings(settings)
    log(f"results: {settings.out}")

    signal.signal(signal.SIGTERM, _raise_keyboard_interrupt)
    try:
        with ResultFiles(settings.out) as results:
            Sweep(settings, results).run()
    except KeyboardInterrupt:
        log("interrupted")
        sys.exit(130)

    log(f"done: {results.results_path}")
    print_table(results.results_path)


if __name__ == "__main__":
    main()
