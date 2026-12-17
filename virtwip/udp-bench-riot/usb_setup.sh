#!/bin/sh
# Host side of UPLINK=usb: a fixed NetworkManager profile for the node's
# CDC-ECM interface, so NetworkManager stops restarting it every 45 s while
# it waits for DHCP. Host addresses: fe80::1 and 192.168.202.1/24.
#
# Also an nftables allowlist for what the host sends to the node: only the
# benchmark server's packets (UDP source port 12346, PORT=... for another) and
# IPv6 neighbor discovery; ARP is not filtered. Otherwise the host's service
# discovery (WS-Discovery, mDNS, ...) slows the pings of the first seconds
# after every node reset. It matches the interface by name, so it survives
# resets, but not a reboot of the host: run this script again then. Pings by
# hand from the host to the node are dropped as well.
#
#   sudo ./usb_setup.sh [interface]    # set up (node must be running)
#   sudo ./usb_setup.sh --remove       # delete the profile and the allowlist again
set -eu

PROFILE=virtwip-usb
TABLE=virtwip_usb  # nftables table (family inet)
PORT=${PORT:-12346}  # the benchmark server's (run_benchmark.py --server-port)

if [ "${1:-}" = "--remove" ]; then
    nft delete table inet "$TABLE" 2>/dev/null || true
    nmcli connection delete "$PROFILE"
    exit 0
fi

# Interface: given, or the network interface of the USB device with RIOT's
# development vendor ID 1209 (pid.codes), driven by Linux's cdc_ether.
IFACE=${1:-}
if [ -z "$IFACE" ]; then
    for dev in /sys/class/net/*; do
        if [ "$(cat "$dev/device/../idVendor" 2>/dev/null)" = 1209 ]; then
            IFACE=$(basename "$dev")
        fi
    done
fi
[ -n "$IFACE" ] || { echo "no CDC-ECM interface of a RIOT node found" >&2; exit 1; }
echo "interface: $IFACE"

# The allowlist, before the interface gets its addresses. Replaced in one
# transaction: the first line makes the delete work if there is no table yet.
nft -f - <<EOF
table inet $TABLE
delete table inet $TABLE
table inet $TABLE {
    chain output {
        type filter hook output priority filter; policy accept;
        oifname != "$IFACE" accept
        udp sport $PORT accept
        icmpv6 type { nd-neighbor-solicit, nd-neighbor-advert } accept
        counter drop
    }
}
EOF

# Replace an older profile of the same name (no error if there is none).
nmcli connection delete "$PROFILE" 2>/dev/null || true

# New profile for this interface only (bound by name, which Linux derives
# from the node's MAC address): static IPv4, no DHCP; IPv6 only the
# link-local address fe80::1, no router advertisements (method manual).
# autoconnect: applied again whenever the node re-enumerates after a reset.
nmcli connection add type ethernet ifname "$IFACE" con-name "$PROFILE" \
    autoconnect yes \
    ipv4.method manual ipv4.addresses 192.168.202.1/24 \
    ipv6.method manual ipv6.addresses fe80::1/64

# Activate it now (replaces NetworkManager's automatic DHCP profile).
nmcli connection up "$PROFILE"

ip -brief address show "$IFACE"
nft list table inet "$TABLE"
