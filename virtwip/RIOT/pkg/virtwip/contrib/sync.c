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
 * See virtwip_sync.h for the handle scheme.
 *
 * @author  Anonymous Author(s)
 */

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "irq.h"
#include "thread.h"
#include "ztimer.h"

#include "flow_pool.h"
#include "rmutex.h"
#include "virtwip_sync.h"

_Static_assert(VIRTWIP_NUM_MUTEXES <= UINT8_MAX && VIRTWIP_NUM_SEMS <= UINT8_MAX &&
               VIRTWIP_NUM_MBOXES <= UINT8_MAX && VIRTWIP_NUM_SOCKS <= UINT8_MAX,
               "a handle holds the slot index + 1 in 8 bits");

/* Allocation state of one table; the objects are in a parallel array */
typedef struct {
    mutex_t lock;       /**< serialises create and free */
    uint8_t *gen;       /**< per slot: generation, bumped on free */
    bool *used;         /**< per slot: allocated */
    unsigned num;       /**< number of slots */
} _table_t;

#define _TABLE(n)                                               \
    static uint8_t _gen_##n[VIRTWIP_NUM_##n];                   \
    static bool _used_##n[VIRTWIP_NUM_##n];                     \
    static _table_t _table_##n = {                              \
        .lock = MUTEX_INIT, .gen = _gen_##n, .used = _used_##n, \
        .num = VIRTWIP_NUM_##n,                                 \
    }

_TABLE(MUTEXES);
_TABLE(SEMS);
_TABLE(MBOXES);
_TABLE(SOCKS);

static mutex_t _mutexes[VIRTWIP_NUM_MUTEXES];
static sema_t _sems[VIRTWIP_NUM_SEMS];
static virtwip_mbox_t _mboxes[VIRTWIP_NUM_MBOXES];
static void *_socks[VIRTWIP_NUM_SOCKS];

/* Index of a free slot or -1; call with the table's lock held */
static int _find_free(const _table_t *t)
{
    for (unsigned i = 0; i < t->num; i++) {
        if (!t->used[i]) {
            return (int)i;
        }
    }
    return -1;
}

/* Marks an initialised slot as allocated and returns its handle; call with
 * the table's lock held. The release store makes the object's initialisation
 * visible before a lookup can see the slot as used. */
static uint32_t _publish(_table_t *t, unsigned idx)
{
    __atomic_store_n(&t->used[idx], true, __ATOMIC_RELEASE);
    return ((uint32_t)t->gen[idx] << 8) | (idx + 1);
}

/* Slot of a valid handle or -1; takes no lock */
static int _lookup(const _table_t *t, uint32_t handle)
{
    unsigned idx = handle & 0xff;
    if ((handle > 0xffff) || (idx == 0) || (idx > t->num)) {
        return -1;
    }
    idx--;
    if (!__atomic_load_n(&t->used[idx], __ATOMIC_ACQUIRE) ||
        (__atomic_load_n(&t->gen[idx], __ATOMIC_RELAXED) != (uint8_t)(handle >> 8))) {
        return -1;
    }
    return (int)idx;
}

/* Frees a slot unless busy(obj) says it is in use. The check runs with IRQs
 * off, so no thread can start waiting on the object in between. */
static int _free(_table_t *t, uint32_t handle, bool (*busy)(unsigned idx))
{
    int res = 0;

    mutex_lock(&t->lock);
    int idx = _lookup(t, handle);
    if (idx < 0) {
        res = -EINVAL;
    }
    else {
        unsigned irq_state = irq_disable();
        if (busy((unsigned)idx)) {
            res = -EBUSY;
        }
        else {
            __atomic_store_n(&t->used[idx], false, __ATOMIC_RELEASE);
            t->gen[idx]++;
        }
        irq_restore(irq_state);
    }
    mutex_unlock(&t->lock);
    return res;
}

/* Mutexes */

sys_mutex_t virtwip_mutex_new(void)
{
    sys_mutex_t handle = 0;

    mutex_lock(&_table_MUTEXES.lock);
    int idx = _find_free(&_table_MUTEXES);
    if (idx >= 0) {
        mutex_init(&_mutexes[idx]);
        handle = _publish(&_table_MUTEXES, idx);
    }
    mutex_unlock(&_table_MUTEXES.lock);
    return handle;
}

mutex_t *virtwip_mutex_get(sys_mutex_t handle)
{
    int idx = _lookup(&_table_MUTEXES, handle);
    return (idx < 0) ? NULL : &_mutexes[idx];
}

/* locked (with or without waiters) */
static bool _mutex_busy(unsigned idx)
{
    return _mutexes[idx].queue.next != NULL;
}

int virtwip_mutex_free(sys_mutex_t handle)
{
    return _free(&_table_MUTEXES, handle, _mutex_busy);
}

/* Semaphores */

sys_sem_t virtwip_sem_new(unsigned count)
{
    sys_sem_t handle = 0;

    mutex_lock(&_table_SEMS.lock);
    int idx = _find_free(&_table_SEMS);
    if (idx >= 0) {
        sema_create(&_sems[idx], count);
        handle = _publish(&_table_SEMS, idx);
    }
    mutex_unlock(&_table_SEMS.lock);
    return handle;
}

sema_t *virtwip_sem_get(sys_sem_t handle)
{
    int idx = _lookup(&_table_SEMS, handle);
    return (idx < 0) ? NULL : &_sems[idx];
}

/* threads waiting: they queue on the semaphore's mutex, which is locked
 * (MUTEX_LOCKED without waiters) while the count is 0 */
static bool _sem_busy(unsigned idx)
{
    list_node_t *next = _sems[idx].mutex.queue.next;
    return (next != NULL) && (next != MUTEX_LOCKED);
}

int virtwip_sem_free(sys_sem_t handle)
{
    return _free(&_table_SEMS, handle, _sem_busy);
}

/* Mboxes */

sys_mbox_t virtwip_mbox_new(void)
{
    sys_mbox_t handle = 0;

    mutex_lock(&_table_MBOXES.lock);
    int idx = _find_free(&_table_MBOXES);
    if (idx >= 0) {
        mbox_init(&_mboxes[idx].mbox, _mboxes[idx].msgs, SYS_MBOX_SIZE);
        handle = _publish(&_table_MBOXES, idx);
    }
    mutex_unlock(&_table_MBOXES.lock);
    return handle;
}

virtwip_mbox_t *virtwip_mbox_get(sys_mbox_t handle)
{
    int idx = _lookup(&_table_MBOXES, handle);
    return (idx < 0) ? NULL : &_mboxes[idx];
}

/* threads waiting to receive or to post */
static bool _mbox_busy(unsigned idx)
{
    return (_mboxes[idx].mbox.readers.next != NULL) ||
           (_mboxes[idx].mbox.writers.next != NULL);
}

int virtwip_mbox_free(sys_mbox_t handle)
{
    return _free(&_table_MBOXES, handle, _mbox_busy);
}

size_t virtwip_mbox_avail(sys_mbox_t handle)
{
    virtwip_mbox_t *mbox = virtwip_mbox_get(handle);
    return (mbox == NULL) ? 0 : mbox_avail(&mbox->mbox);
}

/* Fetch with timeout: the timer posts a _MSG_TIMEOUT message. Same scheme as
 * upstream RIOT's lwIP port (including its race, review M2). */

static void _mbox_timeout(void *arg)
{
    msg_t m = { .type = _MSG_TIMEOUT };
    mbox_put(arg, &m);
}

uint32_t virtwip_mbox_fetch(sys_mbox_t handle, void **msg, uint32_t timeout)
{
    virtwip_mbox_t *mbox = virtwip_mbox_get(handle);
    if (mbox == NULL) {
        return VIRTWIP_MBOX_INVALID;
    }

    msg_t m;
    ztimer_t timer = { .callback = _mbox_timeout, .arg = &mbox->mbox };

    if (virtwip_vm_failed()) {
        return VIRTWIP_MBOX_INVALID;
    }
    uint32_t start = ztimer_now(ZTIMER_MSEC);
    if (timeout > 0) {
        ztimer_set(ZTIMER_MSEC, &timer, timeout);
    }
    mbox_get(&mbox->mbox, &m);
    uint32_t stop = ztimer_now(ZTIMER_MSEC);
    ztimer_remove(ZTIMER_MSEC, &timer); /* in case timer did not time out */
    if (virtwip_vm_failed()) {
        /* woken by virtwip_sync_fail() or not: pass the wakeup on */
        msg_t wake = { .type = _MSG_VM_FAILED };
        mbox_try_put(&mbox->mbox, &wake);
        return VIRTWIP_MBOX_INVALID;
    }
    switch (m.type) {
    case _MSG_SUCCESS:
        *msg = m.content.ptr;
        return stop - start;
    case _MSG_TIMEOUT:
        break;
    default: /* should not happen */
        printf("Virtwip: Invalid message received\n");
        assert(false);
        break;
    }
    return VIRTWIP_MBOX_TIMEOUT;
}

/* SYS_ARCH_PROTECT */

static rmutex_t _protect = RMUTEX_INIT;

void virtwip_protect(void)
{
    rmutex_lock(&_protect);
}

void virtwip_unprotect(void)
{
    rmutex_unlock(&_protect);
}

void virtwip_protect_drop(void)
{
    while (__atomic_load_n(&_protect.owner, __ATOMIC_RELAXED) == thread_getpid()) {
        rmutex_unlock(&_protect);
    }
}

/* Fail-stop */

void virtwip_sync_fail(void)
{
    mutex_lock(&_table_MUTEXES.lock);
    for (unsigned i = 0; i < VIRTWIP_NUM_MUTEXES; i++) {
        if (_used_MUTEXES[i] && (_mutexes[i].queue.next != NULL)) {
            mutex_unlock(&_mutexes[i]);
        }
    }
    mutex_unlock(&_table_MUTEXES.lock);

    mutex_lock(&_table_SEMS.lock);
    for (unsigned i = 0; i < VIRTWIP_NUM_SEMS; i++) {
        if (_used_SEMS[i]) {
            sema_post(&_sems[i]);
        }
    }
    mutex_unlock(&_table_SEMS.lock);

    mutex_lock(&_table_MBOXES.lock);
    for (unsigned i = 0; i < VIRTWIP_NUM_MBOXES; i++) {
        if (_used_MBOXES[i]) {
            msg_t m = { .type = _MSG_VM_FAILED };
            /* the messages are lost: nothing will run lwIP again */
            while (mbox_try_get(&_mboxes[i].mbox, &m)) {}
            m.type = _MSG_VM_FAILED;
            mbox_try_put(&_mboxes[i].mbox, &m);
        }
    }
    mutex_unlock(&_table_MBOXES.lock);
}

/* Socks: the same handles for the netconn callback argument */

uint32_t virtwip_sock_handle_new(void *sock)
{
    uint32_t handle = 0;

    mutex_lock(&_table_SOCKS.lock);
    int idx = _find_free(&_table_SOCKS);
    if (idx >= 0) {
        _socks[idx] = sock;
        handle = _publish(&_table_SOCKS, idx);
    }
    mutex_unlock(&_table_SOCKS.lock);
    return handle;
}

void *virtwip_sock_handle_get(uint32_t handle)
{
    int idx = _lookup(&_table_SOCKS, handle);
    return (idx < 0) ? NULL : _socks[idx];
}

static bool _sock_busy(unsigned idx)
{
    (void)idx;
    return false;
}

void virtwip_sock_handle_free(uint32_t handle)
{
    _free(&_table_SOCKS, handle, _sock_busy);
}

/** @} */
