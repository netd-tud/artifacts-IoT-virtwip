/* Common main.c for the benchmarks

   Copyright (C) 2014 Embecosm Limited and University of Bristol
   Copyright (C) 2018-2019 Embecosm Limited

   Contributor: James Pallister <james.pallister@bristol.ac.uk>
   Contributor: Jeremy Bennett <jeremy.bennett@embecosm.com>

   This file is part of Embench and was formerly part of the Bristol/Embecosm
   Embedded Benchmark Suite.

   SPDX-License-Identifier: GPL-3.0-or-later */

#include "support.h"
#include "ztimer.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "metric_logging.h"

#ifndef BENCH_ITERATIONS
#  define BENCH_ITERATIONS 5
#endif

int main(void)
{
    bool correct;

    ztimer_init();
    ztimer_sleep(ZTIMER_USEC, 3000000); // sleep for 3 seconds, so that a uart
                                        // connection can be established

    printf("=== Benchmark Begins ===\n");
    LOG_RUNTIME_HEADER();
    LOG_MALLOC_HEADER();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        LOG_MALLOC_ITERATION(i);
        LOG_MALLOC_BEGIN();
        LOG_RUNTIME_ITERATION(i);
        LOG_RUNTIME_BEGIN_INIT();
        LOG_RUNTIME_END_INIT();
        LOG_RUNTIME_BEGIN_LOAD();
        LOG_RUNTIME_END_LOAD();
        LOG_RUNTIME_BEGIN_EXECUTE();

        correct = benchmark();

        LOG_RUNTIME_END_EXECUTE();
        LOG_RUNTIME_CORRECT(correct);
        LOG_RUNTIME_PRINT_ROW();
        LOG_MALLOC_END();
        LOG_MALLOC_PRINT_ROW();
    }

    LOG_MEMORY_PRINT();
    printf("=== Benchmark End ===\n");

    return (!correct);
}
