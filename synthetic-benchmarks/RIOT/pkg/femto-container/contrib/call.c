/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "femtocontainer/femtocontainer.h"
#include "femto_contrib.h"
#include "builtin_shared.h"

#define ARG1 ((uintptr_t)regs[1])
#define ARG2 ((uintptr_t)regs[2])
#define ARG3 ((uintptr_t)regs[3])
#define ARG4 ((uintptr_t)regs[4])
#define ARG5 ((uintptr_t)regs[5])

uint32_t f12r_vm_abort(f12r_flow_t *flow, uint64_t *regs)
{
    (void) regs;
    flow->flow_flags |= FC_FLOW_ABORT;
    return 0;
}

uint32_t f12r_vm_abort_with_msg(f12r_flow_t *flow, uint64_t *regs)
{
    printf("%s", (char *)ARG1);
    flow->flow_flags |= FC_FLOW_ABORT;
    return 0;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"

uint32_t f12r_vm_printf(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    /* cast to uintptr_t first is necessary for <64 bit architectures
     * but it breaks the llu and lld formats */
    return printf((const char *)ARG1, ARG2, ARG3, ARG4, ARG5);
}

uint32_t f12r_vm_sprintf(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    /* cast to uintptr_t first is necessary for <64 bit architectures
     * but it breaks the llu and lld formats */
    return sprintf((char *)ARG1, (const char *)ARG2, ARG3, ARG4, ARG5);
}

#pragma GCC diagnostic pop


uint32_t f12r_vm_atio(f12r_flow_t *flow, uint64_t *regs)
{
    (void)flow;
    return atoi((const char *)ARG1);
}

/* The range of len bytes at VM address addr, as a host pointer, if the flow
 * may access all of it with the rights in type, else NULL. VM addresses and
 * lengths are 64 bit: on a 32-bit host, a cast would drop the upper half. */
static void *_vm_range(const f12r_flow_t *flow, uint64_t addr, uint64_t len,
                       uint8_t type)
{
    if ((addr > UINTPTR_MAX) || (len > SIZE_MAX)) {
        return NULL;
    }
    void *ptr = (void *)(uintptr_t)addr;
    return f12r_check_access(flow, ptr, (size_t)len, type) ? ptr : NULL;
}

/* memcpy() and memmove(): regs[1] dst, regs[2] src, regs[3] n */
static uint32_t _vm_move(f12r_flow_t *flow, uint64_t *regs)
{
    if (regs[3] == 0) {
        /* accesses nothing; the region check would reject a 0-byte range
         * at the end of a region */
        return 0;
    }
    void *dst = _vm_range(flow, regs[1], regs[3], FC_MEM_REGION_WRITE);
    const void *src = _vm_range(flow, regs[2], regs[3], FC_MEM_REGION_READ);

    if ((dst == NULL) || (src == NULL)) {
        flow->flow_flags |= FC_FLOW_ABORT;
        return 0;
    }
    /* memmove() for both: overlapping ranges from the VM must not be
     * undefined behaviour on the host */
    memmove(dst, src, (size_t)regs[3]);
    return 0;
}

static uint32_t f12r_vm_memcpy(f12r_flow_t *flow, uint64_t *regs)
{
    return _vm_move(flow, regs);
}

static uint32_t f12r_vm_memmove(f12r_flow_t *flow, uint64_t *regs)
{
    return _vm_move(flow, regs);
}

/* regs[1] s, regs[2] c, regs[3] n */
static uint32_t f12r_vm_memset(f12r_flow_t *flow, uint64_t *regs)
{
    if (regs[3] == 0) {
        return 0;
    }
    void *s = _vm_range(flow, regs[1], regs[3], FC_MEM_REGION_WRITE);

    if (s == NULL) {
        flow->flow_flags |= FC_FLOW_ABORT;
        return 0;
    }
    memset(s, (unsigned char)regs[2], (size_t)regs[3]);
    return 0;
}

f12r_call_t f12r_get_external_call(uint32_t num)
{
    f12r_call_t helper = NULL;
    switch(num) {
        case BPF_FUNC_BUILTIN_ABORT:
            helper = &f12r_vm_abort;
            break;
        case BPF_FUNC_BUILTIN_ABORT_WITH_MSG:
            helper = &f12r_vm_abort_with_msg;
            break;
        case BPF_FUNC_BUILTIN_PRINTF:
            helper = &f12r_vm_printf;
            break;
        case BPF_FUNC_BUILTIN_SPRINTF:
            helper = &f12r_vm_sprintf;
            break;
        case BPF_FUNC_BUILTIN_ATIO:
            helper = &f12r_vm_atio;
            break;
        case BPF_FUNC_BUILTIN_MEMCPY:
            helper = &f12r_vm_memcpy;
            break;
        case BPF_FUNC_BUILTIN_MEMMOVE:
            helper = &f12r_vm_memmove;
            break;
        case BPF_FUNC_BUILTIN_MEMSET:
            helper = &f12r_vm_memset;
            break;
        default:
            break;
    }
#ifdef FEMTO_CONTAINER_USER_HELPER
    if (helper == NULL) {
        helper = femto_container_user_helper(num);
    }
#endif
    return helper;
}
