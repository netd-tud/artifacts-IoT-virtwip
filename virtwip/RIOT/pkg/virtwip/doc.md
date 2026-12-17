@defgroup pkg_virtwip  virtwip: lwIP in a Femto-Container
@ingroup  pkg
@ingroup  net
@brief    The lwIP network stack running inside a Femto-Container VM
@see      https://savannah.nongnu.org/projects/lwip/
@see      https://github.com/future-proof-iot/femto-container

virtwip runs the lwIP TCP/IP stack (v2.2.1) as an eBPF image inside a
[Femto-Container](https://github.com/future-proof-iot/femto-container) VM.
The stack is isolated from the rest of the firmware: it only accesses memory
regions the host grants it and reaches RIOT only through a fixed set of
helper calls. Applications use it like `pkg/lwip`, via @ref net_sock.

At build time, the lwIP sources and the VM-side port (`contrib_vm/`) are
compiled with clang to eBPF, linked into one image and embedded into the
firmware as a C array. Host and VM share one generated lwIP configuration
(`virtwip_config.h`, built from `Makefile.conf`), so both sides agree on all
structure layouts.

## What runs where

| In the VM (virtualized)                         | On the host (native RIOT code)                     |
|-------------------------------------------------|----------------------------------------------------|
| lwIP core: IPv4/IPv6, UDP, ARP, ND, netconn API | `sock_udp` / `sock_ip` glue (`contrib/sock/`)      |
| lwIP heap and memory pools                      | netdev drivers, frame RX/TX (`contrib/_netif.c`)   |
| `tcpip_thread` main loop and timers             | threads, mutexes, semaphores, mboxes (helpers)     |
| `sys_arch` port, calling host helpers           | flow pool: entering the VM from host threads       |

Each host-to-VM call (e.g. a sock function, a received frame) runs as a
femto-container *flow* on the calling thread. Blocking happens on the host:
a receiver waiting for data blocks outside the VM.

Not supported yet: TCP (`LWIP_TCP=0`), lwIP's BSD socket API, slipif and zepif.

## Isolation

The VM's own memory (`.data`, `.bss` with the lwIP heap) is a static buffer
of the host (`_vm_mem`). Every load and store of the VM is checked against the
regions of the executing flow: its stack, the VM memory, `.rodata`, the call's
argument bundle and, for one call, a host buffer (e.g. a received frame). No
other host memory is accessible to the VM, and no host pointer is stored in
VM memory:

- Mutexes, semaphores and mboxes live in host tables; lwIP's `sys_*_t` holds
  only a handle (an index and a generation). Socks are found the same way
  from the netconn's callback argument.
- `struct netif` lives in VM memory. The netdev and the link output function
  stay in the host's `lwip_netif_t`; the helpers find it by the netif's
  address and ignore the function pointers lwIP stores.
- Helpers check every pointer the VM passes (`f12r_check_access()`), copy
  strings and parameters before use and bound the pbuf chains they send.
- The tcpip thread runs on a host-owned BPF stack (a thread slot of the flow
  pool), not on memory the VM chose.
- Pool flows are limited to `VIRTWIP_FLOW_BRANCH_LIMIT` taken branches per
  call.

**Faults are fail-stop.** When VM code fails (bad access, abort, branch limit,
the tcpip thread's flow ending), virtwip prints `virtwip: VM failed in
<entry> (<code>)`, disables the flow pool and wakes every thread blocked on a
VM sync object. From then on every VM call fails (the flow pool returns
`-ENODEV`), so the sock functions return errors; the rest of the firmware
keeps running. Restarting the VM is not supported.

## Configuration

| Macro | Default | Meaning |
|---|---|---|
| `VIRTWIP_NUM_FLOWS` | 4 | flow slots for any thread (concurrent VM calls) |
| `VIRTWIP_NUM_FLOWS_RX` | 1 | slots reserved for the netdev RX thread |
| `VIRTWIP_NUM_FLOWS_NESTED` | 1 | slots reserved for nested VM calls |
| `VIRTWIP_CALL_BPF_STACKSIZE` | 584 | BPF stack per call slot (general, RX, nested) |
| `VIRTWIP_THREAD_BPF_STACKSIZE` | `TCPIP_THREAD_STACKSIZE` (528) | BPF stack per thread slot (the tcpip thread) |
| `VIRTWIP_FLOW_BRANCH_LIMIT` | 1000000 | taken branches per pool call (0: none) |
| `VIRTWIP_NETIF_NUMOF` | 1 | network interfaces (make variable) |
| `MEM_SIZE` | 6144 | lwIP heap (make variable), as upstream `pkg/lwip` without its thread stack |

The sync tables are sized from lwIP's configuration
(`include/virtwip_sync.h`).

## Debugging

lwIP options, including debug output, must go into `LWIP_FLAGS`, not into
`CFLAGS`: only `LWIP_FLAGS` reach the VM image. For example, in the
application's Makefile:

```makefile
LWIP_FLAGS += -DLWIP_DEBUG=1
LWIP_FLAGS += -DUDP_DEBUG=LWIP_DBG_ON
```

See the [lwIP documentation](https://www.nongnu.org/lwip/2_1_x/group__lwip__opts__debugmsg.html)
for the available debug options.

## Host/VM layout check

Host glue and VM image access some structures from both sides (`struct
netif`, `struct pbuf`, `struct netconn`, `struct netbuf` and the argument
bundles in `include_shared/shared.h`). Their layouts must be identical even
though both sides are built by different compilers and with different pointer
widths. Enable the optional check with

```makefile
USEMODULE += virtwip_layout_check
```

At VM startup the VM reports `sizeof`/`offsetof` of every entry in
`include_shared/virtwip_layout_list.h`, the host compares them with its own
values, prints every mismatch and refuses to start the VM if any differ.
Extend the list whenever a structure becomes shared across the border.

## Profiling

```makefile
USEMODULE += virtwip_profile
```

builds femto with `FEMTO_CONTAINER_STATS` and counts, per thread, the VM
instructions and the time in the interpreter (without helpers). With the
thread's CPU time (`schedstatistics`) the shell command `vmprof` splits each
thread's time into interpreter and glue (everything else it ran: helpers,
flow calls, sock and netdev glue, drivers, the application). `vmprof <n>`
divides by n (e.g. the round trips since the last `vmprof reset`). The
counting slows the VM down a little: compare instructions across builds,
times only between profiling builds.
