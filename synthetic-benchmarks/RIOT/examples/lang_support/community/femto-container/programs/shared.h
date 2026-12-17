/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/* __bpf_shared_ptr(): 8-byte pointer fields on both sides of the border */
#include "builtin_shared.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t (*user_helper_function_t)(void);

typedef struct {
    __bpf_shared_ptr(user_helper_function_t, fp);
} call_ctx_t;

#define SYS_MUTEX_T_SIZE (8)

typedef struct { uint8_t padding[SYS_MUTEX_T_SIZE]; } sys_mutex_t;

typedef struct {
    __bpf_shared_ptr(char *, bpf_stack);
    uint16_t bpf_stack_size;
    __bpf_shared_ptr(char *, os_stack);
    uint16_t os_stack_size;
    uint16_t prio;
    __bpf_shared_ptr(char *, vm_func);
    __bpf_shared_ptr(void *, arg);
    __bpf_shared_ptr(const char *, name);
} bpf_thread_info_t;

/* Application helper IDs (user_helper.c). The builtins (builtin_shared.h,
 * 0x100001-0x100008) are resolved first, so keep clear of that range. */
enum {
    BPF_FUNC_USER_TEST_HELPER = 0x200001,
    BPF_FUNC_USER_FP_DISPATCH = 0x200002,
    BPF_FUNC_MUTEX_NEW        = 0x200003,
    BPF_FUNC_MUTEX_LOCK       = 0x200004,
    BPF_FUNC_MUTEX_UNLOCK     = 0x200005,
    BPF_FUNC_WAIT_MS          = 0x200006,
    BPF_FUNC_THREAD_NEW       = 0x200007,
};

#ifdef __cplusplus
}
#endif
