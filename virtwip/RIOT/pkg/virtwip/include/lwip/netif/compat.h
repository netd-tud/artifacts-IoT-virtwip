/*
 * SPDX-FileCopyrightText: 2021 Google LLC
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#pragma once

/**
 * @ingroup     pkg_lwip
 *
 * @{
 *
 * @file
 * @brief   lwIP definition based on common netif_t struct for network
 *          stack-independent API.
 *
 * @author  Erik Ekman <eekman@google.com>
 */

#include "bhp/event.h"
#include "event.h"
#include "mutex.h"
#include "iolist.h"
#include "rmutex.h"
#include "lwip/netif.h"
#include "net/netdev.h"
#include "net/netif.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   Maximum number of pbufs in a frame lwIP sends
 *
 * The link output helper builds the frame's iolist in an array of this size
 * on the stack; longer chains are dropped.
 */
#ifndef VIRTWIP_TX_MAX_SEGS
#define VIRTWIP_TX_MAX_SEGS     (8U)
#endif

typedef struct lwip_netif lwip_netif_t;

/**
 * @brief   Link output function of a device
 *
 * @param[in] netif     the interface
 * @param[in] iolist    the frame, checked to lie in VM memory
 */
typedef err_t (*lwip_netif_linkoutput_t)(lwip_netif_t *netif, iolist_t *iolist);

/**
 * @brief   Representation of a network interface
 *
 * Each interface is split in two: this host netif (host memory: RIOT netif,
 * device lock, events, TX state) and lwIP's struct netif, the VM netif, in
 * the VM's netif table (VM memory, @ref vm_netif). The host netif points to
 * the VM netif, not the other way round, as the VM can change anything in
 * its memory. Host callbacks that lwIP passes a VM netif to obtain the host
 * netif with lwip_netif_from_vm(). Host pointers (the netdev, the link
 * output function) are only kept here; lwIP's netif->state stays NULL.
 */
struct lwip_netif {
    netif_t common_netif;               /**< network interface descriptor */
    /**
     * @brief   lwIP interface data: an entry of the VM's netif table, in VM
     *          memory (NULL until added, see setup_netif())
     */
    struct netif *vm_netif;
    netdev_t *netdev;                   /**< the device (set by setup_netif()) */
    /**
     * @brief   Link output function of the device (set by lwip_netdev_init())
     *
     * The link output helper calls this one. lwIP's netif->linkoutput in VM
     * memory only holds @ref LWIP_NETIF_FN_HOST.
     */
    lwip_netif_linkoutput_t linkoutput;
    bool init_done;                     /**< lwip_netdev_init() was called */
    rmutex_t lock;                      /**< lock for the interface */
    event_t ev_isr;                     /**< ISR event */
    event_t ev_link;                    /**< link state changed */
    volatile bool link_up;              /**< link state to report with ev_link */
#ifdef MODULE_BHP_EVENT
    bhp_event_t bhp;                    /**< IPC Bottom Half Processor */
#endif
#if (IS_USED(MODULE_NETDEV_NEW_API))
    thread_t *thread_doing_tx;          /**< The thread currently doing TX */
    mutex_t tx_lock;                    /**< serializes TX up to confirm_send() */
#endif
};

/**
 * @brief   Value of the function pointers the host gives lwIP (netif->init,
 *          netif->linkoutput)
 *
 * Only marks them as set (lwIP checks them for NULL). The helpers lwIP calls
 * them through ignore the value and call the function the host keeps for the
 * netif, so no host address is stored in VM memory.
 */
#define LWIP_NETIF_FN_HOST      ((bpfptr_t)1)

/**
 * @brief   Finds the interface of a struct netif in the VM's netif table
 *
 * Compares @p netif with the netifs the host added (host memory, which the
 * VM cannot change), so any other address yields NULL.
 *
 * @param[in]   netif   a struct netif * from the VM
 *
 * @return the interface, NULL if @p netif is not a netif added by the host
 */
lwip_netif_t *lwip_netif_from_vm(const struct netif *netif);

/**
 * @brief   Init the LWIP netif network device lock.
 *
 * @param[in]   compat_netif    the network interface
 */
static inline void lwip_netif_dev_lock_init(lwip_netif_t *compat_netif)
{
    rmutex_init(&compat_netif->lock);
#if (IS_USED(MODULE_NETDEV_NEW_API))
    mutex_init(&compat_netif->tx_lock);
#endif
}

/**
 * @brief   Acquire the LWIP netif network device.
 *
 * @param[in]   compat_netif    the network interface
 */
static inline void lwip_netif_dev_acquire(lwip_netif_t *compat_netif)
{
    rmutex_lock(&compat_netif->lock);
}

/**
 * @brief   Release the LWIP netif network device.
 *
 * @param[in]   compat_netif    the network interface
 */
static inline void lwip_netif_dev_release(lwip_netif_t *compat_netif)
{
    rmutex_unlock(&compat_netif->lock);
}

#ifdef __cplusplus
}
#endif

/** @} */
