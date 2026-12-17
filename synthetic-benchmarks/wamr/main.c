/*
 * SPDX-FileCopyrightText: 2020 TU Bergakademie Freiberg Karl Fessel
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include "ztimer.h"
#include "periph/pm.h"

#include "blob/benchmark.wasm.h"

#include "metric_logging.h"
#include "wamr_stlg.h"

bool iwasm_runtime_init(void);
void iwasm_runtime_destroy(void);

/* wamr_run is a very direct interpretation of "i like to have a wamr_run" */
int wamr_run(void *bytecode, size_t bytecode_len, int argc, char **argv);

/* wamr_run_cp creates a copy bytecode and argv
 * if argc is 0 it is set to 1 and argv[0] is set to ""
 * to create some space for a return value */
int wamr_run_cp(const void *bytecode, size_t bytecode_len, int argc, const char **argv);


#ifndef BENCH_ITERATIONS
#define BENCH_ITERATIONS 5
#endif

int main(void)
{
    ztimer_init();
    LOG_STAGE_INIT();

    ztimer_sleep(ZTIMER_USEC, 3000000);

    printf("=== Benchmark Begins ===\n");
    LOG_RUNTIME_HEADER();
    LOG_MALLOC_HEADER();

    for (int i = 0; i < BENCH_ITERATIONS; i++) {
        LOG_MALLOC_ITERATION(i);
        LOG_MALLOC_BEGIN();
        LOG_RUNTIME_ITERATION(i);
        LOG_RUNTIME_BEGIN_INIT();

        bool init_successful = iwasm_runtime_init();

        LOG_RUNTIME_END_INIT();

        if(!init_successful) {
            printf("Error when initializing iwasm runtime");
        }

        bool correct = wamr_run_cp(benchmark_wasm, benchmark_wasm_len, 0, NULL);
        LOG_RUNTIME_CORRECT(correct);
        LOG_RUNTIME_PRINT_ROW();

        iwasm_runtime_destroy();

        LOG_MALLOC_END();
        LOG_MALLOC_PRINT_ROW();
    }

    LOG_STAGE_PRINT();
    LOG_MEMORY_PRINT();
    printf("=== Benchmark End ===\n");
    /* Power off to prevent hanging */
    pm_off();
}

