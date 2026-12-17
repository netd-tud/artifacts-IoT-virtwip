/*
 * Copyright (C) 2019 Intel Corporation.  All rights reserved.
 * Copyright (C) 2020 TU Bergakademie Freiberg Karl Fessel
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ztimer.h"

#include "wasm_export.h"

#include "metric_logging.h"
#include "wamr_stlg.h"


#ifndef WAMR_APP_STACK_SIZE
#define WAMR_APP_STACK_SIZE (8 * 1024)
#endif

#ifndef WAMR_APP_HEAP_SIZE
#define WAMR_APP_HEAP_SIZE (16 * 1024)
#endif

uint32_t load_program_begin = 0;

/* -------- Host (native) functions exposed to WASM modules -------- */
/* Return a pseudo-random 32-bit signed integer (lower 31 bits of rand()). */
static int32_t native_rand(void)
{
    return (int32_t)(rand() & 0x7fffffff);
}

/* Map of native symbols to expose. Export only rand (no seeding function). */
static NativeSymbol native_symbols[] = {
    { "rand",  native_rand,  "()i", NULL },
};

/* execs the main function in an instantiated module */
static int iwasm_instance_exec_main(wasm_module_inst_t module_inst, int argc, char **argv)
{
    /* exception memory is part of instance -> no buffer need */
    const char *exception = 0;
    int ret = 0;
    wasm_application_execute_main(module_inst, argc, argv);
#ifdef LOG_MEMORY
    {
        wasm_exec_env_t exec_env = wasm_runtime_get_exec_env_singleton(module_inst);
        if (exec_env) {
            LOG_MEMORY_STACK(wasm_runtime_get_wasm_stack_needed(exec_env));
        }
        /* WAMR raises "native stack overflow" when less than
         * WASM_STACK_GUARD_SIZE (1024 on RIOT, core/config.h) is left above
         * the RIOT stack start: conservatively count all of it as needed */
        LOG_MEMORY_RIOT_STACK_RESERVE(1024);
    }
#endif
    if ((exception = wasm_runtime_get_exception(module_inst))) {
        puts(exception);
        return -1;
    }
    if (argc > 0) {
        ret = *((int*)argv);
    }
    return ret;
}

/* execs the main function of a loaded module */
int iwasm_module_exec_main(wasm_module_t wasm_module, int argc, char **argv)
{
    wasm_module_inst_t wasm_module_inst = NULL;
    int ret = 0;

    {   /* instantiate the module */
        char error_buf[128];
        if (!(wasm_module_inst = wasm_runtime_instantiate(
            wasm_module, WAMR_APP_STACK_SIZE,
            WAMR_APP_HEAP_SIZE,
            error_buf,
            sizeof(error_buf)))) {
            puts(error_buf);
            return -1;
            }
    }
    ret = iwasm_instance_exec_main(wasm_module_inst, argc, argv);
    /* destroy the module instance */
    wasm_runtime_deinstantiate(wasm_module_inst);
    return ret;
}

/* running this initialises the wamr runtime*/
bool iwasm_runtime_init(void)
{
    RuntimeInitArgs init_args;
    memset(&init_args, 0, sizeof(RuntimeInitArgs));
    /* using default system allocator, pool allocator and
     * and allocator function hooks are available
     * see <wamr>/core/iwasm/include/wasm_export.h l99..*/
    init_args.mem_alloc_type = Alloc_With_System_Allocator;

    /* initialize runtime environment */
    if (!wasm_runtime_full_init(&init_args)) {
        puts("Init runtime environment failed.");
        return false;
    }

    /* Register native random functions so WASM modules can import them. */
    if (!wasm_runtime_register_natives("env", native_symbols,
            sizeof(native_symbols) / sizeof(NativeSymbol))) {
        puts("Register native symbols failed.");
        return false;
    }
    return true;
}

void iwasm_runtime_destroy(void)
{
    wasm_runtime_destroy();
}

/* this creates a copy of bytecode and argv
 * if argc is 0 it is set to 1 and argv[0] is set to ""
 * to create some space for a return value */
int wamr_run_cp(const void *bytecode, size_t bytecode_len, int argc, char *argv[])
{
    LOG_RUNTIME_BEGIN_LOAD();
    LOG_STAGE(load_start);
    /* we need the bytecode to be writable while loading
     * loading adds size information to stack POPs */

    uint8_t * wasm_buf = malloc(bytecode_len);
    if (!wasm_buf) {
        return -1;
    }

    memcpy(wasm_buf, bytecode, bytecode_len);
    /* no copy need if architecture has const in writable mem */
    /* wasm_buf = (uint8_t *) main_wasm; */

    unsigned wasm_buf_size = bytecode_len;

    /* iwasm uses argv[0] cast to an int to store mains return value */
    static char * empty = "";
    char ** parv;
    if (argc > 0) {
        parv =  malloc(sizeof(argv[0]) * argc);
        if (!parv){
            free(wasm_buf);
            return -1;
        }
        memcpy(parv, argv, sizeof(argv[0]) * argc);
    }
    else {
        argc = 1;
        parv = malloc(sizeof(argv[0]) * argc);
        if (!parv) {
            free(wasm_buf);
            return -1;
        }
        parv[0] = empty;
    }
    int ret = 0;
    wasm_module_t wasm_module = NULL;

    {   /* load WASM module */
        char error_buf[128];
        if (!(wasm_module = wasm_runtime_load((uint8_t*) wasm_buf, wasm_buf_size,
                                              error_buf, sizeof(error_buf)))) {
            puts(error_buf);
            return -1;
        }
    }

    LOG_STAGE(load_end);
    LOG_RUNTIME_END_LOAD();
    LOG_RUNTIME_BEGIN_EXECUTE();

    ret = iwasm_module_exec_main(wasm_module, argc, parv);
    LOG_RUNTIME_END_EXECUTE();

    /* unload WASM module */
    wasm_runtime_unload(wasm_module);

    free(parv);
    free(wasm_buf);

    return ret;
}
