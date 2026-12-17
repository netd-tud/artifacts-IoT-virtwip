#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anonymous Author(s)
# SPDX-License-Identifier: LGPL-2.1-only
"""Server for RIOT's UDP benchmark (Python port of RIOT's dist/tools/benchmark_udp).

The node (sys/test_utils/benchmark_udp) sends sequence-numbered pings. The
server answers a ping with an unknown cookie (a new node, or a node still
configured by an earlier server instance) with a command packet that carries
the delay (or interval), the padding and this server's cookie. Every other ping is
echoed back so the node can measure the round-trip time, which it reports in
its next pings together with the number of echoes it received.

Protocol (little endian, see sys/include/test_utils/benchmark_udp.h):
    ping:    flags (cookie), seq_no, replies, rtt_last (all uint32; the
             16-byte header), padding (payload_len bytes)
    command: flags (cookie | BENCH_FLAG_CMD_PKT [| BENCH_FLAG_INTERVAL]),
             delay_us (uint32), payload_len (uint16), 2 bytes padding

Pacing: by default (ping-pong) the node sends the next ping once it has
received and processed the echo of the previous one, so at most one ping is
in flight; delay_us is the most it waits for an echo (a lost echo, or this
server in one-way mode), 0 does not wait. With interval=True
(BENCH_FLAG_INTERVAL) delay_us is the interval between the starts of two
sends; a node whose send takes longer skips the starts it missed, so it sends
back to back at most and never in bursts.

The server is configured with the UDP payload size of the pings (header +
padding, at least HEADER_SIZE) and sends the node the padding that gives it.

Measurement window (end_window()): the pings up to the last one received
before the window ends count; later pings are neither counted nor echoed, but
the echo count and the RTTs they report still are. Serving on for a while
after the window (the sweep: until every echo is accounted for) lets the
echoes still in flight at its end arrive, so echoes_received counts all
echoes of the window's pings that reached the node.

Differences to the C server: the goodput is computed from the arrival times
of the first and last ping (the C server divides the received bytes by 1 +
whole seconds since the configuration), every RTT report is kept, and the
statistics are printed once per second.
"""

import argparse
import os
import socket
import struct
import time
from dataclasses import dataclass, field

PING = struct.Struct("<IIII")        # flags, seq_no, replies, rtt_last
COMMAND = struct.Struct("<IIH2x")    # flags, delay_us, payload_len, padding
FLAG_COMMAND_PACKET = 1 << 0
FLAG_INTERVAL = 1 << 1
COOKIE_MASK = 0xFFFFFF00
HEADER_SIZE = PING.size
UDP_PAYLOAD_SIZE_MAX = HEADER_SIZE + 1024  # BENCH_PAYLOAD_SIZE_MAX on the node


@dataclass
class RttSample:
    """One RTT measured by the node, reported in its next ping."""
    time_since_config_s: float  # when the server received the report
    carrier_seq_no: int         # of the ping that carried the report
    rtt_us: int


@dataclass
class ClientStats:
    """What the server knows about one node."""
    address: str
    configured_at: float = 0.0  # time.monotonic() when the node got the command
    got_config: bool = False    # a ping with this server's cookie arrived
    pings_sent: int = 0         # in the window: the last seq_no received + 1
    pings_received: int = 0     # in the window
    echoes_received: int = 0    # the node's count of echoes (of the window's pings)
    udp_payload_size: int = 0   # of the last ping received
    first_seq_no: int = 0       # of the first counted ping
    first_ping_at: float = 0.0  # time.monotonic() of the first counted ping
    last_ping_at: float = 0.0   # ... and of the last one
    window_end_seq_no: int | None = None  # set by BenchmarkServer.end_window()
    # Every RTT the node reported. A ping carries only the RTT of the latest
    # echo, so a report is new when the node's echo count went up; if it went
    # up by more than one, the RTTs of the echoes in between are not reported.
    rtt_samples: list[RttSample] = field(default_factory=list)
    rtts_not_reported: int = 0
    echo_send_errors: int = 0   # echoes the host could not send at once (full queue)

    def goodput_Bps(self) -> int:
        """Received UDP payload bytes per second between the first and the
        last ping.

        N pings span N - 1 gaps, so the first ping's bytes are not counted.
        Unlike a fixed time window this does not depend on where the node's
        send times fall relative to the window: at long intervals only a few
        pings arrive, and one more or less in a window changes the result by
        several percent. 0 with fewer than two pings."""
        elapsed = self.last_ping_at - self.first_ping_at
        if self.pings_received < 2 or elapsed <= 0:
            return 0
        return int((self.pings_received - 1) * self.udp_payload_size / elapsed)

    def pings_sent_per_s(self) -> float:
        """Pings the node sent per second between the first and the last ping
        received, from their sequence numbers (lost pings count as sent). Not
        from the time since the configuration: the node sends its first ping
        only when the previous configuration's interval or echo wait is over.
        0 with
        fewer than two pings."""
        elapsed = self.last_ping_at - self.first_ping_at
        if self.pings_received < 2 or elapsed <= 0:
            return 0.0
        return (self.pings_sent - 1 - self.first_seq_no) / elapsed


class BenchmarkServer:
    """One server instance: a socket and a fresh cookie."""

    def __init__(self, port: int, delay_us: int, udp_payload_size: int,
                 address: str = "::", one_way: bool = False,
                 interval: bool = False) -> None:
        if not HEADER_SIZE <= udp_payload_size <= UDP_PAYLOAD_SIZE_MAX:
            raise ValueError(f"UDP payload size {udp_payload_size} not in "
                             f"{HEADER_SIZE}..{UDP_PAYLOAD_SIZE_MAX}")
        self.delay_us = delay_us
        self.padding = udp_payload_size - HEADER_SIZE
        self.one_way = one_way
        self.interval = interval
        self.cookie = int.from_bytes(os.urandom(4), "little") & COOKIE_MASK
        self.clients: dict[str, ClientStats] = {}
        self.sock = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
        # dual stack: IPv4 nodes show up as ::ffff:a.b.c.d
        self.sock.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        self.sock.bind((address, port))

    def __enter__(self) -> "BenchmarkServer":
        return self

    def __exit__(self, *exc_info) -> None:
        self.sock.close()

    def handle(self, packet: bytes, source: tuple) -> None:
        """Process one ping of a node and answer it."""
        if len(packet) < PING.size:
            return
        flags, seq_no, replies, rtt_last = PING.unpack_from(packet)
        host = source[0].split("%")[0]  # without the interface of link-local addresses
        client = self.clients.get(host)
        if client is None:
            client = self.clients[host] = ClientStats(host)
            print(f"adding [{host}]:{source[1]}", flush=True)
        now = time.monotonic()

        if (flags & COOKIE_MASK) != self.cookie:
            # (re)configure the node; counting starts with its next ping (the
            # node resets seq_no and replies when it takes the command)
            client = self.clients[host] = ClientStats(host, configured_at=now)
            flags = FLAG_COMMAND_PACKET | self.cookie
            if self.interval:
                flags |= FLAG_INTERVAL
            self._send(COMMAND.pack(flags, self.delay_us, self.padding), source)
            return
        client.got_config = True

        # the echo count and RTT reports, also from pings after the window
        echoes_before = client.echoes_received
        if not self.one_way:
            client.echoes_received = replies
        if replies > echoes_before and rtt_last:
            client.rtt_samples.append(RttSample(now - client.configured_at, seq_no, rtt_last))
            client.rtts_not_reported += replies - echoes_before - 1

        if client.window_end_seq_no is not None and seq_no > client.window_end_seq_no:
            return  # after the window: not counted, not echoed
        client.pings_sent = seq_no + 1
        client.pings_received += 1
        client.udp_payload_size = len(packet)
        if client.pings_received == 1:
            client.first_ping_at = now
            client.first_seq_no = seq_no
        client.last_ping_at = now
        if not self.one_way and not self._send(packet, source):
            client.echo_send_errors += 1

    def _send(self, packet: bytes, destination: tuple) -> bool:
        """Send without waiting: the socket's timeout is for receiving, and a
        full transmit queue (a link slower than the node, e.g. USB under load)
        must not stop the server. False if the packet was not sent."""
        try:
            self.sock.sendto(packet, socket.MSG_DONTWAIT, destination)
        except (BlockingIOError, TimeoutError):
            return False
        return True

    def end_window(self) -> None:
        """End the measurement window: only the pings received so far count."""
        for client in self.clients.values():
            client.window_end_seq_no = client.pings_sent - 1

    def serve(self, duration: float | None = None, on_tick=None, done=None) -> None:
        """Answer pings for `duration` seconds (None: forever).

        `on_tick(server)` is called about once per second. `done(server)`,
        checked after every ping and once per second, ends serving early when
        it returns True."""
        deadline = None if duration is None else time.monotonic() + duration
        next_tick = time.monotonic() + 1
        while True:
            now = time.monotonic()
            if deadline is not None and now >= deadline:
                return
            if now >= next_tick:
                if on_tick:
                    on_tick(self)
                if done and done(self):
                    return
                next_tick = now + 1
            wake_up = min(next_tick, deadline) if deadline is not None else next_tick
            self.sock.settimeout(max(wake_up - now, 0.001))
            try:
                packet, source = self.sock.recvfrom(UDP_PAYLOAD_SIZE_MAX)
            except TimeoutError:
                continue
            self.handle(packet, source)
            if done and done(self):
                return

    def busiest_client(self) -> ClientStats | None:
        """The node whose pings arrived most often (the sweep has only one)."""
        return max(self.clients.values(), key=lambda client: client.pings_received,
                   default=None)


def print_stats(server: BenchmarkServer) -> None:
    print("host\tgoodput\tsent\treceived\techoes\tlast RTT\tUDP payload")
    for client in server.clients.values():
        last_rtt = client.rtt_samples[-1].rtt_us if client.rtt_samples else 0
        print(f"{client.address}\t{client.goodput_Bps()} B/s\t{client.pings_sent}\t"
              f"{client.pings_received}\t{client.echoes_received}\t{last_rtt} µs\t"
              f"{client.udp_payload_size} B", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("-d", "--delay", type=int, default=100_000,
                        help="ping-pong: the most the node waits for an echo in µs; "
                             "with --interval the interval between two sends "
                             "(default: %(default)s)")
    parser.add_argument("-i", "--interval", action="store_true",
                        help="send at a fixed interval instead of ping-pong (the next "
                             "ping once the echo of the previous one arrived)")
    parser.add_argument("-s", "--size", type=int, default=48,
                        help=f"UDP payload size of the pings in bytes, at least the "
                             f"{HEADER_SIZE}-byte header (default: %(default)s)")
    parser.add_argument("-o", "--one-way", action="store_true",
                        help="one-way mode, don't echo back pings")
    parser.add_argument("address", help="local address to bind to, e.g. ::")
    parser.add_argument("port", type=int, help="local port to bind to")
    args = parser.parse_args()
    with BenchmarkServer(args.port, args.delay, args.size, args.address,
                         args.one_way, args.interval) as server:
        try:
            server.serve(on_tick=print_stats)
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
