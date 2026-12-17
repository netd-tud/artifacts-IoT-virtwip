/*
 * SPDX-FileCopyrightText: 2015 Freie Universität Berlin
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @author  Martine Lenders <mlenders@inf.fu-berlin.de>
 */

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <sys/uio.h>

#include "architecture.h"
#include "event.h"
#include "lwip.h"
#include "lwip/err.h"
#include "lwip/ethip6.h"
#include "lwip/netif.h"
#include "lwip/netif/compat.h"
#include "lwip_init_devs.h"
#include "lwip/netif/netdev.h"
#include "lwip/netifapi.h"
#include "lwip/opt.h"
#include "lwip/pbuf.h"
#include "net/eui64.h"
#include "net/ieee802154.h"
#include "net/l2util.h"
#include "net/ipv6/addr.h"
#include "net/netdev.h"
#include "net/netopt.h"
#include "netif/etharp.h"
#include "netif/lowpan6.h"
#include "thread.h"
#include "thread_flags.h"
#include "tiny_strerror.h"
#include "utlist.h"

#include "shared.h"
#include "femtocontainer/femtocontainer.h"
#include "flow_pool.h"
#include "virtwip_glue.h"

#define ENABLE_DEBUG                0
#include "debug.h"

#define LWIP_NETDEV_NAME            "lwip_netdev_mux"
#define LWIP_NETDEV_PRIO            (THREAD_PRIORITY_MAIN - 4)
#define LWIP_NETDEV_STACKSIZE       (THREAD_STACKSIZE_DEFAULT)
#define LWIP_NETDEV_MSG_TYPE_EVENT  0x1235

#define ETHERNET_IFNAME1 'E'
#define ETHERNET_IFNAME2 'T'

#define WPAN_IFNAME1 'W'
#define WPAN_IFNAME2 'P'

event_queue_t lwip_event_queue = { 0 };
#define THREAD_FLAG_LWIP_TX_DONE    (1U << 11)

static kernel_pid_t _pid = KERNEL_PID_UNDEF;
static WORD_ALIGNED char _stack[LWIP_NETDEV_STACKSIZE];
static char _tmp_buf[LWIP_NETDEV_BUFLEN];

#ifdef MODULE_NETDEV_ETH
static err_t _eth_link_output(lwip_netif_t *compat_netif, iolist_t *iolist);
#endif
#ifdef MODULE_VIRTWIP_SIXLOWPAN
static err_t _ieee802154_link_output(lwip_netif_t *compat_netif, iolist_t *iolist);
#endif
#ifdef MODULE_SLIPDEV_NET
static err_t _slip_link_output(lwip_netif_t *compat_netif, iolist_t *iolist);
#endif
static void _event_cb(netdev_t *dev, netdev_event_t event);
static void *_event_loop(void *arg);
static void _isr(event_t *ev);
static void _link_changed(event_t *ev);

bool is_netdev_legacy_api(netdev_t *netdev)
{
    static_assert(IS_USED(MODULE_NETDEV_NEW_API) || IS_USED(MODULE_NETDEV_LEGACY_API),
                  "used netdev misses dependency to netdev_legacy_api or netdev_new_api");
    if (!IS_USED(MODULE_NETDEV_NEW_API)) {
        return true;
    }
    if (!IS_USED(MODULE_NETDEV_LEGACY_API)) {
        return false;
    }
    return (netdev->driver->confirm_send == NULL);
}

/* RIOT-LWIP-BORDER: lwIP => RIOT | lwIP calls this via netif->init
 * (registered with lwIP in setup_netif()); inside, the glue hands further
 * callbacks to lwIP (linkoutput etc.) and calls lwIP setup functions */
err_t lwip_netdev_init(struct netif *netif)
{
    LWIP_ASSERT("netif != NULL", (netif != NULL));
    lwip_netif_t *compat_netif = lwip_netif_from_vm(netif);
    if (compat_netif == NULL) {
        return ERR_IF;
    }
    compat_netif->ev_isr.handler = _isr;
    compat_netif->ev_link.handler = _link_changed;
    netdev_t *netdev;
    netopt_enable_t enabled = 0;
    uint16_t dev_type;
    err_t res = ERR_OK;

    /* Init device lock */
    lwip_netif_dev_lock_init(compat_netif);

    /* start multiplexing thread (only one needed) */
    if (_pid <= KERNEL_PID_UNDEF) {
        _pid = thread_create(_stack, LWIP_NETDEV_STACKSIZE, LWIP_NETDEV_PRIO,
                             0, _event_loop, netif,
                             LWIP_NETDEV_NAME);
        if (_pid <= 0) {
            return ERR_IF;
        }
    }

    netdev = compat_netif->netdev;
    lwip_netif_dev_acquire(compat_netif);
    netdev->event_callback = _event_cb;
    netdev->driver->init(netdev);
    if (netdev->driver->get(netdev, NETOPT_DEVICE_TYPE, &dev_type,
                            sizeof(dev_type)) < 0) {
        res = ERR_IF;
        goto free;
    }
#if LWIP_NETIF_HOSTNAME
    netif->hostname = "riot";
#endif /* LWIP_NETIF_HOSTNAME */

    switch (dev_type) {
#ifdef MODULE_NETDEV_ETH
    case NETDEV_TYPE_ETHERNET:
        netif->name[0] = ETHERNET_IFNAME1;
        netif->name[1] = ETHERNET_IFNAME2;
        netif->hwaddr_len = (u8_t)netdev->driver->get(netdev, NETOPT_ADDRESS, netif->hwaddr,
                                                      sizeof(netif->hwaddr));
        if (netif->hwaddr_len > sizeof(netif->hwaddr)) {
            res = ERR_IF;
            goto free;
        }
        /* TODO: get from driver (currently not in netdev_eth) */
        netif->mtu = ETHERNET_DATA_LEN;
        /* RIOT-LWIP-BORDER: callback handed to lwIP | lwIP calls back into
         * RIOT via netif->linkoutput on TX */
        compat_netif->linkoutput = _eth_link_output;
        netif->linkoutput = LWIP_NETIF_FN_HOST;
#if LWIP_IPV4
        netif->output = NETIF_OUTPUT_FN_ETHARP_OUTPUT;
#endif
#if LWIP_IPV6
        netif->output_ip6 = NETIF_OUTPUT_IP6_FN_ETHIP6_OUTPUT;
        /* RIOT-LWIP-BORDER: lwIP call */
        virtwip_netif_ip6_linklocal_args_t llargs = { .netif = (bpfptr_t)(uintptr_t)netif,
                                                      .from_mac = 1 };   /* 1: hwaddr is 48-bit MAC addr */
        int64_t res64;
        virtwip_flow_call(VIRTWIP_FN_NETIF_CREATE_IP6_LINKLOCAL_ADDRESS, &llargs, sizeof(llargs), &res64);
#endif
        netif->flags |= NETIF_FLAG_BROADCAST;
        netif->flags |= NETIF_FLAG_ETHARP;
        netif->flags |= NETIF_FLAG_ETHERNET;
        break;
#endif
#ifdef MODULE_VIRTWIP_SIXLOWPAN
    case NETDEV_TYPE_IEEE802154:
    {
        u16_t val;
        ip6_addr_t *addr;
        netif->name[0] = WPAN_IFNAME1;
        netif->name[1] = WPAN_IFNAME2;
        if (netdev->driver->get(netdev, NETOPT_NID, &val,
                                sizeof(val)) < 0) {
            res = ERR_IF;
            goto free;
        }
        virtwip_lowpan6_pan_id_args_t pan = { .pan_id = val };
        int64_t vm_res;
        virtwip_flow_call(VIRTWIP_FN_LOWPAN6_SET_PAN_ID, &pan, sizeof(pan), &vm_res);   /* RIOT-LWIP-BORDER: lwIP call */
        netif->hwaddr_len = (u8_t)netdev->driver->get(netdev, NETOPT_ADDRESS_LONG,
                                                      netif->hwaddr, sizeof(netif->hwaddr));
        if (netif->hwaddr_len > sizeof(netif->hwaddr)) {
            res = ERR_IF;
            goto free;
        }
        /* RIOT-LWIP-BORDER: callback handed to lwIP | lwIP calls back into
         * RIOT via netif->linkoutput on TX */
        compat_netif->linkoutput = _ieee802154_link_output;
        netif->linkoutput = LWIP_NETIF_FN_HOST;
        virtwip_netif_args_t if_args = { .netif = (bpfptr_t)(uintptr_t)netif };
        res = ERR_IF;
        int64_t res64;
        if (virtwip_flow_call(VIRTWIP_FN_LOWPAN6_IF_INIT, &if_args, sizeof(if_args), &res64) == 0) {
            res = (err_t)res64;   /* RIOT-LWIP-BORDER: lwIP call */
        }
        if (res != ERR_OK) {
            return res;
        }
        /* assure usage of long address as source address */
        val = netif->hwaddr_len;
        if (netdev->driver->set(netdev, NETOPT_SRC_LEN, &val, sizeof(val)) < 0) {
            res = ERR_IF;
            goto free;
        }
        /* netif_create_ip6_linklocal_address() does weird byte-swapping
         * with full IIDs, so let's do it ourselves */
        addr = ip_2_ip6(&(netif->ip6_addr[0]));
        /* addr->addr is a uint32_t array */
        if (l2util_ipv6_iid_from_addr(dev_type,
                                      netif->hwaddr, netif->hwaddr_len,
                                      (eui64_t *)&addr->addr[2]) < 0) {
            res = ERR_IF;
            goto free;
        }
        /* RIOT-LWIP-BORDER: lwIP call (sets link-local prefix on lwIP's
         * ip6 addr) */
        ipv6_addr_set_link_local_prefix((ipv6_addr_t *)&addr->addr[0]);
#if LWIP_IPV6_SCOPES
            virtwip_ip6_addr_zone_args_t zone = { .ip6 = (bpfptr_t)(uintptr_t)addr,
                                                  .netif = (bpfptr_t)(uintptr_t)netif,
                                                  .type = IP6_UNICAST };
            virtwip_flow_call(VIRTWIP_FN_IP6_ADDR_ASSIGN_ZONE, &zone, sizeof(zone), &vm_res);
#endif
        /* Set address state. */
#if LWIP_IPV6_DUP_DETECT_ATTEMPTS
        /* Will perform duplicate address detection (DAD). */
        netif->ip6_addr_state[0] = IP6_ADDR_TENTATIVE;
#else
        /* Consider address valid. */
        netif->ip6_addr_state[0] = IP6_ADDR_PREFERRED;
#endif /* LWIP_IPV6_AUTOCONFIG */
        break;
    }
#endif
#ifdef MODULE_SLIPDEV_NET
    case NETDEV_TYPE_SLIP:
        netif->name[0] = 'S';
        netif->name[1] = 'L';

        /* TODO: get from driver (currently not in netdev_eth) */
        netif->mtu = ETHERNET_DATA_LEN;
        /* RIOT-LWIP-BORDER: callback handed to lwIP | lwIP calls back into
         * RIOT via netif->linkoutput on TX */
        compat_netif->linkoutput = _slip_link_output;
        netif->linkoutput = LWIP_NETIF_FN_HOST;
#if LWIP_IPV4
        /* RIOT-LWIP-BORDER: callback handed to lwIP | lwIP calls back into
         * RIOT via netif->output (IPv4) */
        netif->output = NETIF_OUTPUT_FN_EXTERNAL_SLIP_OUTPUT4;
#endif
#if LWIP_IPV6
        /* RIOT-LWIP-BORDER: callback handed to lwIP | lwIP calls back into
         * RIOT via netif->output_ip6 (IPv6) */
        netif->output_ip6 = NETIF_OUTPUT_IP6_FN_EXTERNAL_SLIP_OUTPUT6;

        if (IS_USED(MODULE_SLIPDEV_L2ADDR)) {
            netif->hwaddr_len = (u8_t)netdev->driver->get(netdev, NETOPT_ADDRESS_LONG,
                                                          netif->hwaddr,
                                                          sizeof(netif->hwaddr));
            if (netif->hwaddr_len > sizeof(netif->hwaddr)) {
                res = ERR_IF;
                goto free;
            }

            /* netif_create_ip6_linklocal_address() does weird byte-swapping
             * with full IIDs, so let's do it ourselves */
            ip6_addr_t *addr = ip_2_ip6(&(netif->ip6_addr[0]));
            /* addr->addr is a uint32_t array */
            if (l2util_ipv6_iid_from_addr(dev_type,
                                          netif->hwaddr, netif->hwaddr_len,
                                          (eui64_t *)&addr->addr[2]) < 0) {
                res = ERR_IF;
                goto free;
            }
            /* RIOT-LWIP-BORDER: lwIP call (sets link-local prefix on lwIP's
             * ip6 addr) */
            ipv6_addr_set_link_local_prefix((ipv6_addr_t *)&addr->addr[0]);
#if LWIP_IPV6_SCOPES
        virtwip_ip6_addr_zone_args_t zone = { .ip6 = (bpfptr_t)(uintptr_t)addr,
                                              .netif = (bpfptr_t)(uintptr_t)netif,
                                              .type = IP6_UNICAST };
        int64_t vm_res;
        virtwip_flow_call(VIRTWIP_FN_IP6_ADDR_ASSIGN_ZONE, &zone, sizeof(zone), &vm_res);
#endif
            /* Consider address valid. */
            netif->ip6_addr_state[0] = IP6_ADDR_PREFERRED;
        }
#endif /* LWIP_IPV6 */
        break;
#endif
    default:
        res = ERR_IF;
        goto free;
    }
    netif->flags |= NETIF_FLAG_UP;
    /* Set link state up if link state is unsupported, or if it is up */
    if (netdev->driver->get(netdev, NETOPT_LINK, &enabled, sizeof(enabled)) <= 0 ||
        enabled) {
        netif->flags |= NETIF_FLAG_LINK_UP;
    }
    netif->flags |= NETIF_FLAG_IGMP;
    netif->flags |= NETIF_FLAG_MLD6;
#if LWIP_IPV6_AUTOCONFIG
    netif->ip6_autoconfig_enabled = 1;
#endif
free:
    lwip_netif_dev_release(compat_netif);

    return res;
}

#if (IS_USED(MODULE_NETDEV_NEW_API))
static err_t _common_link_output(lwip_netif_t *compat_netif, iolist_t *iolist)
{
    int res;
    netdev_t *netdev = compat_netif->netdev;
    if (is_netdev_legacy_api(netdev)) {
        lwip_netif_dev_acquire(compat_netif);
        res = netdev->driver->send(netdev, iolist);
        lwip_netif_dev_release(compat_netif);
        return res > 0 ? ERR_OK : ERR_BUF;
    }

    unsigned irq_state;

    /* One transmission at a time, from send() to confirm_send(). The device
     * lock is only held around the driver calls: the bottom half (_isr) needs
     * it to complete the transmission while we wait. */
    mutex_lock(&compat_netif->tx_lock);

    irq_state = irq_disable();
    compat_netif->thread_doing_tx = thread_get_active();
    irq_restore(irq_state);

    lwip_netif_dev_acquire(compat_netif);
    res = netdev->driver->send(netdev, iolist);
    lwip_netif_dev_release(compat_netif);
    if (res < 0) {
        irq_state = irq_disable();
        compat_netif->thread_doing_tx = NULL;
        irq_restore(irq_state);
        mutex_unlock(&compat_netif->tx_lock);
        DEBUG("[lwip_netdev] send() returned %s\n", tiny_strerror(res));
        return ERR_IF;
    }

    /* `res > 0` means transmission already completed according to API contract.
     * ==> only waiting when res == 0 */
    if (res == 0) {
        /* block until TX completion is signaled from IRQ */
        thread_flags_wait_any(THREAD_FLAG_LWIP_TX_DONE);

        irq_state = irq_disable();
        compat_netif->thread_doing_tx = NULL;
        irq_restore(irq_state);

        /* async send */
        lwip_netif_dev_acquire(compat_netif);
        while (-EAGAIN == (res = netdev->driver->confirm_send(netdev, NULL))) {
            /* this should not happen, as the driver really only should emit the
             * TX done event when it is actually done. But better be safe than
             * sorry */
            DEBUG_PUTS("[lwip_netdev] confirm_send() returned -EAGAIN\n");
        }
        lwip_netif_dev_release(compat_netif);
    }

    mutex_unlock(&compat_netif->tx_lock);

    if (res < 0) {
        DEBUG("[lwip_netdev] confirm_send() returned %s\n", tiny_strerror(res));
        return ERR_IF;
    }

    return ERR_OK;
}
#else /* only old API */
static err_t _common_link_output(lwip_netif_t *compat_netif, iolist_t *iolist)
{
    netdev_t *netdev = compat_netif->netdev;
    lwip_netif_dev_acquire(compat_netif);
    int res = netdev->driver->send(netdev, iolist);
    lwip_netif_dev_release(compat_netif);
    return res > 0 ? ERR_OK : ERR_BUF;
}
#endif

/* The link output functions get the frame as an iolist the link output
 * helper built from lwIP's pbuf chain after checking it (helpers.c). */

#ifdef MODULE_NETDEV_ETH
/* RIOT-LWIP-BORDER: lwIP => RIOT | lwIP calls this via netif->linkoutput
 * (registered above) to send an Ethernet frame */
static err_t _eth_link_output(lwip_netif_t *compat_netif, iolist_t *iolist)
{
#if ETH_PAD_SIZE
    /* lwIP puts ETH_PAD_SIZE bytes in front of the Ethernet header */
    if (iolist->iol_len < ETH_PAD_SIZE) {
        return ERR_BUF;
    }
    iolist->iol_base = (char *)iolist->iol_base + ETH_PAD_SIZE;
    iolist->iol_len -= ETH_PAD_SIZE;
#endif
    return _common_link_output(compat_netif, iolist);
}
#endif

#ifdef MODULE_VIRTWIP_SIXLOWPAN
/* RIOT-LWIP-BORDER: lwIP => RIOT | lwIP calls this via netif->linkoutput
 * (registered above) to send an IEEE 802.15.4 frame */
static err_t _ieee802154_link_output(lwip_netif_t *compat_netif, iolist_t *iolist)
{
    /* one pbuf per frame; the FCS is written by the driver */
    if ((iolist->iol_next != NULL) || (iolist->iol_len < IEEE802154_FCS_LEN)) {
        return ERR_BUF;
    }
    iolist->iol_len -= IEEE802154_FCS_LEN;
    return _common_link_output(compat_netif, iolist);
}
#endif

#ifdef MODULE_SLIPDEV_NET
/* RIOT-LWIP-BORDER: lwIP => RIOT | lwIP calls this via netif->linkoutput
 * and, for IP packets, via netif->output / netif->output_ip6 (registered
 * above) to send over SLIP */
static err_t _slip_link_output(lwip_netif_t *compat_netif, iolist_t *iolist)
{
    return _common_link_output(compat_netif, iolist);
}
#endif

/* Reads a frame from the driver and hands it to the VM, which copies it
 * into a pbuf and inputs it in one call (virtwip_rx_input) */
static void _recv_pkt(netdev_t *dev)
{
    lwip_netif_t *compat_netif = dev->context;
    lwip_netif_dev_acquire(compat_netif);
    int len = dev->driver->recv(dev, _tmp_buf, sizeof(_tmp_buf), NULL);
    lwip_netif_dev_release(compat_netif);

    if (len < 0) {
        DEBUG("lwip_netdev: an error occurred while reading the packet\n");
        return;
    }
    assert(((unsigned)len) <= UINT16_MAX);
    virtwip_rx_input_args_t args = {
        .netif = (bpfptr_t)(uintptr_t)compat_netif->vm_netif,
        .buf = (bpfptr_t)(uintptr_t)_tmp_buf,
        .len = (uint32_t)len,
    };
    int64_t res;
    /* RIOT-LWIP-BORDER: lwIP call (pbuf_alloc, pbuf_take, netif->input).
     * The VM frees the pbuf on any error; after a fault it is stopped and
     * nothing frees it (virtwip_vm_fail()). */
    if (virtwip_flow_call_buf(VIRTWIP_FN_RX_INPUT, &args, sizeof(args),
                              _tmp_buf, len, &res) != 0 ||
        (err_t)res != ERR_OK) {   /* no flow slot / no pbuf / tcpip mbox full */
        DEBUG("lwip_netdev: error inputing packet\n");
    }
}

static void _event_cb(netdev_t *dev, netdev_event_t event)
{
    lwip_netif_t *compat_netif = dev->context;
    assert(compat_netif != NULL);

    switch (event) {
    case NETDEV_EVENT_ISR:
        DEBUG_PUTS("[lwip_netdev] NETDEV_EVENT_ISR");
        event_post(&lwip_event_queue, &compat_netif->ev_isr);
        break;
#if (IS_USED(MODULE_NETDEV_NEW_API))
    case NETDEV_EVENT_TX_COMPLETE:
        DEBUG_PUTS("[lwip_netdev] NETDEV_EVENT_TX_COMPLETE");
        {
            unsigned irq_state = irq_disable();
            thread_t *target = compat_netif->thread_doing_tx;
            irq_restore(irq_state);
            if (target) {
                thread_flags_set(target, THREAD_FLAG_LWIP_TX_DONE);
            }
        }
        break;
#endif
    case NETDEV_EVENT_RX_COMPLETE:
        DEBUG_PUTS("[lwip_netdev] NETDEV_EVENT_RX_COMPLETE");
        _recv_pkt(dev);
        break;
    /* Link changes take lwIP's core lock (netifapi), but this runs inside
     * driver->isr() with the device lock held, while TX and netif_add() take
     * the core lock first and the device lock second. Report the change from
     * a separate event, after _isr() released the device lock. A change
     * posted while the event is still queued is merged into it: the handler
     * reports the latest state. */
    case NETDEV_EVENT_LINK_UP:
        DEBUG_PUTS("[lwip_netdev] NETDEV_EVENT_LINK_UP");
        compat_netif->link_up = true;
        event_post(&lwip_event_queue, &compat_netif->ev_link);
        break;
    case NETDEV_EVENT_LINK_DOWN:
        DEBUG_PUTS("[lwip_netdev] NETDEV_EVENT_LINK_DOWN");
        compat_netif->link_up = false;
        event_post(&lwip_event_queue, &compat_netif->ev_link);
        break;
    default:
        break;
    }
}

static void _link_changed(event_t *ev)
{
    lwip_netif_t *compat_netif = container_of(ev, lwip_netif_t, ev_link);
    virtwip_netif_args_t args = { .netif = (bpfptr_t)(uintptr_t)compat_netif->vm_netif };
    int64_t res;

    /* RIOT-LWIP-BORDER: lwIP call | link up also wakes up the DHCP state
     * machine */
    virtwip_flow_call(compat_netif->link_up ? VIRTWIP_FN_NETIFAPI_NETIF_SET_LINK_UP
                                            : VIRTWIP_FN_NETIFAPI_NETIF_SET_LINK_DOWN,
                      &args, sizeof(args), &res);
}

static void _isr(event_t *ev)
{
    lwip_netif_t *compat_netif = container_of(ev, lwip_netif_t, ev_isr);
    netdev_t *dev = compat_netif->netdev;
    /* netdev drivers are not thread-safe: the bottom half must not run while
     * another thread is inside driver->send() (it is preempted there when it
     * has a lower priority than this thread). The driver posts RX/TX events
     * back to the event queue / thread_doing_tx from within isr(). */
    lwip_netif_dev_acquire(compat_netif);
    dev->driver->isr(dev);
    lwip_netif_dev_release(compat_netif);
}

static void *_event_loop(void *arg)
{
    (void)arg;
    /* RX must always be able to enter the VM: use the reserved flow slots */
    virtwip_flow_pool_set_rx_thread(thread_getpid());
    event_queue_claim(&lwip_event_queue);
    event_loop(&lwip_event_queue);

    /* this should never be reached */
    assert(0);
    return NULL;
}

/** @} */
