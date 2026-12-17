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
 * @brief       Femto-Container example: runs main_func() of the program
 *              selected with PROGRAM=<name> (see programs/)
 *
 * @author      Koen Zandberg <koen.zandberg@inria.fr>
 *
 * @}
 */
#include <stdio.h>
#include <stdint.h>
#include "ztimer.h"

#include "femtocontainer/femtocontainer.h"
#include "programs/shared.h"

/* femto reads .rodata and the function table in place, so the image has to
 * be FC_IMAGE_ALIGNMENT (16) aligned. RIOT's BLOBS (xxd -i) give no alignment
 * guarantee: declaring the array aligned before the generated definition
 * makes the compiler apply it to the definition. */
extern const unsigned char program_bin[] __attribute__((aligned(FC_IMAGE_ALIGNMENT)));
#include "blob/program.bin.h"

/* user_helper.c: VM threads that have not finished yet */
int femto_example_vm_threads_running(void);

/* The flow stack has to be 8-byte aligned and a multiple of 8 bytes */
#define EXAMPLE_STACK_SIZE (((FEMTO_CONTAINER_STACK_SIZE) + 7) & ~7)

/* Pre-allocated stack for the virtual machine */
static uint8_t _stack[EXAMPLE_STACK_SIZE] __attribute__((aligned(8)));

uint32_t test_function(void) {
    printf("This is the test function!\n");
    return 1337;
}

/* Passed to main_func() (used by fp_dispatch_helper) */
static call_ctx_t ctx = { .fp = &test_function };

/* Define the application */
static f12r_t f12r_container = {
    .application = program_bin,             /* The program image */
    .application_len = sizeof(program_bin), /* Length of the application */
    .mutable_data = NULL,                   /* NULL: femto allocates .data/.bss */
    .mutable_data_len = 0,
};

/* One flow per concurrent execution: the VM threads get their own */
static f12r_flow_t main_flow = {
    .f12r = &f12r_container,
    .stack = _stack,                        /* Preallocated stack */
    .stack_size = sizeof(_stack),           /* And the length */
    .branch_limit = 0,                      /* 0: unlimited */
};

static int64_t result = 0;

int main(void)
{
    int res;

    puts("=== Program Start ===");

    /* The image has to pass the preflight check before f12r_setup(), which
     * applies its relocations */
    puts("\tFemto Preflight");
    /* femto prints the reason of a failed check or execution itself */
    if ((res = f12r_verify_preflight(&f12r_container)) != FC_OK) {
        puts("=== Program End ===");
        return 1;
    }

    puts("\tFemto Setup");
    f12r_setup(&f12r_container);

    puts("\tFemto Start Execution");
    res = f12r_execute(&main_flow, &ctx, sizeof(ctx), &result, "main_func");
    if (res == FC_OK) {
        printf("\tFemto Completed Execution (returned %ld)\n", (long)result);
    }

    /* VM threads (threads.c) may still use the container: wait for them, and
     * f12r_destroy() refuses while one of their flows is executing */
    while (femto_example_vm_threads_running() || (f12r_destroy(&f12r_container) != 0)) {
        ztimer_sleep(ZTIMER_MSEC, 100);
    }
    puts("\tFemto Destroyed");

    puts("=== Program End ===");
    return (res == FC_OK) ? 0 : 1;
}
