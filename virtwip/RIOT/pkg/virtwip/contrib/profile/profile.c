/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 *
 * @file
 * @brief   VM profile: interpreter counters per thread and the vmprof shell
 *          command
 *
 * @author  Anonymous Author(s)
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"
#include "irq.h"
#include "sched.h"
#include "schedstatistics.h"
#include "shell.h"
#include "thread.h"
#include "time_units.h"

#include "virtwip_profile.h"

/* DWT cycle counter where the core has one, µs otherwise */
#if defined(DWT_CTRL_CYCCNTENA_Msk) && defined(CoreDebug_DEMCR_TRCENA_Msk)
#  define _CYCLES           1
#  define _TICKS_PER_US     (CLOCK_CORECLOCK / US_PER_SEC)
#else
#  include "ztimer.h"
#  define _CYCLES           0
#  define _TICKS_PER_US     (1)
#endif

static f12r_stats_t _stats[KERNEL_PID_LAST + 1];
static uint64_t _cpu_at_reset[KERNEL_PID_LAST + 1];  /* runtime_us */

uint32_t f12r_stats_clock(void)
{
#if _CYCLES
    return DWT->CYCCNT;
#else
    return ztimer_now(ZTIMER_USEC);
#endif
}

void virtwip_profile_init(void)
{
#if _CYCLES
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif
}

f12r_stats_t *virtwip_profile_stats(void)
{
    return &_stats[thread_getpid()];
}

/* value / div, with one decimal if div > 1 (newlib nano's printf has no
 * 64-bit integers: print in two parts) */
static const char *_fmt(char *buf, size_t size, uint64_t value, uint32_t div)
{
    uint64_t v = (div > 1) ? (value * 10 + div / 2) / div : value;
    unsigned decimal = (div > 1) ? (unsigned)(v % 10) : 0;
    int len;

    if (div > 1) {
        v /= 10;
    }
    if (v >= 1000000000) {
        len = snprintf(buf, size, "%" PRIu32 "%09" PRIu32,
                       (uint32_t)(v / 1000000000), (uint32_t)(v % 1000000000));
    }
    else {
        len = snprintf(buf, size, "%" PRIu32, (uint32_t)v);
    }
    if (div > 1 && len > 0 && (size_t)len < size) {
        snprintf(buf + len, size - len, ".%u", decimal);
    }
    return buf;
}

static void _print_row(unsigned pid, const char *name, uint64_t cpu_us,
                       uint64_t interp_us, uint64_t instructions, uint32_t div)
{
    char b[4][24];
    uint64_t glue_us = (cpu_us > interp_us) ? cpu_us - interp_us : 0;

    printf("%3u %-16.16s %12s %12s %12s %12s\n", pid, name ? name : "",
           _fmt(b[0], sizeof(b[0]), cpu_us, div),
           _fmt(b[1], sizeof(b[1]), interp_us, div),
           _fmt(b[2], sizeof(b[2]), glue_us, div),
           _fmt(b[3], sizeof(b[3]), instructions, div));
}

static int _vmprof(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "reset") == 0) {
        unsigned state = irq_disable();
        memset(_stats, 0, sizeof(_stats));
        for (unsigned pid = 0; pid <= KERNEL_PID_LAST; pid++) {
            _cpu_at_reset[pid] = sched_pidlist[pid].runtime_us;
        }
        irq_restore(state);
        return 0;
    }
    uint32_t div = (argc > 1) ? strtoul(argv[1], NULL, 10) : 1;
    if (div == 0) {
        printf("usage: %s [reset | <divisor>]\n", argv[0]);
        return 1;
    }

    /* the shell's own CPU time is current only up to this command */
    printf("pid %-16s %12s %12s %12s %12s\n", "thread", "cpu us", "interp us",
           "glue us", "instructions");
    uint64_t cpu_total = 0, interp_total = 0, instr_total = 0;
    for (unsigned pid = KERNEL_PID_FIRST; pid <= KERNEL_PID_LAST; pid++) {
        const thread_t *t = thread_get(pid);
        /* the idle thread's time is not work */
        if (t == NULL || t->priority == THREAD_PRIORITY_IDLE) {
            continue;
        }
        unsigned state = irq_disable();
        uint64_t cpu_us = sched_pidlist[pid].runtime_us - _cpu_at_reset[pid];
        f12r_stats_t s = _stats[pid];
        irq_restore(state);
        uint64_t interp_us = s.time / _TICKS_PER_US;

        _print_row(pid, thread_get_name(t), cpu_us, interp_us, s.instructions, div);
        cpu_total += cpu_us;
        interp_total += interp_us;
        instr_total += s.instructions;
    }
    _print_row(0, "total", cpu_total, interp_total, instr_total, div);
    return 0;
}

SHELL_COMMAND(vmprof, "VM profile: vmprof [reset | <divisor, e.g. round trips>]",
              _vmprof);

/** @} */
