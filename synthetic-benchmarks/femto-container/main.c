/*
 * Copyright (c) 2021 Koen Zandberg
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

/**
 * @ingroup     examples
 * @{
 *
 * @file
 * @brief       BPF tutorial 1 example
 *
 * @author      Koen Zandberg <koen.zandberg@inria.fr>
 *
 * @}
 */
#include <stdio.h>
#include <stdint.h>
#include "ztimer.h"

#include "femtocontainer/femtocontainer.h"
#include "metric_logging.h"

/* femto reads .rodata and the function table in place, so the image has to
 * be FC_IMAGE_ALIGNMENT (16) aligned. RIOT's BLOBS (xxd -i) give no alignment
 * guarantee: declaring the array aligned before the generated definition
 * makes the compiler apply it to the definition. */
extern const unsigned char benchmark_bin[] __attribute__((aligned(FC_IMAGE_ALIGNMENT)));
#include "blob/benchmark.bin.h"

// typedef struct {
//   int32_t payload;
// } context;
//
// static context ctx = {
//   .payload = -1
// };

#ifndef BENCH_ITERATIONS
#define BENCH_ITERATIONS 5
#endif

/* The flow stack has to be 8-byte aligned and a multiple of 8 bytes */
#define BENCH_STACK_SIZE (((FEMTO_CONTAINER_STACK_SIZE) + 7) & ~7)

/* Pre-allocated stack for the virtual machine */
static uint8_t _stack[BENCH_STACK_SIZE] __attribute__((aligned(8))) = { 0 };

static void _print_status(int code)
{
    switch (code) {
        case FC_OK:
            puts("Femto-Container: OK");
            break;
        case FC_ILLEGAL_INSTRUCTION:
            puts("Femto-Container error: illegal instruction");
            break;
        case FC_ILLEGAL_MEM:
            puts("Femto-Container error: illegal memory access");
            break;
        case FC_ILLEGAL_JUMP:
            puts("Femto-Container error: illegal jump");
            break;
        case FC_ILLEGAL_CALL:
            puts("Femto-Container error: illegal call");
            break;
        case FC_ILLEGAL_LEN:
            puts("Femto-Container error: illegal length");
            break;
        case FC_ILLEGAL_REGISTER:
            puts("Femto-Container error: illegal register");
            break;
        case FC_NO_RETURN:
            puts("Femto-Container error: no return from program");
            break;
        case FC_OUT_OF_BRANCHES:
            puts("Femto-Container error: out of branches");
            break;
        case FC_ILLEGAL_DIV:
            puts("Femto-Container error: illegal division");
            break;
        case FC_CALL_DEPTH_LIMIT:
            puts("Femto-Container error: reached max call depth");
            break;
        case FC_OUT_OF_STACK:
            puts("Femto-Container error: out of stack");
            break;
        case FC_MISSING_PREFLIGHT:
            puts("Femto-Container error: no preflight validation performed");
            break;
        case FC_ILLEGAL_ENTRY_POINT:
            puts("Femto-Container error: the entry function passed to f12r_execute does not exist in the eBPF program");
            break;
        case FC_ABORT:
            puts("Femto-Container error: aborted");
            break;
        case FC_IRQ_DISABLED:
            puts("Femto-Container error: executed with IRQs disabled");
            break;
        case FC_ILLEGAL_IMAGE:
            puts("Femto-Container error: wrong image magic or version");
            break;
        default:
            printf("Femto-Container: unknown status code %d\n", code);
            break;
    }
}

int main(void)
{

    ztimer_init();
    ztimer_sleep(ZTIMER_USEC, 3000000); // sleep for 3 seconds, so that a uart connection can be established

    printf("=== Benchmark Begins ===\n");
    LOG_RUNTIME_HEADER();
    LOG_MALLOC_HEADER();

    for (int i=0; i < BENCH_ITERATIONS; i++) {
        LOG_MALLOC_ITERATION(i);
        LOG_MALLOC_BEGIN();
        LOG_RUNTIME_ITERATION(i);

        /* Define the application */
        f12r_t f12r_container = {
            .application = benchmark_bin,             /* The benchmark image */
            .application_len = sizeof(benchmark_bin), /* Length of the application */
            .mutable_data = NULL,                     /* NULL: femto allocates .data/.bss */
            .mutable_data_len = 0,
        };

        /* One flow per execution */
        f12r_flow_t flow = {
            .f12r = &f12r_container,
            .stack = _stack,                          /* Preallocated stack */
            .stack_size = sizeof(_stack),             /* And the length */
            .branch_limit = 0,                        /* 0: unlimited */
        };

        int64_t result = 0;
        int res;

        /* The image has to pass the preflight check before f12r_setup(),
         * which applies its relocations. Load (preflight) and init (setup)
         * are timed separately, as before. */
        LOG_RUNTIME_BEGIN_LOAD();
        if ((res = f12r_verify_preflight(&f12r_container)) != FC_OK) {
            _print_status(res);
            continue;
        }
        LOG_RUNTIME_END_LOAD();

        LOG_RUNTIME_BEGIN_INIT();
        f12r_setup(&f12r_container);
        LOG_RUNTIME_END_INIT();

        LOG_RUNTIME_BEGIN_EXECUTE();
        if ((res = f12r_execute(&flow, NULL, 0, &result, "main")) != FC_OK) {
            f12r_destroy(&f12r_container);
            _print_status(res);
            continue;
        }
        LOG_RUNTIME_END_EXECUTE();
#ifdef LOG_MEMORY
        /* femto needs a non-empty flow stack even if no frame uses it */
        LOG_MEMORY_STACK(flow.stack_max ? flow.stack_max : 8);
#endif

        // The benchmarks return 1 if they succeed.
        LOG_RUNTIME_CORRECT((result == 1));
        LOG_RUNTIME_PRINT_ROW();
        LOG_MALLOC_END();
        f12r_destroy(&f12r_container);
        LOG_MALLOC_PRINT_ROW();
    }
    LOG_MEMORY_PRINT();
    printf("=== Benchmark End ===\n");
    return 0;
}
