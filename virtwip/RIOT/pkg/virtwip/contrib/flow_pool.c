/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @brief   Flow slot pool implementation
 *
 * @author  Anonymous Author(s)
 */

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "kernel_defines.h"
#include "mutex.h"
#include "thread.h"
#if defined(FEMTO_CONTAINER_STACK_USAGE) && IS_USED(MODULE_SHELL)
#include <inttypes.h>
#include <string.h>
#include "shell.h"
#endif

#include "femtocontainer/femtocontainer.h"
#include "flow_pool.h"
#include "virtwip_sync.h"
#ifdef MODULE_VIRTWIP_PROFILE
#include "virtwip_profile.h"
#endif

/* Call slots (general, RX, nested): held for one VM call each */
typedef struct {
    f12r_flow_t flow;
    uint8_t stack[VIRTWIP_CALL_BPF_STACKSIZE] __attribute__((aligned(8)));
    bool used;
    kernel_pid_t owner;     /**< thread holding the slot */
} virtwip_call_slot_t;

/* Thread slots (VIRTWIP_NUM_FLOWS_THREAD) have a larger stack and live in
 * their own array; they are taken once and never released. */
typedef struct {
    f12r_flow_t flow;
    uint8_t stack[VIRTWIP_THREAD_BPF_STACKSIZE] __attribute__((aligned(8)));
    bool used;
    kernel_pid_t owner;     /**< the thread running on this slot */
} virtwip_thread_slot_t;

static_assert((VIRTWIP_CALL_BPF_STACKSIZE % 8) == 0,
              "VIRTWIP_CALL_BPF_STACKSIZE must be a multiple of 8");
static_assert((VIRTWIP_THREAD_BPF_STACKSIZE % 8) == 0,
              "VIRTWIP_THREAD_BPF_STACKSIZE must be a multiple of 8");

/* Slot layout: [general | reserved RX | reserved nested] */
#define _GENERAL_FIRST  (0)
#define _RX_FIRST       (VIRTWIP_NUM_FLOWS)
#define _NESTED_FIRST   (_RX_FIRST + VIRTWIP_NUM_FLOWS_RX)
#define _NUM_SLOTS      (_NESTED_FIRST + VIRTWIP_NUM_FLOWS_NESTED)

static virtwip_call_slot_t _call_slots[_NUM_SLOTS];
static virtwip_thread_slot_t _thread_slots[VIRTWIP_NUM_FLOWS_THREAD];
static mutex_t _pool_lock = MUTEX_INIT;
static f12r_t *_vm;
static kernel_pid_t _rx_thread = KERNEL_PID_UNDEF;
bool virtwip_vm_failed_flag;

#define _ENTRY_NAME(id, name)   #name,
static const char *const _entry_names[VIRTWIP_FN_NUMOF] = {
    VIRTWIP_ENTRIES(_ENTRY_NAME)
};

/* Filled once before the pool is bound to the VM, read-only afterwards. NULL:
 * the image has no such function. */
static const f12r_function_t *_entries[VIRTWIP_FN_NUMOF];

void virtwip_flow_pool_init(f12r_t *vm)
{
#ifdef MODULE_VIRTWIP_PROFILE
    virtwip_profile_init();
#endif
    for (unsigned i = 0; i < VIRTWIP_FN_NUMOF; i++) {
        _entries[i] = f12r_function_by_name(vm, _entry_names[i]);
    }

    mutex_lock(&_pool_lock);
    _vm = vm;
    mutex_unlock(&_pool_lock);
}

void virtwip_flow_pool_disable(void)
{
    mutex_lock(&_pool_lock);
    _vm = NULL;
    mutex_unlock(&_pool_lock);
}

void virtwip_vm_fail(const char *entry, int code)
{
    if (!__atomic_exchange_n(&virtwip_vm_failed_flag, true, __ATOMIC_SEQ_CST)) {
        printf("virtwip: VM failed in %s (%d), network stack stopped\n", entry, code);
        virtwip_flow_pool_disable();
        virtwip_sync_fail();
    }
    virtwip_protect_drop();
}

/* Whether a failed execution ran VM code, so lwIP's state may be broken.
 * The others are rejected before the first instruction. */
static bool _is_vm_fault(int code)
{
    return (code != FC_OK) && (code != FC_ILLEGAL_ENTRY_POINT) &&
           (code != FC_IRQ_DISABLED) && (code != FC_MISSING_PREFLIGHT);
}

void virtwip_flow_pool_set_rx_thread(kernel_pid_t pid)
{
    mutex_lock(&_pool_lock);
    _rx_thread = pid;
    mutex_unlock(&_pool_lock);
}

/* Returns the index of a free slot in [first, first + num), or -1 */
static int _find_free(unsigned first, unsigned num)
{
    for (unsigned i = first; i < first + num; i++) {
        if (!_call_slots[i].used) {
            return (int)i;
        }
    }
    return -1;
}

static bool _holds_slot(kernel_pid_t pid)
{
    for (unsigned i = 0; i < _NUM_SLOTS; i++) {
        if (_call_slots[i].used && (_call_slots[i].owner == pid)) {
            return true;
        }
    }
    for (unsigned i = 0; i < VIRTWIP_NUM_FLOWS_THREAD; i++) {
        if (_thread_slots[i].used && (_thread_slots[i].owner == pid)) {
            return true;
        }
    }
    return false;
}

/* Prepares a flow for its next execution. Only the fields an execution reads
 * before writing them are set: f12r_execute_fn() fills the stack, .data/.bss,
 * .rodata and arg regions and clears the scratch region afterwards, and the
 * stack frames are written before they are read. Zeroing the whole flow
 * would clear its FEMTO_CONTAINER_CALL_DEPTH stack frames on every call. */
static void _flow_reset(f12r_flow_t *flow, f12r_t *vm, uint8_t *stack,
                        size_t stack_size, uint32_t branch_limit)
{
    flow->f12r = vm;
    flow->stack = stack;
    flow->stack_size = stack_size;
    flow->branch_limit = branch_limit;
    flow->flow_flags = 0;
    flow->stack_frame_index = 0;
    /* f12r_execute_fn() clears it, but the caller sets it before each one */
    flow->regions[FC_REGION_SCRATCH] = (f12r_mem_region_t){ 0 };
}

int virtwip_flow_acquire(f12r_flow_t **flow)
{
    kernel_pid_t pid = thread_getpid();
    int idx = -1;

    mutex_lock(&_pool_lock);
    if (_vm == NULL) {
        /* VM not started or failed verification */
        mutex_unlock(&_pool_lock);
        return -ENODEV;
    }
    if (pid == _rx_thread) {
        idx = _find_free(_RX_FIRST, VIRTWIP_NUM_FLOWS_RX);
    }
    if ((idx < 0) && _holds_slot(pid)) {
        idx = _find_free(_NESTED_FIRST, VIRTWIP_NUM_FLOWS_NESTED);
    }
    if (idx < 0) {
        idx = _find_free(_GENERAL_FIRST, VIRTWIP_NUM_FLOWS);
    }
    if (idx < 0) {
        mutex_unlock(&_pool_lock);
        return -ENOMEM;
    }
    _call_slots[idx].used = true;
    _call_slots[idx].owner = pid;
    f12r_t *vm = _vm;
    mutex_unlock(&_pool_lock);

    f12r_flow_t *f = &_call_slots[idx].flow;
    _flow_reset(f, vm, _call_slots[idx].stack, sizeof(_call_slots[idx].stack),
                VIRTWIP_FLOW_BRANCH_LIMIT);
    *flow = f;
    return 0;
}

int virtwip_flow_acquire_thread(f12r_flow_t **flow)
{
    virtwip_thread_slot_t *slot = NULL;

    mutex_lock(&_pool_lock);
    if (_vm == NULL) {
        mutex_unlock(&_pool_lock);
        return -ENODEV;
    }
    for (unsigned i = 0; i < VIRTWIP_NUM_FLOWS_THREAD; i++) {
        if (!_thread_slots[i].used) {
            slot = &_thread_slots[i];
            break;
        }
    }
    if (slot == NULL) {
        mutex_unlock(&_pool_lock);
        return -ENOMEM;
    }
    slot->used = true;
    slot->owner = thread_getpid();
    f12r_t *vm = _vm;
    mutex_unlock(&_pool_lock);

    /* branch limit 0, unlimited: the thread (tcpip) loops forever */
    _flow_reset(&slot->flow, vm, slot->stack, sizeof(slot->stack), 0);
    *flow = &slot->flow;
    return 0;
}

void virtwip_flow_release(f12r_flow_t *flow)
{
    virtwip_call_slot_t *slot = container_of(flow, virtwip_call_slot_t, flow);

    mutex_lock(&_pool_lock);
    slot->used = false;
    slot->owner = KERNEL_PID_UNDEF;
    mutex_unlock(&_pool_lock);
}

static int _flow_call(virtwip_fn_t id, void *args, size_t args_size,
                      const void *buf, size_t buf_len, int64_t *res)
{
    assert((unsigned)id < VIRTWIP_FN_NUMOF);

    f12r_flow_t *flow;
    int err = virtwip_flow_acquire(&flow);

    if (err != 0) {
        return err;
    }

    const f12r_function_t *fn = _entries[id];
    if (fn == NULL) {
        virtwip_flow_release(flow);
        printf("virtwip: no VM function %s\n", _entry_names[id]);
        return -EIO;
    }

    if (buf != NULL) {
        /* Only accessible by this flow; f12r_execute_fn() clears it again */
        flow->regions[FC_REGION_SCRATCH] = (f12r_mem_region_t){
            .start = buf,
            .len = buf_len,
            .flag = FC_MEM_REGION_READ | FC_MEM_REGION_WRITE,
        };
    }

#ifdef MODULE_VIRTWIP_PROFILE
    flow->stats = virtwip_profile_stats();
#endif
    int64_t r = 0;
    int fc = f12r_execute_fn(flow, args, args_size, &r, fn);

    virtwip_flow_release(flow);

    if (fc != FC_OK) {
        if (_is_vm_fault(fc)) {
            virtwip_vm_fail(_entry_names[id], fc);
        }
        return -EIO;
    }
    *res = r;
    return 0;
}

int virtwip_flow_call(virtwip_fn_t fn, void *args, size_t args_size, int64_t *res)
{
    return _flow_call(fn, args, args_size, NULL, 0, res);
}

int virtwip_flow_call_buf(virtwip_fn_t fn, void *args, size_t args_size,
                          const void *buf, size_t buf_len, int64_t *res)
{
    return _flow_call(fn, args, args_size, buf, buf_len, res);
}

#if defined(FEMTO_CONTAINER_STACK_USAGE) && IS_USED(MODULE_SHELL)
/* vmstack: the most BPF stack each slot's flows used (f12r_flow_t::stack_max,
 * built with FEMTO_CONTAINER_STACK_USAGE), to size VIRTWIP_CALL_BPF_STACKSIZE
 * and VIRTWIP_THREAD_BPF_STACKSIZE */
static void _print_slot(const char *kind, unsigned idx, f12r_flow_t *flow,
                        size_t size, bool reset)
{
    printf("%-8s %2u %8" PRIu32 " %8u\n", kind, idx, flow->stack_max,
           (unsigned)size);
    if (reset) {
        flow->stack_max = 0;
    }
}

static int _vmstack(int argc, char **argv)
{
    bool reset = (argc > 1) && (strcmp(argv[1], "reset") == 0);
    uint32_t max = 0;

    printf("%-8s %2s %8s %8s\n", "slot", "#", "max [B]", "size [B]");
    for (unsigned i = 0; i < _NUM_SLOTS; i++) {
        const char *kind = (i >= _NESTED_FIRST) ? "nested"
                         : (i >= _RX_FIRST) ? "rx" : "general";
        if (_call_slots[i].flow.stack_max > max) {
            max = _call_slots[i].flow.stack_max;
        }
        _print_slot(kind, i, &_call_slots[i].flow, sizeof(_call_slots[i].stack), reset);
    }
    printf("call slots: %" PRIu32 " B of %u B\n", max,
           (unsigned)VIRTWIP_CALL_BPF_STACKSIZE);
    for (unsigned i = 0; i < VIRTWIP_NUM_FLOWS_THREAD; i++) {
        _print_slot("thread", i, &_thread_slots[i].flow,
                    sizeof(_thread_slots[i].stack), reset);
    }
    return 0;
}

SHELL_COMMAND(vmstack, "most BPF stack used per flow slot: vmstack [reset]",
              _vmstack);
#endif

/** @} */
