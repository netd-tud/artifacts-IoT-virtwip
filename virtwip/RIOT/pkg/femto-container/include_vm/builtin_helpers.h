#ifndef FEMTO_HELPERS_H
#define FEMTO_HELPERS_H

#include <stdint.h>
#include "builtin_shared.h"

static void (*bpf_builtin_abort)(void) = (void *) BPF_FUNC_BUILTIN_ABORT;
static void (*bpf_builtin_abort_with_msg)(const char *msg) = (void *) BPF_FUNC_BUILTIN_ABORT_WITH_MSG;
static void (*bpf_builtin_printf)(const char *fmt, ...) = (void *) BPF_FUNC_BUILTIN_PRINTF;
static void (*bpf_builtin_sprintf)(char *s, const char *fmt, ...) = (void *) BPF_FUNC_BUILTIN_SPRINTF;
static int32_t (*bpf_builtin_atoi)(const char *s) = (void *) BPF_FUNC_BUILTIN_ATIO;

/* memcpy(), memmove() and memset() run natively on the host. They check the
 * whole range once against the flow's memory regions (each range must lie in
 * one region) and abort the flow (FC_ABORT) if it is not accessible. They
 * return nothing: a helper's result is 32 bits wide and cannot hold a
 * pointer. memcpy() also handles overlapping ranges. */
static void (*bpf_builtin_memcpy)(void *dst, const void *src, size_t n) = (void *) BPF_FUNC_BUILTIN_MEMCPY;
static void (*bpf_builtin_memmove)(void *dst, const void *src, size_t n) = (void *) BPF_FUNC_BUILTIN_MEMMOVE;
static void (*bpf_builtin_memset)(void *s, int c, size_t n) = (void *) BPF_FUNC_BUILTIN_MEMSET;
#endif
