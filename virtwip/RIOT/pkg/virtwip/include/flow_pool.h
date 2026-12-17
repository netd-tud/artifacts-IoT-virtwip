/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @brief   Pool of f12r flow slots for host threads executing VM code
 *
 * One flow is one concurrent VM execution context. A slot is held for the
 * whole duration of a VM execution (which may block inside a helper); a
 * thread may hold several slots at once for nested VM calls.
 */

#ifndef FLOW_POOL_H
#define FLOW_POOL_H

#include "femtocontainer/femtocontainer.h"
#include "lwip/opt.h"
#include "sched.h"
#include "virtwip_entries.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VIRTWIP_NUM_FLOWS
/**
 * @brief   Number of general flow slots, usable by every thread
 *
 * Bounds the number of host threads (sock API users, bootstrap) executing
 * VM code at the same time. A thread only holds a slot while executing VM
 * code; long waits (e.g. sock_udp_recv) happen outside the VM.
 */
#define VIRTWIP_NUM_FLOWS   (4)
#endif

#ifndef VIRTWIP_NUM_FLOWS_RX
/**
 * @brief   Slots reserved for the netdev RX thread
 *
 * Guarantees that received packets can always enter the VM, even if all
 * general slots are in use (see @ref virtwip_flow_pool_set_rx_thread).
 */
#define VIRTWIP_NUM_FLOWS_RX    (1)
#endif

#ifndef VIRTWIP_NUM_FLOWS_NESTED
/**
 * @brief   Slots reserved for nested VM calls
 *
 * A thread that already holds a slot (VM -> host helper -> VM again, e.g.
 * netif_add() -> lwip_netdev_init() -> VM) may use these, so a nested call
 * cannot fail because other threads took all general slots.
 */
#define VIRTWIP_NUM_FLOWS_NESTED    (1)
#endif

#ifndef VIRTWIP_FLOW_BRANCH_LIMIT
/**
 * @brief   Maximum number of taken branches per VM call from the pool
 *
 * Guards against runaway VM code; 0 disables the limit. The long-running
 * tcpip thread flow is always unlimited.
 */
#define VIRTWIP_FLOW_BRANCH_LIMIT   (1000000U)
#endif

#ifndef VIRTWIP_CALL_BPF_STACKSIZE
/**
 * @brief   BPF stack size per call slot, in bytes
 *
 * Call slots: the @ref VIRTWIP_NUM_FLOWS general, @ref VIRTWIP_NUM_FLOWS_RX
 * and @ref VIRTWIP_NUM_FLOWS_NESTED slots, each held for one VM call.
 *
 * Must cover the stack frames of the deepest VM call chain of a flow entry
 * point; a flow that needs more fails with FC_OUT_OF_STACK, which stops the
 * VM. Measured with FEMTO_CONTAINER_STACK_USAGE (shell command vmstack) on
 * nrf52840dk under the udp-bench-riot load (UDP send and receive, 16 to
 * 1024 B payload, DEVELHELP=0): at most 528 B (IPv6; IPv4 432 B). This is
 * that plus 10 %, rounded up to a multiple of 8. Paths the benchmark does not
 * take may need more.
 */
#define VIRTWIP_CALL_BPF_STACKSIZE  (584)
#endif

#ifndef VIRTWIP_NUM_FLOWS_THREAD
/**
 * @brief   Slots for threads the VM starts (sys_thread_new)
 *
 * lwIP only starts the tcpip thread. Such a thread holds its slot for its
 * whole life, see @ref virtwip_flow_acquire_thread.
 */
#define VIRTWIP_NUM_FLOWS_THREAD    (1)
#endif

#ifndef VIRTWIP_THREAD_BPF_STACKSIZE
/**
 * @brief   BPF stack size per thread slot, in bytes
 *
 * Host memory: the VM cannot choose the range. A thread asking for more
 * (sys_thread_new's stacksize) is not started. The default is lwIP's
 * TCPIP_THREAD_STACKSIZE, which Makefile.conf sets from the measured use of
 * the tcpip thread (528 B); paths the benchmark does not take may need more.
 */
#define VIRTWIP_THREAD_BPF_STACKSIZE   (TCPIP_THREAD_STACKSIZE)
#endif

/**
 * @brief   Bind the pool to a VM
 *
 * Also resolves the VM entry points (virtwip_entries.h) once, so flow calls
 * need no search. Call after f12r_setup().
 *
 * @param[in] vm    VM the acquired flows execute on
 */
void virtwip_flow_pool_init(f12r_t *vm);

/**
 * @brief   Register the netdev RX thread
 *
 * Flow acquisitions from this thread may use the
 * @ref VIRTWIP_NUM_FLOWS_RX reserved slots.
 *
 * @param[in] pid   pid of the RX thread
 */
void virtwip_flow_pool_set_rx_thread(kernel_pid_t pid);

/**
 * @brief   Unbind the pool from its VM
 *
 * All following flow acquisitions fail with -ENODEV.
 */
void virtwip_flow_pool_disable(void);

/**
 * @brief   Stops the VM after a fault (fail-stop)
 *
 * The first call logs @p entry and @p code (femto has already printed the
 * error and the instruction), disables the pool (new flows fail with
 * -ENODEV) and wakes every thread blocked on a sync object. From then on
 * every helper call aborts its flow, so flows still running end. Each call
 * also releases lwIP's protected section if the calling thread's flow ended
 * inside it. lwIP is not restarted.
 *
 * @param[in] entry     the VM function whose execution failed
 * @param[in] code      femto's error code (FC_*)
 */
void virtwip_vm_fail(const char *entry, int code);

/**
 * @brief   Set by virtwip_vm_fail(); read it with virtwip_vm_failed()
 */
extern bool virtwip_vm_failed_flag;

/**
 * @brief   Whether the VM has failed, see virtwip_vm_fail()
 *
 * Inline and without a barrier: every helper call checks it. RIOT runs on
 * one core, and the flag only ever goes from false to true.
 */
static inline bool virtwip_vm_failed(void)
{
    return __atomic_load_n(&virtwip_vm_failed_flag, __ATOMIC_RELAXED);
}

/**
 * @brief   Acquire a flow slot from the pool
 *
 * @param[out] flow    initialized for the VM given to
 *                     @ref virtwip_flow_pool_init
 *
 * @return 0 on success
 * @return -ENODEV if the VM is not running
 * @return -ENOMEM if no slot is free
 *
 * Slot selection: the RX thread (@ref virtwip_flow_pool_set_rx_thread)
 * first tries its reserved slots, a thread already holding a slot first
 * tries the nested slots, then both fall back to the general slots.
 */
int virtwip_flow_acquire(f12r_flow_t **flow);

/**
 * @brief   Acquire a thread slot for the calling thread
 *
 * For threads started by the VM (THREAD_NEW helper): the flow has a stack of
 * @ref VIRTWIP_THREAD_BPF_STACKSIZE and no branch limit, since the thread
 * (tcpip) runs a VM loop that never returns. The slot is never released.
 * While the thread holds it, its nested VM calls use the nested slots first.
 *
 * @param[out] flow    initialized for the VM given to
 *                     @ref virtwip_flow_pool_init
 *
 * @return 0 on success
 * @return -ENODEV if the VM is not running
 * @return -ENOMEM if no thread slot is free
 */
int virtwip_flow_acquire_thread(f12r_flow_t **flow);

/**
 * @brief   Return a flow slot to the pool
 *
 * @param[in] flow    a flow previously acquired with @ref virtwip_flow_acquire
 */
void virtwip_flow_release(f12r_flow_t *flow);

/**
 * @brief   Run a VM trampoline function on a pooled flow
 *
 * @param[in] fn          VM entry point to execute
 * @param[in] args        argument bundle (readable/writable by the VM), may
 *                        be NULL
 * @param[in] args_size   size of @p args
 * @param[out] res        return value of the VM function
 *
 * @return 0 on success
 * @return -ENODEV if the VM is not running
 * @return -ENOMEM if no slot is free
 * @return -EIO if the image lacks @p fn (logged) or the VM execution failed
 */
int virtwip_flow_call(virtwip_fn_t fn, void *args, size_t args_size, int64_t *res);

/**
 * @brief   Run a VM trampoline that accesses a host buffer
 *
 * Same as @ref virtwip_flow_call, but the VM gets read/write access to
 * [@p buf, @p buf_len) for the duration of the call. The access is
 * restricted to this call's flow, other flows cannot reach @p buf.
 */
int virtwip_flow_call_buf(virtwip_fn_t fn, void *args, size_t args_size,
                          const void *buf, size_t buf_len, int64_t *res);

#ifdef __cplusplus
}
#endif

#endif /* FLOW_POOL_H */
/** @} */
