/*
 * SPDX-FileCopyrightText: 2016 Freie Universität Berlin
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @author  Martine Lenders <m.lenders@fu-berlin.de>
 */

#include <assert.h>
#include <errno.h>

#include "net/ipv4/addr.h"
#include "net/ipv6/addr.h"
#include "net/sock/udp.h"
#include "timex.h"

#include "lwip/api.h"
#include "lwip/opt.h"
#include "lwip/sock_internal.h"
#include "lwip/sys.h"
#include "lwip/udp.h"

#include "virtwip_glue.h"

#ifdef SOCK_HAS_ASYNC_CTX
#include "net/sock/async/event.h"
#endif

int sock_udp_create(sock_udp_t *sock, const sock_udp_ep_t *local,
                    const sock_udp_ep_t *remote, uint16_t flags)
{
    assert(sock != NULL);
    assert(remote == NULL || remote->port != 0);

    int res;
    struct netconn *tmp = NULL;

    memset(sock, 0, sizeof(*sock));

    if ((res = lwip_sock_create(&tmp, (struct _sock_tl_ep *)local,
                                (struct _sock_tl_ep *)remote, 0, flags,
                                NETCONN_UDP)) == 0) {
        sock->base.conn = tmp;
#if IS_ACTIVE(SOCK_HAS_ASYNC)
        sock->base.async_cb.gen = NULL;
        if (lwip_sock_cb_register(&sock->base) != 0) {
            virtwip_vm_conn_delete(sock->base.conn);    /* RIOT-LWIP-BORDER: lwIP call */
            sock->base.conn = NULL;
            res = -ENOMEM;
        }
#endif
    }

    return res;
}

void sock_udp_close(sock_udp_t *sock)
{
    assert(sock != NULL);
    if (sock->base.conn != NULL) {
#if IS_ACTIVE(SOCK_HAS_ASYNC)
        lwip_sock_cb_unregister(&sock->base);
#endif
        virtwip_vm_conn_delete(sock->base.conn);    /* RIOT-LWIP-BORDER: lwIP call */
        sock->base.conn = NULL;
    }
#ifdef SOCK_HAS_ASYNC_CTX
    sock_event_close(sock_udp_get_async_ctx(sock));
#endif
}

int sock_udp_get_local(sock_udp_t *sock, sock_udp_ep_t *ep)
{
    assert(sock != NULL);
    return (lwip_sock_get_addr(sock->base.conn, (struct _sock_tl_ep *)ep,
                               1)) ? -EADDRNOTAVAIL : 0;
}

int sock_udp_get_remote(sock_udp_t *sock, sock_udp_ep_t *ep)
{
    assert(sock != NULL);
    return (lwip_sock_get_addr(sock->base.conn, (struct _sock_tl_ep *)ep,
                               0)) ? -ENOTCONN : 0;
}

/* Fills remote and aux from a received datagram's addresses. toaddr: NULL
 * without LWIP_NETBUF_RECVINFO. */
static int _recv_ep(sock_udp_t *sock, const ip_addr_t *addr, u16_t port,
                    const ip_addr_t *toaddr, sock_udp_ep_t *remote,
                    sock_udp_aux_rx_t *aux)
{
    (void)sock;
    (void)toaddr;
    if ((remote == NULL) &&
        !((aux != NULL) && IS_USED(MODULE_SOCK_AUX_LOCAL)
                        && IS_ACTIVE(LWIP_NETBUF_RECVINFO))) {
        return 0;
    }

    size_t addr_len = sizeof(ipv4_addr_t);
    int family = AF_INET;

    if (IP_IS_V6(addr)) {
        addr_len = sizeof(ipv6_addr_t);
        family = AF_INET6;
    }
    else if (!IS_ACTIVE(LWIP_IPV4)) {
        return -EPROTO;
    }

    if (remote != NULL) {
        remote->family = family;
#if LWIP_NETBUF_RECVINFO
        remote->netif = lwip_sock_bind_addr_to_netif(toaddr);
#else
        remote->netif = SOCK_ADDR_ANY_NETIF;
#endif
        /* copy address */
        memcpy(&remote->addr, addr, addr_len);
        remote->port = port;
    }
#if IS_USED(MODULE_SOCK_AUX_LOCAL)
    static_assert(IS_ACTIVE(LWIP_NETBUF_RECVINFO),
                  "sock_aux_local depends on LWIP_NETBUF_RECVINFO");

    if ((aux != NULL) && (aux->flags & SOCK_AUX_GET_LOCAL)) {
        aux->flags &= ~(SOCK_AUX_GET_LOCAL);
        aux->local.family = family;
        memcpy(&aux->local.addr, toaddr, addr_len);
        aux->local.port = sock->base.conn->pcb.udp->local_port;
    }
#endif /* MODULE_SOCK_AUX_LOCAL */
    return 0;
}

ssize_t sock_udp_recv_aux(sock_udp_t *sock, void *data, size_t max_len,
                          uint32_t timeout, sock_udp_ep_t *remote,
                          sock_udp_aux_rx_t *aux)
{
    virtwip_netconn_recv_copy_args_t rx;
    int res;

    assert((sock != NULL) && (data != NULL) && (max_len > 0));
    /* one VM call copies the datagram out and deletes the netbuf */
    if ((res = lwip_sock_recv_copy(sock->base.conn, timeout, data, max_len, &rx)) < 0) {
        return res;
    }
    if ((res = _recv_ep(sock, &rx.addr, (u16_t)rx.port, &rx.toaddr, remote, aux)) < 0) {
        return res;
    }
    return (rx.len > max_len) ? -ENOBUFS : (ssize_t)rx.len;
}

ssize_t sock_udp_recv_buf_aux(sock_udp_t *sock, void **data, void **ctx,
                              uint32_t timeout, sock_udp_ep_t *remote,
                              sock_udp_aux_rx_t *aux)
{
    (void)aux;
    struct netbuf *buf;
    int res;

    assert((sock != NULL) && (data != NULL) && (ctx != NULL));
    buf = *ctx;

    if (buf != NULL) {
        virtwip_netbuf_args_t nargs = { .buf = (bpfptr_t)(uintptr_t)buf };
        int64_t res64;
        if (virtwip_flow_call(VIRTWIP_FN_NETBUF_NEXT, &nargs, sizeof(nargs), &res64) == 0 &&
            (s8_t)res64 == -1) {    /* RIOT-LWIP-BORDER: lwIP call */
            *data = NULL;
            virtwip_vm_netbuf_delete(buf);  /* RIOT-LWIP-BORDER: lwIP call */
            *ctx = NULL;
            return 0;
        }
        else {
            *data = buf->ptr->payload;
            return buf->ptr->len;
        }
    }

    if ((res = lwip_sock_recv(sock->base.conn, timeout, &buf)) < 0) {
        return res;
    }

#if LWIP_NETBUF_RECVINFO
    const ip_addr_t *toaddr = &buf->toaddr;
#else
    const ip_addr_t *toaddr = NULL;
#endif
    if ((res = _recv_ep(sock, &buf->addr, buf->port, toaddr, remote, aux)) < 0) {
        virtwip_vm_netbuf_delete(buf);  /* RIOT-LWIP-BORDER: lwIP call */
        return res;
    }

    *data = buf->ptr->payload;
    *ctx = buf;

    return (ssize_t)buf->ptr->len;
}

ssize_t sock_udp_sendv_aux(sock_udp_t *sock, const iolist_t *snips,
                           const sock_udp_ep_t *remote, sock_udp_aux_tx_t *aux)
{
    (void)aux;
    assert((sock != NULL) || (remote != NULL));

    if ((remote != NULL) && (remote->port == 0)) {
        return -EINVAL;
    }

    return lwip_sock_sendv((sock) ? sock->base.conn : NULL, snips, 0,
                           (struct _sock_tl_ep *)remote, NETCONN_UDP);
}

#ifdef SOCK_HAS_ASYNC
void sock_udp_set_cb(sock_udp_t *sock, sock_udp_cb_t cb, void *arg)
{
    sock->base.async_cb_arg = arg;
    sock->base.async_cb.udp = cb;
}

#ifdef SOCK_HAS_ASYNC_CTX
sock_async_ctx_t *sock_udp_get_async_ctx(sock_udp_t *sock)
{
    return &sock->base.async_ctx;
}
#endif  /* SOCK_HAS_ASYNC_CTX */
#endif  /* SOCK_HAS_ASYNC */

/** @} */
