/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @brief   Host tables of the RIOT sync objects lwIP in the VM uses
 *
 * lwIP's sys_sem_t, sys_mutex_t and sys_mbox_t are handles (shared_defs.h)
 * into fixed tables on the host. The VM never sees a kernel object or a host
 * pointer: a forged or stale handle resolves to nothing or to another object
 * of the same VM, never to other host memory.
 *
 * A handle is (generation << 8) | (slot + 1). Creating and freeing take the
 * table's lock; looking a handle up takes none. Slots are only reinitialised,
 * never released, so a lookup racing with a free still sees a valid object.
 * The generation, bumped on every free, makes stale handles fail the lookup.
 *
 * @author  Anonymous Author(s)
 */

#ifndef VIRTWIP_SYNC_H
#define VIRTWIP_SYNC_H

#include <stdint.h>

#include "mbox.h"
#include "mutex.h"
#include "sema.h"

#include "lwip/opt.h"
#include "shared_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VIRTWIP_NUM_MUTEXES
/** Mutexes: tcpip core lock, mem_mutex, spare */
#define VIRTWIP_NUM_MUTEXES     (4)
#endif

#ifndef VIRTWIP_NUM_SEMS
/** Semaphores: op_completed per netconn, plus temporary ones
 * (tcpip_callback_wait(), netconn_gethostbyname()) */
#define VIRTWIP_NUM_SEMS        (MEMP_NUM_NETCONN + 2)
#endif

#ifndef VIRTWIP_NUM_MBOXES
/** Mboxes: recvmbox (and acceptmbox with TCP) per netconn, tcpip mbox */
#define VIRTWIP_NUM_MBOXES      ((MEMP_NUM_NETCONN * (LWIP_TCP ? 2 : 1)) + 1)
#endif

#ifndef VIRTWIP_NUM_SOCKS
/** Socks registered for the netconn callback: one per netconn at most */
#define VIRTWIP_NUM_SOCKS       (MEMP_NUM_NETCONN)
#endif

/** An mbox with its message queue */
typedef struct {
    mbox_t mbox;                    /**< RIOT mbox */
    msg_t msgs[SYS_MBOX_SIZE];      /**< its queue */
} virtwip_mbox_t;

/** msg_t types in an mbox: a message from lwIP, or a fetch timeout */
#define _MSG_SUCCESS    (0x5cac)
#define _MSG_TIMEOUT    (0x5cad)
#define _MSG_VM_FAILED  (0x5cae)    /**< wakes a fetch after a VM fault */

/** Returned by virtwip_mbox_fetch() if the wait timed out */
#define VIRTWIP_MBOX_TIMEOUT    UINT32_MAX
/** Returned by virtwip_mbox_fetch() for an invalid handle */
#define VIRTWIP_MBOX_INVALID    (UINT32_MAX - 1)

/**
 * @name    Create, look up and free sync objects
 *
 * *_new() return 0 if the table is full. *_get() return NULL for a handle
 * that is 0, forged or already freed. *_free() return 0, -EINVAL for an
 * invalid handle or -EBUSY if the object is in use (locked mutex, waiters
 * on the semaphore or mbox); the object then stays allocated.
 * @{
 */
sys_mutex_t virtwip_mutex_new(void);
mutex_t *virtwip_mutex_get(sys_mutex_t handle);
int virtwip_mutex_free(sys_mutex_t handle);

sys_sem_t virtwip_sem_new(unsigned count);
sema_t *virtwip_sem_get(sys_sem_t handle);
int virtwip_sem_free(sys_sem_t handle);

sys_mbox_t virtwip_mbox_new(void);
virtwip_mbox_t *virtwip_mbox_get(sys_mbox_t handle);
int virtwip_mbox_free(sys_mbox_t handle);
/** @} */

/**
 * @brief   Waits on the host for a message in an mbox
 *
 * Same semantics as lwIP's sys_arch_mbox_fetch() (the VM's MBOX_FETCH helper
 * uses it too), but callable from host glue so that waiting does not occupy
 * a VM flow.
 *
 * @param[in]  handle   the mbox
 * @param[out] msg      fetched message
 * @param[in]  timeout  in ms, 0 waits forever
 *
 * @return  time waited in ms, VIRTWIP_MBOX_TIMEOUT or VIRTWIP_MBOX_INVALID
 */
uint32_t virtwip_mbox_fetch(sys_mbox_t handle, void **msg, uint32_t timeout);

/**
 * @brief   Messages waiting in an mbox, 0 for an invalid handle
 */
size_t virtwip_mbox_avail(sys_mbox_t handle);

/**
 * @brief   Registers a sock for lwIP's netconn callback
 *
 * The netconn's callback_arg (VM memory) holds the returned handle instead
 * of the sock's address, so the host never calls through a pointer the VM
 * can change.
 *
 * @param[in]  sock     the sock (lwip_sock_base_t *)
 *
 * @return  the handle, 0 if the table is full
 */
uint32_t virtwip_sock_handle_new(void *sock);

/**
 * @brief   The sock of a handle, NULL for an invalid or freed handle
 */
void *virtwip_sock_handle_get(uint32_t handle);

/**
 * @brief   Frees a handle from virtwip_sock_handle_new()
 */
void virtwip_sock_handle_free(uint32_t handle);

/**
 * @brief   Enters lwIP's protected section (SYS_ARCH_PROTECT): one
 *          recursive lock for all of them, as lwIP nests them
 */
void virtwip_protect(void);

/**
 * @brief   Leaves lwIP's protected section (SYS_ARCH_UNPROTECT)
 */
void virtwip_unprotect(void);

/**
 * @brief   Leaves all levels of the protected section if the calling
 *          thread holds it: for a flow that ended inside it
 */
void virtwip_protect_drop(void);

/**
 * @brief   Wakes every thread blocked on a sync object after a VM fault
 *
 * Unlocks the locked mutexes, posts every semaphore, and empties every mbox
 * (waking blocked senders) before posting a wake message into it. A woken
 * thread sees virtwip_vm_failed() and passes the wakeup on (unlock, post,
 * re-post) before it gives up, so every waiter wakes, also one that blocked
 * after this ran.
 */
void virtwip_sync_fail(void);

#ifdef __cplusplus
}
#endif

#endif /* VIRTWIP_SYNC_H */
/** @} */
