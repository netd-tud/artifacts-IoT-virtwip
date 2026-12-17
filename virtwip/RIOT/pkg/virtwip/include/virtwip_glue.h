/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @brief   Shared host glue shims around VM trampoline calls
 */

#ifndef VIRTWIP_GLUE_H
#define VIRTWIP_GLUE_H

#include "lwip/api.h"
#include "lwip/netbuf.h"
#include "lwip/pbuf.h"

#include "flow_pool.h"
#include "virtwip_sync.h"   /* mboxes: a netconn's recvmbox is a handle */

#ifdef __cplusplus
extern "C" {
#endif

static inline void virtwip_vm_pbuf_free(struct pbuf *p)
{
    virtwip_pbuf_p_args_t args = { .p = (bpfptr_t)(uintptr_t)p };
    int64_t res;
    virtwip_flow_call(VIRTWIP_FN_PBUF_FREE, &args, sizeof(args), &res);
}

static inline void virtwip_vm_conn_delete(struct netconn *conn)
{
    virtwip_netconn_args_t args = { .conn = (bpfptr_t)(uintptr_t)conn };
    int64_t res;
    virtwip_flow_call(VIRTWIP_FN_NETCONN_DELETE, &args, sizeof(args), &res);
}

static inline void virtwip_vm_netbuf_delete(struct netbuf *buf)
{
    virtwip_netbuf_args_t args = { .buf = (bpfptr_t)(uintptr_t)buf };
    int64_t res;
    virtwip_flow_call(VIRTWIP_FN_NETBUF_DELETE, &args, sizeof(args), &res);
}

/**
 * @brief   Receives a datagram like lwip_sock_recv(), but copies it to @p data
 *          and deletes the netbuf in the same VM call (sock_udp_recv())
 *
 * @param[out] rx   addresses, port and length of the datagram; a length above
 *                  @p max_len means it did not fit and nothing was copied
 *
 * @return  0 or a negative errno as lwip_sock_recv()
 */
int lwip_sock_recv_copy(struct netconn *conn, uint32_t timeout, void *data,
                        size_t max_len, virtwip_netconn_recv_copy_args_t *rx);

#if LWIP_TCP
static inline err_t virtwip_vm_conn_close(struct netconn *conn)
{
    virtwip_netconn_args_t args = { .conn = (bpfptr_t)(uintptr_t)conn };
    int64_t res;
    if (virtwip_flow_call(VIRTWIP_FN_NETCONN_CLOSE, &args, sizeof(args), &res) != 0) {
        return ERR_MEM;
    }
    return (err_t)res;
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* VIRTWIP_GLUE_H */
/** @} */
