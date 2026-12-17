/*
 * SPDX-FileCopyrightText: 2026 Anonymous Author(s)
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @{
 * @file
 * @brief   VM profile (module virtwip_profile)
 *
 * Builds femto with FEMTO_CONTAINER_STATS and counts, per thread, the VM
 * instructions executed and the time in the interpreter (without helpers).
 * With the thread's CPU time (schedstatistics) the shell command `vmprof`
 * splits it into interpreter and glue: everything else the thread ran, i.e.
 * helpers, flow calls, the sock and netdev glue, drivers and on application
 * threads the application. `vmprof <n>` divides by n (e.g. the round trips
 * since the last `vmprof reset`). Times in µs; the interpreter clock is the
 * DWT cycle counter on Cortex-M, ZTIMER_USEC elsewhere.
 *
 * The counting slows the VM down a little: compare instructions across
 * builds, times only between profiling builds. Interrupts count for the
 * thread they interrupt.
 */

#ifndef VIRTWIP_PROFILE_H
#define VIRTWIP_PROFILE_H

#include "femtocontainer/femtocontainer.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   Start the clock (cycle counter)
 */
void virtwip_profile_init(void);

/**
 * @brief   The calling thread's counters, for f12r_flow_t::stats
 */
f12r_stats_t *virtwip_profile_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* VIRTWIP_PROFILE_H */
/** @} */
