/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 * @file
 * @brief   VM entry points the host calls (contrib_vm/entry_points.c)
 *
 * virtwip_flow_pool_init() looks every name up once and keeps the result in
 * a table, so a flow call costs no search. An entry the image lacks (e.g.
 * compiled out with LWIP_TCP=0) stays unresolved; calling it fails with
 * -EIO and logs its name.
 */

#ifndef VIRTWIP_ENTRIES_H
#define VIRTWIP_ENTRIES_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   All VM entry points: ENTRY(id, VM function name)
 *
 * To add one, add a line here and call it with
 * virtwip_flow_call(VIRTWIP_FN_<id>, ...).
 */
#define VIRTWIP_ENTRIES(ENTRY) \
    ENTRY(DHCP_START_ALL,                   virtwip_dhcp_start_all) \
    ENTRY(IP6_ADDR_ASSIGN_ZONE,             virtwip_ip6_addr_assign_zone) \
    ENTRY(LAYOUT_INFO,                      virtwip_layout_info) \
    ENTRY(LOWPAN6_IF_INIT,                  virtwip_lowpan6_if_init) \
    ENTRY(LOWPAN6_SET_PAN_ID,               virtwip_lowpan6_set_pan_id) \
    ENTRY(NETBUF_DELETE,                    virtwip_netbuf_delete) \
    ENTRY(NETBUF_NEXT,                      virtwip_netbuf_next) \
    ENTRY(NETCONN_ACCEPT,                   virtwip_netconn_accept) \
    ENTRY(NETCONN_BIND,                     virtwip_netconn_bind) \
    ENTRY(NETCONN_CLOSE,                    virtwip_netconn_close) \
    ENTRY(NETCONN_CONNECT,                  virtwip_netconn_connect) \
    ENTRY(NETCONN_DELETE,                   virtwip_netconn_delete) \
    ENTRY(NETCONN_GETADDR,                  virtwip_netconn_getaddr) \
    ENTRY(NETCONN_LISTEN_WITH_BACKLOG,      virtwip_netconn_listen_with_backlog) \
    ENTRY(NETCONN_NEW,                      virtwip_netconn_new) \
    ENTRY(NETCONN_RECV_ABORT,               virtwip_netconn_recv_abort) \
    ENTRY(NETCONN_RECV_COPY,                virtwip_netconn_recv_copy) \
    ENTRY(NETCONN_RECV_FINISH,              virtwip_netconn_recv_finish) \
    ENTRY(NETCONN_RECV_PREPARE,             virtwip_netconn_recv_prepare) \
    ENTRY(NETCONN_RECV_TCP_PBUF,            virtwip_netconn_recv_tcp_pbuf) \
    ENTRY(NETIF_ADD_NOADDR,                 virtwip_netif_add_noaddr) \
    ENTRY(NETIF_CREATE_IP6_LINKLOCAL_ADDRESS, virtwip_netif_create_ip6_linklocal_address) \
    ENTRY(NETIF_SET_DEFAULT,                virtwip_netif_set_default) \
    ENTRY(NETIF_SET_IPV4,                   virtwip_netif_set_ipv4) \
    ENTRY(NETIF_TABLE,                      virtwip_netif_table) \
    ENTRY(NETIFAPI_NETIF_SET_LINK_DOWN,     virtwip_netifapi_netif_set_link_down) \
    ENTRY(NETIFAPI_NETIF_SET_LINK_UP,       virtwip_netifapi_netif_set_link_up) \
    ENTRY(PBUF_COPY_PARTIAL,                virtwip_pbuf_copy_partial) \
    ENTRY(PBUF_FREE,                        virtwip_pbuf_free) \
    ENTRY(RX_INPUT,                         virtwip_rx_input) \
    ENTRY(SOCK_ADDR_ON_NETIF,               virtwip_sock_addr_on_netif) \
    ENTRY(SOCK_BIND_ADDR_TO_NETIF,          virtwip_sock_bind_addr_to_netif) \
    ENTRY(SOCK_NETIF_TO_BIND_ADDR,          virtwip_sock_netif_to_bind_addr) \
    ENTRY(SOCK_SEND,                        virtwip_sock_send) \
    ENTRY(TCPIP_INIT,                       virtwip_tcpip_init)

/** @cond INTERNAL */
#define VIRTWIP_ENTRY_ID(id, name)  VIRTWIP_FN_ ## id,
/** @endcond */

/**
 * @brief   A VM entry point, index into the table of resolved entries
 */
typedef enum {
    VIRTWIP_ENTRIES(VIRTWIP_ENTRY_ID)
    VIRTWIP_FN_NUMOF,   /**< number of entry points */
} virtwip_fn_t;

#ifdef __cplusplus
}
#endif

#endif /* VIRTWIP_ENTRIES_H */
/** @} */
