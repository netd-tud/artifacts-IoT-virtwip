#include "lwip/netif.h"
#include "lwip/etharp.h"

/* netif->output (and this dispatcher) only exists with IPv4 */
#if LWIP_IPV4

#if VIRTWIP_SLIPDEV
static err_t (*bpf_call_slip_output4)(virtwip_netif_t *, pbuf_t *, const ip4_addr_t *) = (void *) BPF_FUNC_CALL_SLIP_OUTPUT4;
#endif /* VIRTWIP_SLIPDEV */
err_t netif_null_output_ip4(virtwip_netif_t *netif, pbuf_t *p, const ip4_addr_t *ipaddr);
#if VIRTWIP_ENABLE_SLIPIF
err_t slipif_output_v4(virtwip_netif_t *netif, pbuf_t *p, const ip4_addr_t *ipaddr);
#endif /* VIRTWIP_ENABLE_SLIPIF */

err_t netif_output_fn_dispatch(netif_output_fn fn, virtwip_netif_t *netif, pbuf_t *p, const ip4_addr_t *ipaddr)
{
    switch (fn) {
#if LWIP_ARP
        case NETIF_OUTPUT_FN_ETHARP_OUTPUT:
            return etharp_output(netif, p, ipaddr);
#endif /* LWIP_ARP */
#if VIRTWIP_ENABLE_SLIPIF
        case NETIF_OUTPUT_FN_SLIP_OUTPUT_V4:
            return slipif_output_v4(netif, p, ipaddr);
#endif /* VIRTWIP_ENABLE_SLIPIF */
        case NETIF_OUTPUT_FN_NULL_OUTPUT_IP4:
            return netif_null_output_ip4(netif, p, ipaddr);
#if VIRTWIP_SLIPDEV
        case NETIF_OUTPUT_FN_EXTERNAL_SLIP_OUTPUT4:
            return bpf_call_slip_output4(netif, p, ipaddr);
#endif /* VIRTWIP_SLIPDEV */
        /* NETIF_OUTPUT_FN_LOOP_OUTPUT_IPV4 is reserved (loopback support is
         * disabled in this build); falls through to the abort below. */
        default:
            LWIP_ASSERT("ICD ERROR illegal netif_output_fn!\n", false);
            return 0;
    }
}

#endif /* LWIP_IPV4 */
