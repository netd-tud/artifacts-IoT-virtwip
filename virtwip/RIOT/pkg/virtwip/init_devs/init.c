/*
 * SPDX-FileCopyrightText: 2021 Google LLC
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @ingroup sys_auto_init_lwip_netif
 * @{
 *
 * @file
 * @brief       Initializes the supported network interfaces for lwIP
 * @author      Erik Ekman <eekman@google.com>
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#include "kernel_defines.h"
#include "lwip.h"
#include "lwip_init_devs.h"
#include "lwip/tcpip.h"
#include "lwip/netif/compat.h"
#include "lwip/netif/netdev.h"
#include "netif/lowpan6.h"
#include "flow_pool.h"
#include "xfa.h"

XFA_INIT_CONST(lwip_netif_setup_func_t, lwip_netif_eth_xfa);
XFA_INIT_CONST(lwip_netif_setup_func_t, lwip_netif_6lowpan_xfa);

/**
 * @brief   Initializes network interfaces
 */
void lwip_netif_init_devs(void)
{
    /* TODO: do for every eligible netdev */

    /* Ethernet interfaces
     * ------------------- */

    int i;
    const int eth_devs = XFA_LEN(lwip_netif_setup_func_t, lwip_netif_eth_xfa);
    for (i = 0; i < eth_devs; i++) {
        lwip_netif_eth_xfa[i]();
    }

    /* 6LoWPAN interfaces
     * ------------------ */

    const int sixlowpan_devs = XFA_LEN(lwip_netif_setup_func_t, lwip_netif_6lowpan_xfa);
    for (i = 0; i < sixlowpan_devs; i++) {
        lwip_netif_6lowpan_xfa[i]();
    }
}

/* The VM's netif table (virtwip_netif_table) and the interface added for
 * each entry. Written while the netifs are added (bootstrap); afterwards
 * only read. */
static struct netif *_vm_netifs;
static lwip_netif_t *_netifs[VIRTWIP_NETIF_NUMOF];
static uint8_t _netifs_numof;

lwip_netif_t *lwip_netif_from_vm(const struct netif *netif)
{
    for (unsigned i = 0; i < _netifs_numof; i++) {
        if ((_netifs[i] != NULL) && (_netifs[i]->vm_netif == netif)) {
            return _netifs[i];
        }
    }
    return NULL;
}

/* Learns where the VM keeps its netif table: once, and only if the whole
 * table lies in VM memory */
static int _get_vm_netifs(void)
{
    if (_vm_netifs != NULL) {
        return 0;
    }
    int64_t res;
    if (virtwip_flow_call(VIRTWIP_FN_NETIF_TABLE, NULL, 0, &res) != 0) {
        return -1;
    }
    struct netif *table = (struct netif *)(uintptr_t)res;
    if (((uintptr_t)table % _Alignof(struct netif)) != 0 ||
        !virtwip_vm_mem_contains(table, sizeof(struct netif) * VIRTWIP_NETIF_NUMOF)) {
        printf("virtwip: VM netif table at 0x%" PRIx64 " is not in VM memory\n", (uint64_t)res);
        return -1;
    }
    _vm_netifs = table;
    return 0;
}

static struct netif *setup_netif(lwip_netif_t *netif, netdev_t *state,
                                 netif_input_fn input_fn)
{
    if (_get_vm_netifs() != 0) {
        return NULL;
    }
    if (_netifs_numof >= VIRTWIP_NETIF_NUMOF) {
        printf("virtwip: more than VIRTWIP_NETIF_NUMOF=%u netifs\n",
               (unsigned)VIRTWIP_NETIF_NUMOF);
        return NULL;
    }
    /* lwIP calls lwip_netdev_init() from netif_add(), which already looks
     * the interface up: register it first. Each attempt uses up its entry:
     * the VM keeps it marked used even if netif_add() failed there. */
    uint8_t idx = _netifs_numof++;
    netif->vm_netif = &_vm_netifs[idx];
    netif->netdev = state;
    _netifs[idx] = netif;
    state->context = netif;
    /* RIOT-LWIP-BORDER: lwIP call | lwIP calls back into RIOT from
     * netif_add() through netif->init, whose helper always runs
     * lwip_netdev_init(); input_fn (tcpip_input/tcpip_6lowpan_input) becomes
     * netif->input */
    virtwip_netif_add_noaddr_args_t args = {
        .init = LWIP_NETIF_FN_HOST,
        .input = (uint32_t)input_fn,
        .idx = idx,
    };
    int64_t res;
    if ((virtwip_flow_call(VIRTWIP_FN_NETIF_ADD_NOADDR, &args, sizeof(args), &res) != 0) ||
        ((struct netif *)(uintptr_t)res != netif->vm_netif)) {
        _netifs[idx] = NULL;
        netif->vm_netif = NULL;
        return NULL;
    }
    netif_register(&netif->common_netif);
    return netif->vm_netif;
}

struct netif *lwip_add_ethernet(lwip_netif_t *netif, netdev_t *state)
{
    struct netif *_if = setup_netif(netif, state, NETIF_INPUT_FN_TCPIP_INPUT);
    if (_if) {
        /* RIOT-LWIP-BORDER: lwIP call | only takes effect if no default is
         * set yet (checked VM-side) */
        virtwip_netif_args_t args = { .netif = (bpfptr_t)(uintptr_t)_if };
        int64_t res;
        virtwip_flow_call(VIRTWIP_FN_NETIF_SET_DEFAULT, &args, sizeof(args), &res);
    }
    return _if;
}

#if IS_USED(MODULE_VIRTWIP_SIXLOWPAN)
struct netif *lwip_add_6lowpan(lwip_netif_t *netif, netdev_t *state)
{
    return setup_netif(netif, state, NETIF_INPUT_FN_TCPIP_6LOWPAN_INPUT);
}
#endif /* MODULE_VIRTWIP_SIXLOWPAN */

/**@}*/
