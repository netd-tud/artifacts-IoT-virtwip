/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @file
 * @brief   Client for RIOT's UDP benchmark (test_utils/benchmark_udp)
 *
 * Sends benchmark packets to the server from dist/tools/benchmark_udp, which
 * echoes them back and shows bandwidth, loss and round-trip time. The
 * benchmark is started automatically (BENCH_AUTOSTART) or with the shell
 * command "bench_udp start <server> [port]". lwip and virtwip are built with
 * IPv4, IPv6 or both (FAMILY in the Makefile); with IPv4 the node gets a
 * static address.
 */

#include <stdio.h>

#include "shell.h"
#include "test_utils/benchmark_udp.h"
#include "ztimer.h"

#if BENCH_STACK_LWIP || BENCH_STACK_VIRTWIP
#include "lwip.h"
#include "lwip/netif/compat.h"
#include "net/netif.h"
#endif
#if BENCH_STACK_LWIP && BENCH_IPV4
#include "lwip/netifapi.h"
#endif

/* Time for the link to come up and the link-local address to pass DAD */
#ifndef BENCH_START_DELAY_MS
#  define BENCH_START_DELAY_MS  (3000U)
#endif

/* lwip/virtwip built with IPv4 (FAMILY=ipv4 or dual): static address */
#if (BENCH_STACK_LWIP || BENCH_STACK_VIRTWIP) && BENCH_IPV4
static int _configure_ipv4(void)
{
    netif_t *iface = netif_iter(NULL);
    if (iface == NULL) {
        puts("bench: no network interface");
        return -1;
    }

    static const uint8_t a[] = { BENCH_ADDR };
    static const uint8_t m[] = { BENCH_NETMASK };
    static const uint8_t g[] = { BENCH_GW };
    ip4_addr_t ip, netmask, gw;
    IP4_ADDR(&ip, a[0], a[1], a[2], a[3]);
    IP4_ADDR(&netmask, m[0], m[1], m[2], m[3]);
    IP4_ADDR(&gw, g[0], g[1], g[2], g[3]);

#if BENCH_STACK_VIRTWIP
    /* lwIP runs in the VM: go through the package's entry point */
    int res = virtwip_netif_set_ipv4(iface, &ip, &netmask, &gw);
#else
    lwip_netif_t *lwip_netif = container_of(iface, lwip_netif_t, common_netif);
    int res = netifapi_netif_set_addr(&lwip_netif->lwip_netif, &ip, &netmask, &gw);
#endif
    if (res != 0) {
        printf("bench: setting the IPv4 address failed (%d)\n", res);
    }
    return res;
}
#endif

int main(void)
{
    printf("bench: stack=%s\n", BENCH_STACK_NAME);

#if (BENCH_STACK_LWIP || BENCH_STACK_VIRTWIP) && BENCH_IPV4
    _configure_ipv4();
#endif

    if (BENCH_AUTOSTART) {
        ztimer_sleep(ZTIMER_MSEC, BENCH_START_DELAY_MS);
        printf("bench: start server=%s port=%u\n", BENCH_SERVER_DEFAULT,
               (unsigned)BENCH_PORT_DEFAULT);
        if (benchmark_udp_start(BENCH_SERVER_DEFAULT, BENCH_PORT_DEFAULT) != 0) {
            puts("bench: start failed");
        }
    }

    char line_buf[SHELL_DEFAULT_BUFSIZE];
    shell_run(NULL, line_buf, sizeof(line_buf));

    return 0;
}
