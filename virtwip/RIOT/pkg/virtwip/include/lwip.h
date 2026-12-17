/*
 * SPDX-FileCopyrightText: 2015 Martine Lenders <mlenders@inf.fu-berlin.de>
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#pragma once

/**
 * @ingroup     pkg_lwip
 *
 * @{
 *
 * @file
 * @brief   lwIP bootstrap definitions
 *
 * @author  Martine Lenders <mlenders@inf.fu-berlin.de>
 */

#include <stdbool.h>
#include <stddef.h>

#include "event.h"
#include "net/netif.h"
#include "lwip/ip4_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief event queue for netdev events
 */
extern event_queue_t lwip_event_queue;

/**
 * @brief   Initializes lwIP stack.
 *
 * This initializes lwIP, i.e. all netdevs are added to as interfaces to the
 * stack and the stack's thread is started.
 */
void lwip_bootstrap(void);

/**
 * @brief   Loads and starts the lwIP VM
 *
 * Sets up the VM image, validates it and initializes the flow pool. Called
 * by @ref lwip_bootstrap.
 */
void virtwip_vm_start(void);

#if LWIP_IPV4
/**
 * @brief   Sets a static IPv4 configuration of a network interface
 *
 * lwIP runs inside the VM, so lwIP's netif_set_addr() cannot be called from
 * host code directly.
 *
 * @param[in] iface     the interface (RIOT netif, e.g. from netif_iter())
 * @param[in] ip        address
 * @param[in] netmask   netmask
 * @param[in] gw        gateway, may be NULL
 *
 * @return 0 on success, negative errno otherwise
 */
int virtwip_netif_set_ipv4(netif_t *iface, const ip4_addr_t *ip,
                           const ip4_addr_t *netmask, const ip4_addr_t *gw);
#endif

/**
 * @brief   Checks that a range lies within the VM's memory (.data + .bss)
 *
 * @param[in]  start    start of the range
 * @param[in]  len      length in bytes
 *
 * @return true if [start, start + len) is VM memory
 */
bool virtwip_vm_mem_contains(const void *start, size_t len);

/**
 * @brief   Compares the layouts of all structures shared between host and
 *          VM (only with module virtwip_layout_check)
 *
 * @return 0 if all layouts match
 * @return -1 on a mismatch (details are printed) or if the VM call failed
 */
int virtwip_layout_check(void);

#ifdef __cplusplus
}
#endif

/** @} */
