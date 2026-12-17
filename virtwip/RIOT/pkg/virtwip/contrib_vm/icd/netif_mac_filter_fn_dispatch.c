#include "lwip/netif.h"

/* No registrant exists in this build: the RIOT glue does not install MAC
 * filters (netdev drivers receive all multicast frames lwIP needs). Extend
 * the option enums in lwip/netif.h and add a dispatch case here when one is
 * added. */

#if LWIP_IPV4 && LWIP_IGMP
err_t netif_igmp_mac_filter_fn_dispatch(netif_igmp_mac_filter_fn fn, virtwip_netif_t *netif,
                                        const ip4_addr_t *group,
                                        enum netif_mac_filter_action action)
{
    (void)netif;
    (void)group;
    (void)action;
    switch (fn) {
        default:
            LWIP_ASSERT("ICD ERROR illegal netif_igmp_mac_filter_fn!\n", false);
            return ERR_IF;
    }
}
#endif /* LWIP_IPV4 && LWIP_IGMP */

#if LWIP_IPV6 && LWIP_IPV6_MLD
err_t netif_mld_mac_filter_fn_dispatch(netif_mld_mac_filter_fn fn, virtwip_netif_t *netif,
                                       const ip6_addr_t *group,
                                       enum netif_mac_filter_action action)
{
    (void)netif;
    (void)group;
    (void)action;
    switch (fn) {
        default:
            LWIP_ASSERT("ICD ERROR illegal netif_mld_mac_filter_fn!\n", false);
            return ERR_IF;
    }
}
#endif /* LWIP_IPV6 && LWIP_IPV6_MLD */
