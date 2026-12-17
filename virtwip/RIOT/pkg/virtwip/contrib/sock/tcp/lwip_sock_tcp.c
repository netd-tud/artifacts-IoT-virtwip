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

#include "mutex.h"

#include "net/sock/tcp.h"
#include "time_units.h"

#include "lwip/sock_internal.h"
#include "lwip/api.h"

#include "virtwip_glue.h"
#include "lwip/opt.h"

#ifdef SOCK_HAS_ASYNC_CTX
# include "net/sock/async/event.h"
#endif

#define ENABLE_DEBUG 0
#include "debug.h"

static inline void _tcp_sock_init(sock_tcp_t *sock, struct netconn *conn,
                                  sock_tcp_queue_t *queue)
{
    mutex_init(&sock->mutex);
    mutex_lock(&sock->mutex);
    sock->base.conn = conn;
#if IS_ACTIVE(SOCK_HAS_ASYNC)
    /* without a free handle the sock just gets no async events */
    lwip_sock_cb_register(&sock->base);
#endif
    sock->queue = queue;
    sock->last_buf = NULL;
    sock->last_offset = 0;
    mutex_unlock(&sock->mutex);
}

int sock_tcp_connect(sock_tcp_t *sock, const sock_tcp_ep_t *remote,
                     uint16_t local_port, uint16_t flags)
{
    assert(sock != NULL);
    assert((remote != NULL) && (remote->port != 0));

    int res;
    struct netconn *tmp = NULL;
    struct _sock_tl_ep local = { .family = remote->family,
                                 .netif = remote->netif,
                                 .port = local_port };

    if ((res = lwip_sock_create(&tmp, &local, (struct _sock_tl_ep *)remote, 0,
                                flags, NETCONN_TCP)) == 0) {
        _tcp_sock_init(sock, tmp, NULL);
    }

    return res;
}

int sock_tcp_listen(sock_tcp_queue_t *queue, const sock_tcp_ep_t *local,
                    sock_tcp_t *queue_array, unsigned queue_len,
                    uint16_t flags)
{
    assert(queue != NULL);
    assert((local != NULL) && (local->port != 0));
    assert((queue_array != NULL) && (queue_len != 0));

    int res;
    struct netconn *tmp = NULL;

    if (queue_len > USHRT_MAX) {
        return -EFAULT;
    }

    if ((res = lwip_sock_create(&tmp, (struct _sock_tl_ep *)local, NULL, 0,
                                flags, NETCONN_TCP)) < 0) {
        return res;
    }

    assert(tmp != NULL); /* just in case lwIP is trolling */
    mutex_init(&queue->mutex);
    mutex_lock(&queue->mutex);
    queue->base.conn = tmp;
#if IS_ACTIVE(SOCK_HAS_ASYNC)
    /* without a free handle the queue just gets no async events */
    lwip_sock_cb_register(&queue->base);
#endif
    queue->array = queue_array;
    queue->len = queue_len;
    queue->used = 0;
    memset(queue->array, 0, sizeof(sock_tcp_t) * queue_len);
    mutex_unlock(&queue->mutex);

    /* RIOT-LWIP-BORDER: lwIP call (puts netconn into listen state) */
    virtwip_netconn_listen_args_t largs = { .conn = (bpfptr_t)(uintptr_t)queue->base.conn,
                                            .backlog = queue->len };
    int64_t res64;
    err_t lerr;
    if (virtwip_flow_call(VIRTWIP_FN_NETCONN_LISTEN_WITH_BACKLOG, &largs, sizeof(largs), &res64) != 0) {
        lerr = ERR_MEM;
    }
    else {
        lerr = (err_t)res64;
    }
    switch (lerr) {
    case ERR_OK:
        break;
    case ERR_MEM:
        return -ENOMEM;
    case ERR_USE:
        return -EADDRINUSE;
    case ERR_VAL:
        return -EINVAL;
    default:
        assert(false); /* should not happen since queue->base.conn is not
                        * closed and we have a TCP conn */
        break;
    }

    return 0;
}

void sock_tcp_disconnect(sock_tcp_t *sock)
{
    assert(sock != NULL);
    mutex_lock(&sock->mutex);

    if (sock->base.conn != NULL) {
#if IS_ACTIVE(SOCK_HAS_ASYNC)
        lwip_sock_cb_unregister(&sock->base);
#endif
        virtwip_vm_conn_close(sock->base.conn); /* RIOT-LWIP-BORDER: lwIP call */
        virtwip_vm_conn_delete(sock->base.conn);    /* RIOT-LWIP-BORDER: lwIP call */
        sock->base.conn = NULL;
        /* if sock came from a sock_tcp_queue_t: since sock is a pointer in it's
         * array it is also deleted from there, but we need to decrement the used
         * counter */
        if (sock->queue != NULL) {
            assert(sock->queue->used > 0);
            sock->queue->used--;
            sock->queue = NULL;
        }
    }

#ifdef SOCK_HAS_ASYNC_CTX
    sock_event_close(sock_tcp_get_async_ctx(sock));
#endif

    mutex_unlock(&sock->mutex);
    memset(&sock->mutex, 0, sizeof(mutex_t));
}

void sock_tcp_stop_listen(sock_tcp_queue_t *queue)
{
    assert(queue != NULL);
    mutex_lock(&queue->mutex);

    if (queue->base.conn != NULL) {
#if IS_ACTIVE(SOCK_HAS_ASYNC)
        lwip_sock_cb_unregister(&queue->base);
#endif
        virtwip_vm_conn_close(queue->base.conn);    /* RIOT-LWIP-BORDER: lwIP call */
        virtwip_vm_conn_delete(queue->base.conn);   /* RIOT-LWIP-BORDER: lwIP call */
        queue->base.conn = NULL;
        /* sever connections established through this queue */
        for (unsigned i = 0; i < queue->len; i++) {
            sock_tcp_disconnect(&queue->array[i]);
        }
        queue->array = NULL;
        queue->len = 0;
        queue->used = 0;
    }

    mutex_unlock(&queue->mutex);
    memset(&queue->mutex, 0, sizeof(mutex_t));
}

int sock_tcp_get_local(sock_tcp_t *sock, sock_tcp_ep_t *ep)
{
    int res = 0;
    assert(sock != NULL);
    mutex_lock(&sock->mutex);

    if ((sock->base.conn == NULL) || lwip_sock_get_addr(sock->base.conn,
                                                   (struct _sock_tl_ep *)ep,
                                                   1)) {
        res = -EADDRNOTAVAIL;
    }
    mutex_unlock(&sock->mutex);

    return res;
}

int sock_tcp_get_remote(sock_tcp_t *sock, sock_tcp_ep_t *ep)
{
    int res = 0;
    assert(sock != NULL);
    mutex_lock(&sock->mutex);

    if ((sock->base.conn == NULL) || lwip_sock_get_addr(sock->base.conn,
                                                   (struct _sock_tl_ep *)ep,
                                                   0)) {
        res = -ENOTCONN;
    }

    mutex_unlock(&sock->mutex);

    return res;
}

int sock_tcp_queue_get_local(sock_tcp_queue_t *queue, sock_tcp_ep_t *ep)
{
    int res = 0;

    assert(queue != NULL);
    mutex_lock(&queue->mutex);

    if ((queue->base.conn == NULL) || lwip_sock_get_addr(queue->base.conn,
                                                    (struct _sock_tl_ep *)ep,
                                                    1)) {
        res = -EADDRNOTAVAIL;
    }

    mutex_unlock(&queue->mutex);

    return res;
}

int sock_tcp_accept(sock_tcp_queue_t *queue, sock_tcp_t **sock,
                    uint32_t timeout)
{
    struct netconn *tmp = NULL;
    int res = 0;

    assert((queue != NULL) && (sock != NULL));

    if (queue->base.conn == NULL) {
        return -EINVAL;
    }

    if (timeout == 0) {
        if (!mutex_trylock(&queue->mutex)) {
            return -EAGAIN;
        }
    }
    else if (timeout != 0) {
        mutex_lock(&queue->mutex);
    }

    if (queue->used < queue->len) {
#if LWIP_SO_RCVTIMEO
        if ((timeout != 0) && (timeout != SOCK_NO_TIMEOUT)) {
            netconn_set_recvtimeout(queue->base.conn, lwip_sock_timeout_ms(timeout));   /* RIOT-LWIP-BORDER: lwIP call */
        }
        else
#endif
        if ((timeout == 0) && !virtwip_mbox_avail(queue->base.conn->acceptmbox)) {
            mutex_unlock(&queue->mutex);
            return -EAGAIN;
        }

        /* RIOT-LWIP-BORDER: lwIP call (blocks on accept mbox) */
        virtwip_netconn_recv_args_t aargs = { .conn = (bpfptr_t)(uintptr_t)queue->base.conn };
        int64_t res64;
        err_t aerr;
        if (virtwip_flow_call(VIRTWIP_FN_NETCONN_ACCEPT, &aargs, sizeof(aargs), &res64) != 0) {
            aerr = ERR_MEM;
        }
        else {
            aerr = (err_t)res64;
        }
        tmp = (struct netconn *)(uintptr_t)aargs.buf;
        switch (aerr) {
        case ERR_OK:
            for (unsigned short i = 0; i < queue->len; i++) {
                sock_tcp_t *s = &queue->array[i];
                if (s->base.conn == NULL) {
                    _tcp_sock_init(s, tmp, queue);
                    queue->used++;
                    assert(queue->used > 0);
                    *sock = s;
                    break;
                }
            }
            break;
        case ERR_ABRT:
            res = -ECONNABORTED;
            break;
        case ERR_MEM:
            res = -ENOMEM;
            break;
#if LWIP_SO_RCVTIMEO
        case ERR_TIMEOUT:
            res = -ETIMEDOUT;
            break;
#endif
        default:
            assert(false);
            res = -1;
            break;
        }
    }
    else {
        while (virtwip_mbox_avail(queue->base.conn->acceptmbox)) {
            /* close connections potentially accepted by lwIP */
            virtwip_netconn_recv_args_t aargs = { .conn = (bpfptr_t)(uintptr_t)queue->base.conn };
            int64_t res64;
            if (virtwip_flow_call(VIRTWIP_FN_NETCONN_ACCEPT, &aargs, sizeof(aargs), &res64) == 0 &&
                (err_t)res64 == ERR_OK) {   /* RIOT-LWIP-BORDER: lwIP call */
                struct netconn *tmp = (struct netconn *)(uintptr_t)aargs.buf;
                virtwip_vm_conn_close(tmp); /* RIOT-LWIP-BORDER: lwIP call */
                virtwip_vm_conn_delete(tmp);    /* RIOT-LWIP-BORDER: lwIP call */
            }
        }
        res = -ENOMEM;
    }
#if LWIP_SO_RCVTIMEO
    netconn_set_recvtimeout(queue->base.conn, 0);   /* RIOT-LWIP-BORDER: lwIP call */
#endif
#if IS_ACTIVE(SOCK_HAS_ASYNC)
    if (queue->base.async_cb.gen &&
        virtwip_mbox_avail(queue->base.conn->acceptmbox)) {
        queue->base.async_cb.gen(&queue->base, SOCK_ASYNC_CONN_RECV,
                                 queue->base.async_cb_arg);
    }
#endif
    mutex_unlock(&queue->mutex);

    return res;
}

ssize_t sock_tcp_read(sock_tcp_t *sock, void *data, size_t max_len,
                      uint32_t timeout)
{
    DEBUG("sock_tcp_read(sock, data, max_len=%u, timeout=%" PRIu32 ")\n",
          (unsigned)max_len, timeout);

    struct pbuf *buf;
    ssize_t recvd = 0;
    ssize_t res = 0;

    assert((sock != NULL) && (data != NULL) && (max_len > 0));

    ssize_t recv_left = (max_len <= SSIZE_MAX) ? (ssize_t)max_len : SSIZE_MAX;

    if (sock->base.conn == NULL) {
        return -ENOTCONN;
    }
    if (timeout == 0) {
        if (!mutex_trylock(&sock->mutex)) {
            return -EAGAIN;
        }
    }
    else {
        mutex_lock(&sock->mutex);
    }

#if LWIP_SO_RCVTIMEO
    if ((timeout != 0) && (timeout != SOCK_NO_TIMEOUT)) {
        netconn_set_recvtimeout(sock->base.conn, lwip_sock_timeout_ms(timeout));    /* RIOT-LWIP-BORDER: lwIP call */
    }
    else
#endif

    if ((timeout == 0) && !virtwip_mbox_avail(sock->base.conn->recvmbox)) {
        mutex_unlock(&sock->mutex);
        DEBUG_PUTS("sock_tcp_read(): -EAGAIN");
        return -EAGAIN;
    }

    while (recv_left > 0) {
        uint16_t copylen, buf_len;
        if (sock->last_buf != NULL) {
            buf = sock->last_buf;
        }
        else {
            err_t err;
            int64_t res64;
            virtwip_netconn_recv_args_t rargs = { .conn = (bpfptr_t)(uintptr_t)sock->base.conn };
            if (virtwip_flow_call(VIRTWIP_FN_NETCONN_RECV_TCP_PBUF, &rargs, sizeof(rargs), &res64) != 0) {
                err = ERR_MEM;
            }
            else {
                err = (err_t)res64;
            }
            buf = (struct pbuf *)(uintptr_t)rargs.buf;
            if (err < 0) { /* RIOT-LWIP-BORDER: lwIP call (blocks on netconn) */
                DEBUG("sock_tcp_read(): %d", (int)err);
                switch (err) {
                case ERR_ABRT:
                    res = -ECONNABORTED;
                    break;
                case ERR_CONN:
                    res = -EADDRNOTAVAIL;
                    break;
                case ERR_RST:
                case ERR_CLSD:
                    res = -ECONNRESET;
                    break;
                case ERR_MEM:
                    res = -ENOMEM;
                    break;
#if LWIP_SO_RCVTIMEO
                case ERR_TIMEOUT:
                    res = -ETIMEDOUT;
                    break;
#endif
                default:
                    /* no applicable error */
                    res = -1;
                    break;
                }
                break;
            }
            sock->last_buf = buf;
        }
        buf_len = buf->tot_len - sock->last_offset;
        copylen = (buf_len > recv_left) ? (uint16_t)recv_left : buf_len;
        virtwip_pbuf_copy_partial_args_t cpargs = { .p = (bpfptr_t)(uintptr_t)buf,
                                                    .buf = (bpfptr_t)(uintptr_t)((uint8_t *)data + recvd),
                                                    .len = copylen, .offset = sock->last_offset };
        int64_t cpres;
        virtwip_flow_call_buf(VIRTWIP_FN_PBUF_COPY_PARTIAL, &cpargs, sizeof(cpargs),
                              (uint8_t *)data + recvd, copylen, &cpres);  /* RIOT-LWIP-BORDER: lwIP call */
        recvd += copylen;
        recv_left -= copylen; /* should be 0 at minimum due to copylen setting above */

        if (recv_left == 0) {
            res = recvd;   /* in case recvd == 0 */
        }

        /* post-process buf */
        if (buf_len > copylen) {
            /* there is still data in the buffer */
            sock->last_buf = buf;
            sock->last_offset += copylen;
        }
        else {
            sock->last_buf = NULL;
            sock->last_offset = 0;
            virtwip_vm_pbuf_free(buf);  /* RIOT-LWIP-BORDER: lwIP call */
            /* Exit the loop only when there's no more data available in the
             * connection. This allows to copy more data in a single read if
             * available. */
            if (!virtwip_mbox_avail(sock->base.conn->recvmbox)) {
                break;
            }
        }
    }

    if (recvd > 0) {
        res = recvd;   /* we received data so return it */
    }

    /* unset flags */
#if LWIP_SO_RCVTIMEO
    netconn_set_recvtimeout(sock->base.conn, 0);    /* RIOT-LWIP-BORDER: lwIP call */
#endif
    netconn_set_nonblocking(sock->base.conn, false);    /* RIOT-LWIP-BORDER: lwIP call */
    mutex_unlock(&sock->mutex);

    DEBUG("sock_tcp_read(): %d\n", (int)res);
    if (ENABLE_DEBUG && (res > 0)) {
        DEBUG(" ");
        unsigned bytes_to_print = (res > 8) ? 8 : res;
        for (unsigned i = 0; i < bytes_to_print; i++) {
            DEBUG(" %02X", (unsigned)((uint8_t *)data)[i]);
        }
        DEBUG_PUTS((res > 8) ? "..." : "");
    }

    return res;
}

ssize_t sock_tcp_write(sock_tcp_t *sock, const void *data, size_t len)
{
    struct netconn *conn;
    int res = 0;

    DEBUG("sock_tcp_write(sock, data, %u)\n", (unsigned)len);
    if (ENABLE_DEBUG) {
        DEBUG(" ");
        unsigned bytes_to_print = (len > 8) ? 8 : len;
        for (unsigned i = 0; i < bytes_to_print; i++) {
            DEBUG(" %02X", (unsigned)((uint8_t *)data)[i]);
        }
        DEBUG_PUTS((len > 8) ? "..." : "");
    }

    assert(sock != NULL);
    assert((len == 0) || (data != NULL)); /* (len != 0) => (data != NULL) */
    mutex_lock(&sock->mutex);

    if (sock->base.conn == NULL) {
        mutex_unlock(&sock->mutex);
        return -ENOTCONN;
    }

    conn = sock->base.conn;
    mutex_unlock(&sock->mutex); /* we won't change anything to sock here
                                   (lwip_sock_send neither, since it remote is
                                   NULL) so we can leave the mutex */
    res = lwip_sock_send(conn, data, len, 0, NULL, NETCONN_TCP);

    DEBUG("sock_tcp_write(): %d\n", (int)res);

    return res;
}

#ifdef SOCK_HAS_ASYNC
void sock_tcp_set_cb(sock_tcp_t *sock, sock_tcp_cb_t cb, void *arg)
{
    sock->base.async_cb_arg = arg;
    sock->base.async_cb.tcp = cb;
}

void sock_tcp_queue_set_cb(sock_tcp_queue_t *queue, sock_tcp_queue_cb_t cb,
                           void *arg)
{
    queue->base.async_cb_arg = arg;
    queue->base.async_cb.tcp_queue = cb;
}

#ifdef SOCK_HAS_ASYNC_CTX
sock_async_ctx_t *sock_tcp_get_async_ctx(sock_tcp_t *sock)
{
    return &sock->base.async_ctx;
}

sock_async_ctx_t *sock_tcp_queue_get_async_ctx(sock_tcp_queue_t *queue)
{
    return &queue->base.async_ctx;
}
#endif  /* SOCK_HAS_ASYNC_CTX */
#endif  /* SOCK_HAS_ASYNC */

/** @} */
