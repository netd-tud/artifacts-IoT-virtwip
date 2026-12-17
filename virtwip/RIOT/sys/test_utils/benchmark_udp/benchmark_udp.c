/*
 * Copyright (C) 2021 ML!PA Consulting GmbH
 *
 * This file is subject to the terms and conditions of the GNU Lesser General
 * Public License v2.1. See the file LICENSE in the top level directory for
 * more details.
 */

/**
 * @ingroup     test_utils_benchmark_udp
 * @{
 *
 * @file
 *
 * @author      Benjamin Valentin <benjamin.valentin@ml-pa.com>
 */

#include <stdbool.h>
#include <stdio.h>

#include "macros/utils.h"
#include "mutex.h"
#include "net/sock/udp.h"
#include "net/utils.h"
#include "sema_inv.h"
#include "test_utils/benchmark_udp.h"
#include "timex.h"
#include "ztimer.h"

#define ENABLE_DEBUG 0
#include "debug.h"

/**
 * @brief   Minimum receive timeout in µs
 *
 * The receiver waits up to two send intervals for a reply, but at least this
 * long: with a (near) zero interval (`-i 0`, maximum throughput) it would poll
 * the socket otherwise and starve the sender. The timeout only delays
 * `bench_udp stop` when no packets arrive.
 */
#ifndef BENCH_RECV_TIMEOUT_MIN_US
#  define BENCH_RECV_TIMEOUT_MIN_US (100U * US_PER_MS)
#endif

/**
 * @brief   Errors in a row after which the benchmark stops
 *
 * A send or receive error (but a receive timeout) counts, a successful send
 * or receive starts the count again. A stack that fails every call (e.g. one
 * that stopped after a fault) would keep both threads busy otherwise, so the
 * benchmark stops and prints "bench_udp: stopped after ... errors".
 */
#ifndef BENCH_MAX_ERRORS_IN_A_ROW
#  define BENCH_MAX_ERRORS_IN_A_ROW (100U)
#endif

#ifndef RECORD_CACHE_SIZE
#  define RECORD_CACHE_SIZE (4)
#endif

static sock_udp_t sock;
/* ping-pong: the most to wait for an echo; interval mode: the interval */
static uint32_t delay_us = US_PER_SEC;
static bool interval_mode;              /* BENCH_FLAG_INTERVAL of the configuration */
static volatile bool schedule_restart;  /* new configuration: interval starts now */
static uint16_t payload_size = 32;

/* Ping-pong: the sender waits on `echo_wait` (locked) until the receiver
 * unlocks it, for the echo of ping `awaited_seq_no` (while `awaiting`) or a
 * new configuration. Changed with interrupts disabled. */
static mutex_t echo_wait = MUTEX_INIT_LOCKED;
static bool awaiting;
static uint32_t awaited_seq_no;

static char send_thread_stack[THREAD_STACKSIZE_DEFAULT];
static char listen_thread_stack[THREAD_STACKSIZE_DEFAULT];

static uint8_t buf_tx[BENCH_PAYLOAD_SIZE_MAX + sizeof(benchmark_msg_ping_t)];
static benchmark_msg_ping_t *ping = (void *)buf_tx;

static bool running;
static bool failed;
static sema_inv_t thread_sync;

struct {
    uint32_t seq_no;
    uint32_t time_tx_us;
} record_tx[RECORD_CACHE_SIZE];

static uint32_t _get_rtt(uint32_t seq_num, uint32_t prev)
{
    uint32_t idx = seq_num % RECORD_CACHE_SIZE;

    if (record_tx[idx].seq_no == seq_num) {
        return ztimer_now(ZTIMER_USEC) - record_tx[idx].time_tx_us;
    }

    return prev;
}

static void _put_rtt(uint32_t seq_num)
{
    uint32_t now = ztimer_now(ZTIMER_USEC);
    uint32_t idx = seq_num % RECORD_CACHE_SIZE;

    record_tx[idx].seq_no = seq_num;
    record_tx[idx].time_tx_us = now;
}

/* Count an error of the calling thread (errors: its errors in a row). At the
 * limit both threads end, `bench_udp stop` still has to be called. */
static void _error(unsigned *errors)
{
    if ((++(*errors) >= BENCH_MAX_ERRORS_IN_A_ROW) && !failed) {
        failed = true;
        printf("bench_udp: stopped after %u errors in a row\n", *errors);
    }
}

static void *_listen_thread(void *ctx)
{
    (void)ctx;

    static uint8_t buf[BENCH_PAYLOAD_SIZE_MAX + sizeof(benchmark_msg_ping_t)];
    benchmark_msg_cmd_t *cmd = (void *)buf;
    unsigned errors = 0;

    DEBUG_PUTS("bench_udp: listen thread start");

    while (running && !failed) {
        ssize_t res;

        res = sock_udp_recv(&sock, buf, sizeof(buf),
                             MAX(2 * delay_us, BENCH_RECV_TIMEOUT_MIN_US), NULL);
        if (res < 0) {
            if (res != -ETIMEDOUT) {
                printf("Error receiving message: %" PRIdSIZE "\n", res);
                _error(&errors);
            }
            continue;
        }
        errors = 0;

        unsigned state = irq_disable();
        if (cmd->flags & BENCH_FLAG_CMD_PKT) {
            ping->seq_no  = 0;
            ping->replies = 0;
            ping->flags   = cmd->flags & BENCH_MASK_COOKIE;
            delay_us      = cmd->delay_us;
            interval_mode = cmd->flags & BENCH_FLAG_INTERVAL;
            schedule_restart = true;
            payload_size  = MIN(cmd->payload_len, BENCH_PAYLOAD_SIZE_MAX);
            if (awaiting) {  /* the waiting ping is answered: start anew */
                awaiting = false;
                mutex_unlock(&echo_wait);
            }
        } else {
            benchmark_msg_ping_t *pong = (void *)buf;

            ping->replies++;
            ping->rtt_last = _get_rtt(pong->seq_no, ping->rtt_last);
            /* only after the RTT is recorded: the next ping reports it */
            if (awaiting && pong->seq_no == awaited_seq_no) {
                awaiting = false;
                mutex_unlock(&echo_wait);
            }
        }
        irq_restore(state);
    }

    DEBUG_PUTS("bench_udp: listen thread terminates");
    sema_inv_post(&thread_sync);

    return NULL;
}

/* Interval mode: sleep until the next start, `next` is the current one. A
 * start that has already passed is skipped: the schedule restarts now. */
static void _wait_for_next_start(uint32_t *next)
{
    *next += delay_us;
    uint32_t now = ztimer_now(ZTIMER_USEC);
    if ((int32_t)(*next - now) > 0) {
        ztimer_sleep(ZTIMER_USEC, *next - now);
    }
    else {
        *next = now;
    }
}

/* Ping-pong: wait until the echo of the ping just sent arrived (or a new
 * configuration), at most delay_us; 0 does not wait. The ping is lost to the
 * benchmark after the timeout, the next one is sent anyway. */
static void _wait_for_echo(void)
{
    if (delay_us > 0) {
        ztimer_mutex_lock_timeout(ZTIMER_USEC, &echo_wait, delay_us);
    }
    unsigned state = irq_disable();
    awaiting = false;
    /* locked again also after a timeout the receiver unlocked it right after */
    mutex_trylock(&echo_wait);
    irq_restore(state);
}

static void *_send_thread(void *ctx)
{
    sock_udp_ep_t remote = *(sock_udp_ep_t*)ctx;
    unsigned errors = 0;
    uint32_t next = 0;  /* interval mode: start of the current send */

    DEBUG_PUTS("sending thread start");
    ztimer_acquire(ZTIMER_USEC);

    while (running && !failed) {
        if (schedule_restart) {
            schedule_restart = false;
            next = ztimer_now(ZTIMER_USEC);
        }
        _put_rtt(ping->seq_no);
        if (!interval_mode) {
            /* before the send: the receive thread runs at a higher priority
             * and may take the echo before the send returns */
            unsigned state = irq_disable();
            awaited_seq_no = ping->seq_no;
            awaiting = true;
            irq_restore(state);
        }

        if (sock_udp_send(&sock, ping, sizeof(*ping) + payload_size, &remote) < 0) {
            puts("Error sending message");
            _error(&errors);
            if (!interval_mode) {
                unsigned state = irq_disable();
                awaiting = false;
                irq_restore(state);
                continue;  /* ping-pong: no echo to wait for, try again */
            }
        } else {
            errors = 0;
            unsigned state = irq_disable();
            ping->seq_no++;
            irq_restore(state);
        }

        if (interval_mode) {
            _wait_for_next_start(&next);
        }
        else {
            _wait_for_echo();
        }
    }

    ztimer_release(ZTIMER_USEC);
    DEBUG_PUTS("bench_udp: sending thread terminates");
    sema_inv_post(&thread_sync);

    return NULL;
}

#ifdef SOCK_HAS_IPV4
/* a literal IPv4 address: only digits and dots */
static bool _is_ipv4_addr(const char *addr)
{
    if (*addr == '\0') {
        return false;
    }
    for (; *addr; addr++) {
        if ((*addr < '0' || *addr > '9') && *addr != '.') {
            return false;
        }
    }
    return true;
}
#endif

/* IPv4 for a literal IPv4 address, IPv6 (address or host name) otherwise */
static int _resolve(sock_udp_ep_t *remote, const char *server)
{
#ifdef SOCK_HAS_IPV4
    if (_is_ipv4_addr(server)) {
        remote->family = AF_INET;
        remote->netif = SOCK_ADDR_ANY_NETIF;
        return netutils_get_ipv4((ipv4_addr_t *)&remote->addr.ipv4, server);
    }
#endif
#ifdef SOCK_HAS_IPV6
    netif_t *netif;

    remote->family = AF_INET6;
    if (netutils_get_ipv6((ipv6_addr_t *)&remote->addr.ipv6, &netif, server) < 0) {
        return -1;
    }
    remote->netif = netif ? netif_get_id(netif) : SOCK_ADDR_ANY_NETIF;
    return 0;
#else
    return -1;
#endif
}

int benchmark_udp_start(const char *server, uint16_t port)
{
    sock_udp_ep_t remote = { .port = port };

    /* stop threads first */
    benchmark_udp_stop();

    if (_resolve(&remote, server) < 0) {
        puts("can't resolve remote address");
        return 1;
    }

    /* the local endpoint must use the same address family as the server */
    sock_udp_ep_t local = { .family = remote.family,
                            .netif = SOCK_ADDR_ANY_NETIF,
                            .port = port };
    if (sock_udp_create(&sock, &local, NULL, 0) < 0) {
        puts("Error creating UDP sock");
        return 1;
    }

    /* the threads post when they end, also when they stop on their own
     * (errors) before `bench_udp stop` */
    sema_inv_init(&thread_sync, 2);
    failed = false;
    running = true;
    thread_create(listen_thread_stack, sizeof(listen_thread_stack),
                  THREAD_PRIORITY_MAIN - 2, 0,
                  _listen_thread, NULL, "UDP receiver");
    thread_create(send_thread_stack, sizeof(send_thread_stack),
                  THREAD_PRIORITY_MAIN - 1, 0,
                  _send_thread, &remote, "UDP sender");
    return 0;
}

bool benchmark_udp_stop(void)
{
    if (!running) {
        return false;
    }

    /* signal threads to stop; a sender waiting for an echo wakes up after
     * delay_us at the latest */
    running = false;

    DEBUG_PUTS("bench_udp: waiting for threads to terminate");

    /* wait for threads to terminate */
    sema_inv_wait(&thread_sync);
    sock_udp_close(&sock);

    DEBUG_PUTS("bench_udp: threads terminated");

    /* clear cookie & stack */
    ping->flags = 0;
    memset(send_thread_stack, 0, sizeof(send_thread_stack));
    memset(listen_thread_stack, 0, sizeof(listen_thread_stack));

    return true;
}

void benchmark_udp_auto_init(void)
{
    benchmark_udp_start(BENCH_SERVER_DEFAULT, BENCH_PORT_DEFAULT);
}
/** @} */
