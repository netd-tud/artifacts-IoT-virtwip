#include "lwip/raw.h"

#if LWIP_RAW
u8_t recv_raw(void *arg, raw_pcb_t *pcb, pbuf_t *p, const ip_addr_t *addr);

u8_t raw_recv_fn_dispatch(raw_recv_fn fn, raw_pcb_t *pcb, pbuf_t *p, const ip_addr_t *addr)
{
    switch (fn) {
#if LWIP_NETCONN
        case RAW_RECV_FN_RECV_RAW:
            return recv_raw(pcb->recv_arg, pcb, p, addr);
#endif /* LWIP_NETCONN */
        /* Other raw_recv() users (sockets.c/netdb.c) are compiled out. */
        default:
            LWIP_ASSERT("ICD ERROR illegal raw_recv_fn!\n", false);
            return 0;
    }
}
#endif /* LWIP_RAW */
