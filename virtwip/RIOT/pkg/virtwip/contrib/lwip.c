/*
 * SPDX-FileCopyrightText: 2019-2021 Freie Universität Berlin
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @author Martine Lenders <mlenders@inf.fu-berlin.de>
 * @author Erik Ekman <eekman@google.com>
 */

#include <errno.h>

#include "kernel_defines.h"

#include "lwip/tcpip.h"
#include "lwip/netif/netdev.h"
#include "lwip/netif.h"
#include "lwip/netifapi.h"
#include "netif/lowpan6.h"

#include "lwip/netif/compat.h"
#include "lwip.h"
#include "lwip_init_devs.h"
#include "flow_pool.h"

#define ENABLE_DEBUG    0
#include "debug.h"

void lwip_bootstrap(void)
{
    /* RIOT-LWIP-BORDER: RIOT => VM | start the VM */
    virtwip_vm_start();
    /* RIOT-LWIP-BORDER: lwIP call | lwip_init() and the tcpip_thread (via
     * sys_thread_new). Before the netifs (upstream RIOT adds them first):
     * adding a netif already uses lwIP's heap (MLD/IGMP joins) and the
     * tcpip core lock (link events from the netdev thread), both of which
     * tcpip_init() creates. */
    virtwip_tcpip_init_args_t args = { 0 };
    int64_t res;
    virtwip_flow_call(VIRTWIP_FN_TCPIP_INIT, &args, sizeof(args), &res);
    lwip_netif_init_devs();
#if IS_USED(MODULE_VIRTWIP_DHCP_AUTO)
    /* Start DHCP on all supported netifs. Interfaces that support
     * link status events will reset DHCP retries when link comes up. */
    virtwip_flow_call(VIRTWIP_FN_DHCP_START_ALL, NULL, 0, &res);
#endif
}

#if LWIP_IPV4
int virtwip_netif_set_ipv4(netif_t *iface, const ip4_addr_t *ip,
                           const ip4_addr_t *netmask, const ip4_addr_t *gw)
{
    lwip_netif_t *netif = container_of(iface, lwip_netif_t, common_netif);
    virtwip_netif_ipv4_args_t args = {
        .netif = (bpfptr_t)(uintptr_t)netif->vm_netif,
        .ip = *ip,
        .netmask = *netmask,
    };
    if (gw != NULL) {
        args.gw = *gw;
    }
    int64_t res;
    int err = virtwip_flow_call(VIRTWIP_FN_NETIF_SET_IPV4, &args, sizeof(args), &res);
    if (err != 0) {
        return err;
    }
    return ((err_t)res == ERR_OK) ? 0 : -EINVAL;
}
#endif

/** @} */
