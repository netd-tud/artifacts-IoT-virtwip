#include <stdint.h>
#ifdef FEMTO_CONTAINER_USER_HELPER
#  include <stdatomic.h>
#  include <stdio.h>

#  include "femtocontainer/femtocontainer.h"
#  include "femto_contrib.h"
#  include "mutex.h"
#  include "thread.h"
#  include "programs/shared.h"
#  include "ztimer.h"

/* The VM reserves SYS_MUTEX_T_SIZE bytes for a host mutex_t */
_Static_assert(sizeof(mutex_t) <= SYS_MUTEX_T_SIZE, "sys_mutex_t too small");

/* Longest VM string a helper accepts (function and thread names) */
#  define VM_STR_MAX (32)

/* VM threads started by user_bpf_thread_new() that have not finished yet */
static atomic_int _vm_threads;

int femto_example_vm_threads_running(void)
{
    return atomic_load(&_vm_threads);
}

/* Aborts the flow, for helpers given a pointer it may not access */
static uint32_t _abort(f12r_flow_t *flow)
{
    flow->flow_flags |= FC_FLOW_ABORT;
    return 0;
}

/* Pointer passed by the VM in regs[n]: only the lower half on 32-bit hosts */
static void *_ptr(uint64_t reg)
{
    return (reg > UINTPTR_MAX) ? NULL : (void *)(uintptr_t)reg;
}

/* A NUL-terminated string of at most VM_STR_MAX bytes the flow may read */
static bool _vm_str(const f12r_flow_t *flow, const char *s)
{
    for (size_t i = 0; i < VM_STR_MAX; i++) {
        if (!f12r_check_access(flow, s + i, 1, FC_MEM_REGION_READ)) {
            return false;
        }
        if (s[i] == '\0') {
            return true;
        }
    }
    return false;
}

static uint32_t user_test_helper(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    printf("User test helper called\n");
    return 42;
}

static uint32_t user_fp_dispatch(f12r_flow_t *flow, uint64_t *regs)
{
    call_ctx_t *ctx = _ptr(regs[1]);
    if (!f12r_check_access(flow, ctx, sizeof(*ctx), FC_MEM_REGION_READ)) {
        return _abort(flow);
    }
    printf("Context struct size on the host: %ld\n", (long int)sizeof(*ctx));
    /* Demo only: calls a host function pointer taken from VM memory */
    return ctx->fp();
}

static mutex_t *_vm_mutex(f12r_flow_t *flow, uint64_t reg)
{
    mutex_t *mutex = _ptr(reg);
    if (!f12r_check_access(flow, mutex, sizeof(*mutex),
                           FC_MEM_REGION_READ | FC_MEM_REGION_WRITE)) {
        return NULL;
    }
    return mutex;
}

static uint32_t user_bpf_mutex_new(f12r_flow_t *flow, uint64_t *regs)
{
    mutex_t *mutex = _vm_mutex(flow, regs[1]);
    if ((mutex == NULL) || (regs[2] < sizeof(mutex_t))) {
        return _abort(flow);
    }
    mutex_init(mutex);
    return 0;
}

static uint32_t user_bpf_mutex_lock(f12r_flow_t *flow, uint64_t *regs)
{
    mutex_t *mutex = _vm_mutex(flow, regs[1]);
    if (mutex == NULL) {
        return _abort(flow);
    }
    mutex_lock(mutex);
    return 0;
}

static uint32_t user_bpf_mutex_unlock(f12r_flow_t *flow, uint64_t *regs)
{
    mutex_t *mutex = _vm_mutex(flow, regs[1]);
    if (mutex == NULL) {
        return _abort(flow);
    }
    mutex_unlock(mutex);
    return 0;
}

static uint32_t user_bpf_wait_ms(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    ztimer_sleep(ZTIMER_MSEC, (uint32_t)regs[1]);
    return 0;
}

typedef struct {
    mutex_t sync;
    char *stack;
    int stack_size;
    f12r_flow_t *flow;
    char *vm_func;
    void *arg;
} _thread_starter_params_t;

static void *_thread_starter(void *params_ptr)
{
    _thread_starter_params_t *params = params_ptr;

    int64_t result;
    const char *fn_name = params->vm_func;
    void *arg = params->arg;

    /* One flow per concurrent execution, on the stack the VM provided */
    f12r_flow_t flow = {
        .f12r = params->flow->f12r,
        .stack = (uint8_t *)params->stack,
        .stack_size = params->stack_size,
        .branch_limit = 0,
    };

    mutex_unlock(&params->sync);

    printf("Starting %s-Thread\n", (char *)arg);
    f12r_execute(&flow, arg, sizeof(intptr_t), &result, fn_name);
    printf("%s-Thread ran to completion res: %ld\n", (char *)arg, (long int)result);
    atomic_fetch_sub(&_vm_threads, 1);
    return NULL;
}

static uint32_t user_bpf_thread_new(f12r_flow_t *flow, uint64_t *regs)
{
    bpf_thread_info_t *params = _ptr(regs[1]);
    if (!f12r_check_access(flow, params, sizeof(*params), FC_MEM_REGION_READ)) {
        return _abort(flow);
    }
    /* Demo only: the OS thread stack lives in VM memory, so VM code can
     * overwrite the thread's control block. */
    if ((params->bpf_stack_size % 8) || ((uintptr_t)params->bpf_stack % 8) ||
        !f12r_check_access(flow, params->bpf_stack, params->bpf_stack_size,
                           FC_MEM_REGION_READ | FC_MEM_REGION_WRITE) ||
        !f12r_check_access(flow, params->os_stack, params->os_stack_size,
                           FC_MEM_REGION_READ | FC_MEM_REGION_WRITE) ||
        !_vm_str(flow, params->vm_func) || !_vm_str(flow, params->arg) ||
        !_vm_str(flow, params->name)) {
        return _abort(flow);
    }

    _thread_starter_params_t thread_params = {
        .sync = MUTEX_INIT_LOCKED,
        .stack = params->bpf_stack,
        .stack_size = params->bpf_stack_size,
        .flow = flow,
        .vm_func = params->vm_func,
        .arg = params->arg,
    };

    /* Counted before the thread exists: main() must not destroy the
     * container between this helper returning and the thread's flow starting */
    atomic_fetch_add(&_vm_threads, 1);
    kernel_pid_t res = thread_create(params->os_stack, params->os_stack_size, params->prio, 0,
                                     &_thread_starter, (void *)&thread_params,
                                     params->name);
    if (res <= 0) {
        atomic_fetch_sub(&_vm_threads, 1);
        return (uint32_t)res;
    }
    mutex_lock(&thread_params.sync);
    thread_yield_higher();
    return (uint32_t)res;
}

f12r_call_t femto_container_user_helper(uint32_t num)
{
    switch (num) {
    case BPF_FUNC_USER_TEST_HELPER:
        return &user_test_helper;
    case BPF_FUNC_USER_FP_DISPATCH:
        return &user_fp_dispatch;
    case BPF_FUNC_MUTEX_NEW:
        return &user_bpf_mutex_new;
    case BPF_FUNC_MUTEX_LOCK:
        return &user_bpf_mutex_lock;
    case BPF_FUNC_MUTEX_UNLOCK:
        return &user_bpf_mutex_unlock;
    case BPF_FUNC_WAIT_MS:
        return &user_bpf_wait_ms;
    case BPF_FUNC_THREAD_NEW:
        return &user_bpf_thread_new;
    default:
        return NULL;
    }
}
#else
int femto_example_vm_threads_running(void)
{
    return 0;
}
#endif
