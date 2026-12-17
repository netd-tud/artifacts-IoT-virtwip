// #ifdef FEMTO_CONTAINER_USER_HELPER
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "irq.h"
#include "mutex.h"
#include "sched.h"
#include "sema.h"
#include "shared.h"
#include "thread.h"
#include "ztimer.h"

#include "net/netif.h"
#include "sock_types.h"
#include "lwip_init_devs.h"
#include "virtwip_glue.h"
#include "virtwip_sync.h"
#include "flow_pool.h"
#ifdef MODULE_VIRTWIP_PROFILE
#include "virtwip_profile.h"
#endif

#include "femtocontainer/femtocontainer.h"
#include "lwip/api.h"
#include "lwip/netif.h"
#include "lwip/netif/compat.h"
#include "lwip/netif/netdev.h"

#define ARG1 (uintptr_t)regs[1]
#define ARG2 (uintptr_t)regs[2]
#define ARG3 (uintptr_t)regs[3]
#define ARG4 (uintptr_t)regs[4]

/* Ztimer Helper */
static uint32_t femtoh_now_ms(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    return ztimer_now(ZTIMER_MSEC);
}

/* Sync objects: the VM passes handles (virtwip_sync.h). A handle that does
 * not resolve (0, forged, freed) or an object freed while in use stops the
 * flow. Upper bits set in the 64-bit register make the handle invalid. */
#define HANDLE  ((regs[1] <= UINT16_MAX) ? (uint32_t)regs[1] : 0)

static uint32_t _abort_flow(f12r_flow_t *flow, const char *what, uint64_t handle,
                            const char *why)
{
    printf("virtwip: %s handle 0x%" PRIx64 " %s\n", what, handle, why);
    flow->flow_flags |= FC_FLOW_ABORT;
    return UINT32_MAX;
}

static uint32_t _abort_vm_ptr(f12r_flow_t *flow, const char *what, uint64_t addr,
                              const char *why)
{
    printf("virtwip: %s at 0x%" PRIx64 " %s\n", what, addr, why);
    flow->flow_flags |= FC_FLOW_ABORT;
    return UINT32_MAX;
}

/* After a VM fault (virtwip_vm_fail()) every helper call ends up here or,
 * if it was blocked when the VM failed, aborts after waking */
static uint32_t _abort_vm_failed(f12r_flow_t *flow)
{
    flow->flow_flags |= FC_FLOW_ABORT;
    return UINT32_MAX;
}

static uint32_t femtoh_vm_failed(f12r_flow_t *flow, uint64_t *regs)
{
    (void)regs;
    return _abort_vm_failed(flow);
}

static uint32_t _free_result(f12r_flow_t *flow, const char *what, uint64_t handle,
                             int res)
{
    if (res == -EINVAL) {
        return _abort_flow(flow, what, handle, "is invalid");
    }
    if (res == -EBUSY) {
        return _abort_flow(flow, what, handle, "freed while in use");
    }
    return 0;
}

/* Mutex Helper */
static uint32_t femtoh_mutex_new(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    return virtwip_mutex_new();
}

static uint32_t femtoh_mutex_free(f12r_flow_t *flow, uint64_t *regs)
{
    return _free_result(flow, "mutex", regs[1], virtwip_mutex_free(HANDLE));
}

static uint32_t femtoh_mutex_lock(f12r_flow_t *flow, uint64_t *regs)
{
    mutex_t *mutex = virtwip_mutex_get(HANDLE);
    if (mutex == NULL) {
        return _abort_flow(flow, "mutex", regs[1], "is invalid");
    }
    mutex_lock(mutex);
    if (virtwip_vm_failed()) {
        mutex_unlock(mutex);    /* pass the wakeup on */
        return _abort_vm_failed(flow);
    }
    return 0;
}

static uint32_t femtoh_mutex_unlock(f12r_flow_t *flow, uint64_t *regs)
{
    mutex_t *mutex = virtwip_mutex_get(HANDLE);
    if (mutex == NULL) {
        return _abort_flow(flow, "mutex", regs[1], "is invalid");
    }
    mutex_unlock(mutex);
    return 0;
}

/* Semaphore Helper */
static uint32_t femtoh_sem_new(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    return virtwip_sem_new((uint8_t)regs[1]);
}

static uint32_t femtoh_sem_free(f12r_flow_t *flow, uint64_t *regs)
{
    return _free_result(flow, "semaphore", regs[1], virtwip_sem_free(HANDLE));
}

static uint32_t femtoh_sem_signal(f12r_flow_t *flow, uint64_t *regs)
{
    sema_t *sem = virtwip_sem_get(HANDLE);
    if (sem == NULL) {
        return _abort_flow(flow, "semaphore", regs[1], "is invalid");
    }
    sema_post(sem);
    return 0;
}

static uint32_t femtoh_sem_wait_ms(f12r_flow_t *flow, uint64_t *regs)
{
    sema_t *sem = virtwip_sem_get(HANDLE);
    unsigned int count = (unsigned int)ARG2;

    if (sem == NULL) {
        return _abort_flow(flow, "semaphore", regs[1], "is invalid");
    }
    if (count != 0) {
        uint32_t start = ztimer_now(ZTIMER_MSEC);
        int res = sema_wait_timed_ztimer(sem, ZTIMER_MSEC, count);
        uint32_t stop = ztimer_now(ZTIMER_MSEC);
        if (virtwip_vm_failed()) {
            sema_post(sem);     /* pass the wakeup on */
            return _abort_vm_failed(flow);
        }
        if (res == -ETIMEDOUT) {
            return UINT32_MAX;
        }
        return stop - start;
    }
    else {
        sema_wait(sem);
        if (virtwip_vm_failed()) {
            sema_post(sem);     /* pass the wakeup on */
            return _abort_vm_failed(flow);
        }
        return 0;
    }
}

/* Mbox Helper */
static uint32_t femtoh_mbox_new(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    return virtwip_mbox_new();
}

static uint32_t femtoh_mbox_free(f12r_flow_t *flow, uint64_t *regs)
{
    return _free_result(flow, "mbox", regs[1], virtwip_mbox_free(HANDLE));
}

static uint32_t femtoh_mbox_post(f12r_flow_t *flow, uint64_t *regs)
{
    virtwip_mbox_t *mbox = virtwip_mbox_get(HANDLE);
    void *msg = (void *)ARG2;

    if (mbox == NULL) {
        return _abort_flow(flow, "mbox", regs[1], "is invalid");
    }
    msg_t m = { .content = { .ptr = msg }, .type = _MSG_SUCCESS };
    mbox_put(&mbox->mbox, &m);
    if (virtwip_vm_failed()) {
        return _abort_vm_failed(flow);  /* was blocked on a full mbox */
    }
    return 0;
}

static uint32_t femtoh_mbox_trypost(f12r_flow_t *flow, uint64_t *regs)
{
    virtwip_mbox_t *mbox = virtwip_mbox_get(HANDLE);
    void *msg = (void *)ARG2;

    if (mbox == NULL) {
        return _abort_flow(flow, "mbox", regs[1], "is invalid");
    }
    msg_t m = { .content = { .ptr = msg }, .type = _MSG_SUCCESS };
    return (uint32_t)mbox_try_put(&mbox->mbox, &m);
}

/* The VM's message slot (ARG2) is 8 bytes on every host and must be
 * writable by this flow: checked before waiting, written after */
static bool _msg_slot_ok(f12r_flow_t *flow, uint64_t *regs)
{
    return f12r_check_access(flow, (void *)ARG2, sizeof(bpfptr_t), FC_MEM_REGION_WRITE);
}

static uint32_t femtoh_mbox_fetch(f12r_flow_t *flow, uint64_t *regs)
{
    void *msg;

    if (!_msg_slot_ok(flow, regs)) {
        return _abort_flow(flow, "mbox", regs[1], "fetch into an invalid message slot");
    }
    uint32_t res = virtwip_mbox_fetch(HANDLE, &msg, (uint32_t)ARG3);
    if (virtwip_vm_failed()) {
        return _abort_vm_failed(flow);
    }
    if (res == VIRTWIP_MBOX_INVALID) {
        return _abort_flow(flow, "mbox", regs[1], "is invalid");
    }
    if (res != VIRTWIP_MBOX_TIMEOUT) {
        *(bpfptr_t *)ARG2 = (bpfptr_t)(uintptr_t)msg;
    }
    return res;
}

static uint32_t femtoh_mbox_tryfetch(f12r_flow_t *flow, uint64_t *regs)
{
    virtwip_mbox_t *mbox = virtwip_mbox_get(HANDLE);
    msg_t m;

    if (mbox == NULL) {
        return _abort_flow(flow, "mbox", regs[1], "is invalid");
    }
    if (!_msg_slot_ok(flow, regs)) {
        return _abort_flow(flow, "mbox", regs[1], "fetch into an invalid message slot");
    }
    if (mbox_try_get(&mbox->mbox, &m)) {
        assert(m.type == _MSG_SUCCESS);
        *(bpfptr_t *)ARG2 = (bpfptr_t)(uintptr_t)m.content.ptr;
        return 1;
    }
    return 0;
}

/* SYS_ARCH_PROTECT: one recursive lock for all of lwIP's protected sections
 * (lwIP allows nesting them), see virtwip_protect() */
static uint32_t femtoh_protect(f12r_flow_t *flow, uint64_t *regs)
{
    (void)regs;
    virtwip_protect();
    if (virtwip_vm_failed()) {
        virtwip_unprotect();    /* pass the wakeup on */
        return _abort_vm_failed(flow);
    }
    return 0;
}

static uint32_t femtoh_unprotect(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    virtwip_unprotect();
    return 0;
}

/* Thread Helper (sys_thread_new). The VM passes the entry function's and
 * the thread's name as strings in its memory: both are copied to the host.
 * The thread's BPF stack is a thread slot of the flow pool, never VM memory
 * (a VM-chosen stack would make any address range read/writable). */

#ifndef VIRTWIP_THREAD_STACKSIZE
/** Native stack of such a thread (the tcpip thread): it runs the interpreter
 * and the helpers. Its flow lives in the flow pool (thread slot), not on this
 * stack. nrf52840dk under the udp-bench-riot load (DEVELHELP build, ps): 668
 * B used. Half of THREAD_EXTRA_STACKSIZE_PRINTF on top of the default leaves
 * room for the helpers' error messages (printf), 1280 B on Cortex-M. */
#define VIRTWIP_THREAD_STACKSIZE    (THREAD_STACKSIZE_DEFAULT + \
                                     THREAD_EXTRA_STACKSIZE_PRINTF / 2)
#endif

/** Longest entry function or thread name, including the NUL */
#define VIRTWIP_THREAD_NAME_LEN     (32)

typedef struct {
    mutex_t sync;
    const char *vm_func;
    void *arg;
    int res;                /**< thread slot acquisition, set by the thread */
} _thread_starter_params_t;

static void *_thread_starter(void *params_ptr)
{
    _thread_starter_params_t *params = params_ptr;
    const char *vm_func = params->vm_func;
    void *arg = params->arg;
    f12r_flow_t *flow;

    /* On the new thread, so the slot's owner is this thread */
    int res = virtwip_flow_acquire_thread(&flow);
    params->res = res;
    mutex_unlock(&params->sync);    /* params is gone from here on */
    if (res != 0) {
        return NULL;
    }

#ifdef MODULE_VIRTWIP_PROFILE
    flow->stats = virtwip_profile_stats();
#endif
    /* arg goes to r1 only: a zero-length context grants no access */
    int64_t result;
    res = f12r_execute(flow, arg, 0, &result, vm_func);
    /* The tcpip thread never returns: lwIP cannot go on without it */
    virtwip_vm_fail(vm_func, res);

    return NULL;
}

/* Host memory, not taken from the VM: a native stack inside the lwIP heap
 * could be corrupted by the VM, and an overflow corrupts lwIP's objects.
 * The names live as long as the threads (RIOT keeps the name pointer). */
static char _thread_stacks[VIRTWIP_NUM_FLOWS_THREAD][VIRTWIP_THREAD_STACKSIZE]
    __attribute__((aligned(8)));
static char _thread_names[VIRTWIP_NUM_FLOWS_THREAD][VIRTWIP_THREAD_NAME_LEN];
static char _thread_funcs[VIRTWIP_NUM_FLOWS_THREAD][VIRTWIP_THREAD_NAME_LEN];
static unsigned _threads_used;

/* Copies the NUL-terminated string at VM address src to dst. Fails if a
 * byte is not readable for the flow or the string does not fit. */
static bool _copy_vm_string(const f12r_flow_t *flow, bpfptr_t src, char *dst,
                            size_t size)
{
    if (src != (uintptr_t)src) {
        return false;
    }
    for (size_t i = 0; i < size; i++) {
        const char *c = (const char *)(uintptr_t)(src + i);
        if (!f12r_check_access(flow, c, 1, FC_MEM_REGION_READ)) {
            return false;
        }
        dst[i] = *c;
        if (dst[i] == '\0') {
            return true;
        }
    }
    return false;
}

static uint32_t femtoh_thread_new(f12r_flow_t *flow, uint64_t *regs)
{
    const void *vm_params = (const void *)ARG1;
    if ((regs[1] != ARG1) ||
        !f12r_check_access(flow, vm_params, sizeof(virtwip_thread_info_t),
                           FC_MEM_REGION_READ)) {
        return _abort_vm_ptr(flow, "thread parameters", regs[1], "not readable");
    }
    virtwip_thread_info_t params;
    memcpy(&params, vm_params, sizeof(params));

    char name[VIRTWIP_THREAD_NAME_LEN];
    char func[VIRTWIP_THREAD_NAME_LEN];
    if (!_copy_vm_string(flow, params.name, name, sizeof(name))) {
        return _abort_vm_ptr(flow, "thread name", params.name, "is no string");
    }
    if (!_copy_vm_string(flow, params.vm_func, func, sizeof(func))) {
        return _abort_vm_ptr(flow, "thread function", params.vm_func, "is no string");
    }
    if (params.prio >= SCHED_PRIO_LEVELS) {
        printf("virtwip: thread %s: priority %u out of range\n", name, params.prio);
        return (uint32_t)-EINVAL;
    }
    if (params.stack_size > VIRTWIP_THREAD_BPF_STACKSIZE) {
        printf("virtwip: thread %s needs %u B of BPF stack "
               "(VIRTWIP_THREAD_BPF_STACKSIZE %u)\n",
               name, params.stack_size, (unsigned)VIRTWIP_THREAD_BPF_STACKSIZE);
        return (uint32_t)-ENOMEM;
    }

    unsigned irq_state = irq_disable();
    unsigned idx = _threads_used;
    if (idx < VIRTWIP_NUM_FLOWS_THREAD) {
        _threads_used++;
    }
    irq_restore(irq_state);
    if (idx >= VIRTWIP_NUM_FLOWS_THREAD) {
        printf("virtwip: no stack for thread %s (VIRTWIP_NUM_FLOWS_THREAD)\n", name);
        return (uint32_t)-ENOMEM;
    }
    memcpy(_thread_names[idx], name, sizeof(name));
    memcpy(_thread_funcs[idx], func, sizeof(func));

    _thread_starter_params_t thread_params = {
        .sync = MUTEX_INIT_LOCKED,
        .vm_func = _thread_funcs[idx],
        .arg = (void *)(uintptr_t)params.arg,
    };

    kernel_pid_t res = thread_create(_thread_stacks[idx], sizeof(_thread_stacks[idx]),
                                     params.prio, 0,
                                     &_thread_starter, (void *)&thread_params,
                                     _thread_names[idx]);
    if (res <= 0) {
        return (uint32_t)res;
    }

    /* wait until the thread has its slot */
    mutex_lock(&thread_params.sync);
    if (thread_params.res != 0) {
        printf("virtwip: no flow slot for thread %s (%d)\n", name, thread_params.res);
        return (uint32_t)thread_params.res;
    }

    thread_yield_higher();
    return (uint32_t)res;
}

static uint32_t femtoh_thread_getpid(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    (void)regs;
    return thread_getpid();
}

static uint32_t femtoh_call_netconn_cb(f12r_flow_t *flow, uint64_t *regs)
{
    struct netconn *conn = (struct netconn *)ARG1;
    if (((uintptr_t)conn != regs[1]) ||
        !f12r_check_access(flow, conn, sizeof(*conn), FC_MEM_REGION_READ)) {
        return _abort_vm_ptr(flow, "netconn", regs[1], "is not readable");
    }
    enum netconn_evt evt = (enum netconn_evt)ARG2;
    int len = (int)ARG3;
    netconn_cb(conn, evt, len);
    return 0;
}

/* lwIP calls netif->init and netif->linkoutput through these helpers. The
 * function pointers in struct netif are VM memory: ignore them (ARG1) and
 * call the functions the host keeps for the netif. A netif the host did not
 * add stops the flow. */
static lwip_netif_t *_host_netif(f12r_flow_t *flow, uint64_t addr)
{
    lwip_netif_t *compat_netif = lwip_netif_from_vm((struct netif *)(uintptr_t)addr);
    if (compat_netif == NULL) {
        _abort_vm_ptr(flow, "netif", addr, "is unknown");
    }
    return compat_netif;
}

static uint32_t femtoh_call_fp_netif_init_fn(f12r_flow_t *flow, uint64_t *regs)
{
    lwip_netif_t *compat_netif = _host_netif(flow, regs[2]);
    if (compat_netif == NULL) {
        return UINT32_MAX;
    }
    /* once, from netif_add() (setup_netif()): a second run would initialize
     * the device and its locks again while in use */
    if (compat_netif->init_done) {
        return _abort_vm_ptr(flow, "netif", regs[2], "is already initialized");
    }
    compat_netif->init_done = true;
    return (uint32_t)lwip_netdev_init(compat_netif->vm_netif);
}

/* Builds the iolist of the pbuf chain at p, which the VM passed. Each pbuf
 * is copied once (the VM may change it meanwhile) and must lie in the flow's
 * memory, as must its payload: the driver sends from there. Returns the
 * number of segments, 0 for a chain longer than VIRTWIP_TX_MAX_SEGS, or -1
 * after aborting the flow for a pbuf or payload outside its memory. */
static int _pbuf_iolist(f12r_flow_t *flow, uint64_t p, iolist_t *iolist)
{
    unsigned n = 0;

    while (p != 0) {
        if (n == VIRTWIP_TX_MAX_SEGS) {
            return 0;
        }
        const struct pbuf *vm_q = (const struct pbuf *)(uintptr_t)p;
        struct pbuf q;
        if (((uintptr_t)vm_q != p) ||
            !f12r_check_access(flow, vm_q, sizeof(q), FC_MEM_REGION_READ)) {
            _abort_vm_ptr(flow, "pbuf", p, "is not readable");
            return -1;
        }
        memcpy(&q, vm_q, sizeof(q));
        if ((q.len != 0) &&
            !f12r_check_access(flow, q.payload, q.len, FC_MEM_REGION_READ)) {
            _abort_vm_ptr(flow, "pbuf payload", (uintptr_t)q.payload, "is not readable");
            return -1;
        }
        iolist[n] = (iolist_t){ .iol_base = q.payload, .iol_len = q.len };
        if (n > 0) {
            iolist[n - 1].iol_next = &iolist[n];
        }
        n++;
        p = (uintptr_t)q.next;
    }
    return (int)n;
}

/* Sends the pbuf chain p (VM pointer) on the netif at netif (VM pointer)
 * with the link output function the host keeps for it. Drops the frame if
 * the chain is empty or too long. */
static uint32_t _link_output(f12r_flow_t *flow, uint64_t netif, uint64_t p)
{
    iolist_t iolist[VIRTWIP_TX_MAX_SEGS];

    lwip_netif_t *compat_netif = _host_netif(flow, netif);
    if (compat_netif == NULL) {
        return UINT32_MAX;
    }
    int n = _pbuf_iolist(flow, p, iolist);
    if (n < 0) {
        return UINT32_MAX;
    }
    if ((n == 0) || (compat_netif->linkoutput == NULL)) {
        return (uint32_t)ERR_BUF;
    }
    return (uint32_t)compat_netif->linkoutput(compat_netif, iolist);
}

static uint32_t femtoh_call_fp_netif_linkoutput_fn(f12r_flow_t *flow, uint64_t *regs)
{
    return _link_output(flow, regs[2], regs[3]);
}

/* SLIP has no link layer: netif->output / netif->output_ip6 (netif, p,
 * address) send the IP packet like the link output */
#if VIRTWIP_SLIPDEV && LWIP_IPV4
static uint32_t femtoh_call_slip_output4(f12r_flow_t *flow, uint64_t *regs)
{
    return _link_output(flow, regs[1], regs[2]);
}
#endif /* VIRTWIP_SLIPDEV && LWIP_IPV4 */

#if VIRTWIP_SLIPDEV && LWIP_IPV6
static uint32_t femtoh_call_slip_output6(f12r_flow_t *flow, uint64_t *regs)
{
    return _link_output(flow, regs[1], regs[2]);
}
#endif /* VIRTWIP_SLIPDEV && LWIP_IPV6 */

f12r_call_t femto_container_user_helper(uint32_t num)
{
    if (virtwip_vm_failed()) {
        return &femtoh_vm_failed;
    }
    switch (num) {
    case BPF_FUNC_NOW_MS:
        return &femtoh_now_ms;
    case BPF_FUNC_MUTEX_NEW:
        return &femtoh_mutex_new;
    case BPF_FUNC_MUTEX_FREE:
        return &femtoh_mutex_free;
    case BPF_FUNC_MUTEX_LOCK:
        return &femtoh_mutex_lock;
    case BPF_FUNC_MUTEX_UNLOCK:
        return &femtoh_mutex_unlock;
    case BPF_FUNC_SEM_NEW:
        return &femtoh_sem_new;
    case BPF_FUNC_SEM_FREE:
        return &femtoh_sem_free;
    case BPF_FUNC_SEM_SIGNAL:
        return &femtoh_sem_signal;
    case BPF_FUNC_SEM_WAIT_MS:
        return &femtoh_sem_wait_ms;
    case BPF_FUNC_MBOX_NEW:
        return &femtoh_mbox_new;
    case BPF_FUNC_MBOX_FREE:
        return &femtoh_mbox_free;
    case BPF_FUNC_MBOX_POST:
        return &femtoh_mbox_post;
    case BPF_FUNC_MBOX_TRYPOST:
        return &femtoh_mbox_trypost;
    case BPF_FUNC_MBOX_FETCH:
        return &femtoh_mbox_fetch;
    case BPF_FUNC_MBOX_TRYFETCH:
        return &femtoh_mbox_tryfetch;
    case BPF_FUNC_PROTECT:
        return &femtoh_protect;
    case BPF_FUNC_UNPROTECT:
        return &femtoh_unprotect;
    case BPF_FUNC_THREAD_NEW:
        return &femtoh_thread_new;
    case BPF_FUNC_THREAD_GETPID:
        return &femtoh_thread_getpid;
    case BPF_FUNC_CALL_NETCONN_CB:
        return &femtoh_call_netconn_cb;
#if VIRTWIP_SLIPDEV && LWIP_IPV4
    case BPF_FUNC_CALL_SLIP_OUTPUT4:
        return &femtoh_call_slip_output4;
#endif /* VIRTWIP_SLIPDEV && LWIP_IPV4 */
#if VIRTWIP_SLIPDEV && LWIP_IPV6
    case BPF_FUNC_CALL_SLIP_OUTPUT6:
        return &femtoh_call_slip_output6;
#endif /* VIRTWIP_SLIPDEV && LWIP_IPV6 */
    case BPF_FUNC_CALL_FP_NETIF_INIT_FN:
        return &femtoh_call_fp_netif_init_fn;
    case BPF_FUNC_CALL_FP_NETIF_LINKOUTPUT_FN:
        return &femtoh_call_fp_netif_linkoutput_fn;
    default:
        return NULL;
    }
}
// #endif
