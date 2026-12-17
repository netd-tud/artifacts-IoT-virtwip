# Client for RIOT's UDP benchmark (sys/test_utils/benchmark_udp) on upstream
# lwIP, lwIP in a femto-container or GNRC. The server is RIOT's
# dist/tools/benchmark_udp, see README.md.
#
#   make STACK=virtwip    # lwIP inside the femto-container (default)
#   make STACK=lwip       # upstream lwIP, native code
#   make STACK=gnrc       # RIOT's own stack, for reference
#
#   make FAMILY=ipv4      # IP version the stack is built with (default ipv6;
#                         # dual: IPv4 and IPv6, the benchmark runs over IPv6)

APPLICATION = udp-bench-riot

BOARD ?= native64

RIOTBASE ?= $(CURDIR)/../../RIOT

STACK ?= virtwip

# Link to the host: "radio" (the board's default network device, e.g. tap on
# native or IEEE 802.15.4 on nrf52840dk) or "usb" (Ethernet over USB on the
# board's own USB port; see README.md)
UPLINK ?= radio

# IP version of the stack: "ipv6" or "ipv4", the benchmark runs over it; lwip
# and virtwip are built with only this one. "dual": lwip and virtwip with both
# (the whole stack: IPv4 with ARP and IPv6, e.g. to see the cost of the IPv4
# timers), the benchmark runs over IPv6. GNRC is IPv6 only.
FAMILY ?= ipv6
ifeq (,$(filter ipv4 ipv6 dual,$(FAMILY)))
  $(error FAMILY must be ipv4, ipv6 or dual)
endif
ifneq (,$(filter gnrc-ipv4 gnrc-dual,$(STACK)-$(FAMILY)))
  $(error GNRC is built IPv6 only, FAMILY=$(FAMILY) needs STACK=lwip or virtwip)
endif
# the stack has IPv4 / IPv6
FAMILY_IPV4 := $(filter ipv4 dual,$(FAMILY))
FAMILY_IPV6 := $(filter ipv6 dual,$(FAMILY))

# Separate build directories so all variants can coexist
ifeq (usb,$(UPLINK))
  BINDIR ?= $(CURDIR)/bin/$(BOARD)-$(STACK)-$(FAMILY)-usb
else
  BINDIR ?= $(CURDIR)/bin/$(BOARD)-$(STACK)-$(FAMILY)
endif

ifeq (radio,$(UPLINK))
  USEMODULE += netdev_default
else ifeq (usb,$(UPLINK))
  # Ethernet over USB (CDC-ECM) on the board's own USB port; stdio stays on
  # the UART. Development USB IDs.
  USEMODULE += usbus_cdc_ecm auto_init_usbus
  USB_VID ?= $(USB_VID_TESTING)
  USB_PID ?= $(USB_PID_TESTING)
  BENCH_ADDR ?= 192,168,202,10
  BENCH_GW ?= 192,168,202,1
else
  $(error UPLINK must be radio or usb)
endif

# The lwIP variants get the IP versions of FAMILY (IPv4 with ARP).
ifeq (virtwip,$(STACK))
  USEPKG += virtwip
  ifneq (,$(FAMILY_IPV4))
    USEMODULE += virtwip_ipv4 virtwip_arp
  endif
  ifneq (,$(FAMILY_IPV6))
    USEMODULE += virtwip_ipv6
  endif
  CFLAGS += -DBENCH_STACK_VIRTWIP=1
  # General flow slots: threads executing VM code at the same time (the RX
  # and nested slots come on top). Under the benchmark load at most two
  # (send and listen thread; vmstack: slots 2 and 3 of the default 4 unused).
  # A VM call with no free slot fails (-ENOMEM). Each slot is ~2.2 kB of RAM.
  VIRTWIP_NUM_FLOWS ?= 2
  CFLAGS += -DVIRTWIP_NUM_FLOWS=$(VIRTWIP_NUM_FLOWS)
else ifeq (lwip,$(STACK))
  USEPKG += lwip
  ifneq (,$(FAMILY_IPV4))
    USEMODULE += lwip_ipv4 lwip_arp
  endif
  ifneq (,$(FAMILY_IPV6))
    USEMODULE += lwip_ipv6
  endif
  USEMODULE += lwip_netif
  CFLAGS += -DBENCH_STACK_LWIP=1
else ifeq (gnrc,$(STACK))
  USEMODULE += auto_init_gnrc_netif
  USEMODULE += gnrc_ipv6_default
  # GNRC_TX_SYNC=1: sock_udp_send() returns only after the network interface
  # has handed the frame to the driver, as lwIP's does. 0: it returns once the
  # packet is queued, so back to back the sender fills the packet buffer and
  # gets -ENOMEM.
  GNRC_TX_SYNC ?= 1
  ifeq (1,$(GNRC_TX_SYNC))
    USEMODULE += gnrc_tx_sync
  endif
else
  $(error STACK must be virtwip, lwip or gnrc)
endif

USEMODULE += benchmark_udp
# Send times the node keeps to match echoes (benchmark_udp's default: 4). An
# echo that arrives more than this many sends after its ping gets the previous
# RTT again; with ping-pong (the echo points) only one ping is in flight, but
# the interval pacing sends without waiting for echoes. 64 entries take 512 B
# of .bss, the same for every stack.
RECORD_CACHE_SIZE ?= 64
CFLAGS += -DRECORD_CACHE_SIZE=$(RECORD_CACHE_SIZE)
USEMODULE += shell
USEMODULE += shell_cmd_benchmark_udp
USEMODULE += shell_cmd_ps

# PROFILE=1: CPU time per thread in ps (schedstatistics, with thread names);
# with STACK=virtwip also vmprof, which splits it into interpreter and glue
# (see pkg/virtwip/include/virtwip_profile.h). Slows virtwip down a little.
PROFILE ?= 0
ifeq (1,$(PROFILE))
  USEMODULE += schedstatistics ztimer_usec
  CFLAGS += -DCONFIG_THREAD_NAMES
  ifeq (virtwip,$(STACK))
    USEMODULE += virtwip_profile
  endif
endif
USEMODULE += ztimer_msec

# Started from main() once the link-local address is usable (BENCH_AUTOSTART=0:
# start it by hand with "bench_udp start <server> [port]"). IPv6: with a single
# tap device the all-nodes multicast address reaches the server on the host.
# IPv4 (FAMILY=ipv4): the host's address (tapbr0, or the USB link's).
BENCH_AUTOSTART ?= 1
ifeq (ipv4,$(FAMILY))
  ifeq (usb,$(UPLINK))
    BENCH_SERVER ?= 192.168.202.1
  else
    BENCH_SERVER ?= 192.168.100.100
  endif
else
  BENCH_SERVER ?= ff02::1
endif
# Not benchmark_udp's default 12345: that is also UHCP's port (a RIOT border
# router's prefix client and the host's uhcpd listen on it).
BENCH_PORT ?= 12346

# Static IPv4 configuration of the node (lwip/virtwip with IPv4, FAMILY=ipv4 or
# dual; the host side is tapbr0)
BENCH_ADDR ?= 192,168,100,10
BENCH_NETMASK ?= 255,255,255,0
BENCH_GW ?= 192,168,100,100
CFLAGS += -DBENCH_ADDR="$(BENCH_ADDR)" -DBENCH_NETMASK="$(BENCH_NETMASK)" \
          -DBENCH_GW="$(BENCH_GW)"
CFLAGS += -DBENCH_AUTOSTART=$(BENCH_AUTOSTART) \
          -DBENCH_SERVER_DEFAULT=\"$(BENCH_SERVER)\" \
          -DBENCH_PORT_DEFAULT=$(BENCH_PORT) \
          -DBENCH_STACK_NAME=\"$(STACK)\"
ifneq (,$(FAMILY_IPV4))
  CFLAGS += -DBENCH_IPV4=1
endif

# Measure the stacks, not assertions and debug output
DEVELHELP ?= 0
QUIET ?= 1

include $(RIOTBASE)/Makefile.include

# Benchmark server for the host (built from RIOT's dist/tools/benchmark_udp)
BENCH_SERVER_DIR := $(RIOTBASE)/dist/tools/benchmark_udp
BENCH_SERVER_BIN := $(CURDIR)/bin/benchmark_server

.PHONY: benchmark-server
benchmark-server: $(BENCH_SERVER_BIN)

$(BENCH_SERVER_BIN): $(BENCH_SERVER_DIR)/main.c
	@mkdir -p $(@D)
	$(or $(HOSTCC),cc) -O2 -Wall -I$(RIOTBASE)/core/lib/include -I$(RIOTBASE)/sys/include \
	  $< -o $@

# Symbol sizes as JSON for ../run_memory.py: cosy without its web server (-d).
# cosy always writes <cosy>/root/symbols.json, so copy it next to the ELF file.
.PHONY: cosy-output
cosy-output: $(ELFFILE) $(COSY_TOOL)
	$(COSY_TOOL) -d $(if $(PREFIX),-p $(PREFIX)) --riot-base $(RIOTBASE) \
	  $(APPDIR) $(BOARD) $(ELFFILE) $(MAPFILE)
	cp $(dir $(COSY_TOOL))root/symbols.json $(BINDIR)/symbols.json
