/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @ingroup     pkg_lwip
 * @{
 *
 * @file
 * @brief       Auto initialization for the USB CDC-ECM network interface
 *
 * @author      Anonymous Author(s)
 */

#include "auto_init_utils.h"
#include "lwip/tcpip.h"
#include "usb/usbus/cdc/ecm.h"

#include "lwip_init_devs.h"

#define ENABLE_DEBUG    0
#include "debug.h"

/**
 * @brief   The CDC-ECM device, declared in the USB auto initialization
 */
extern usbus_cdcecm_device_t cdcecm;

extern void cdcecm_netdev_setup(usbus_cdcecm_device_t *cdcecm);

static lwip_netif_t netif;

/* Not one of the Ethernet setup functions lwip_bootstrap() calls: USBUS is
 * initialized after lwIP (AUTO_INIT_PRIO_MOD_USBUS > AUTO_INIT_PRIO_MOD_LWIP),
 * and usbus_cdcecm_init() clears the whole device, including the netdev
 * fields netif_add() sets. So the netif is added afterwards, with lwIP
 * already running: under the core lock, as any netif_add() then. */
static void auto_init_cdcecm(void)
{
    cdcecm_netdev_setup(&cdcecm);
    LOCK_TCPIP_CORE();
    if (lwip_add_ethernet(&netif, &cdcecm.netdev) == NULL) {
        DEBUG("Could not add CDC-ECM device\n");
    }
    UNLOCK_TCPIP_CORE();
}

/* after AUTO_INIT_PRIO_MOD_USBUS (1350), before AUTO_INIT_PRIO_MOD_GNRC_NETIF */
AUTO_INIT(auto_init_cdcecm, 1355);
/** @} */
