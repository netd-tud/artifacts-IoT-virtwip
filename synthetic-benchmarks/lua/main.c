/*
 * SPDX-FileCopyrightText: 2018 FU Berlin
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @ingroup     examples
 * @{
 *
 * @file
 * @brief       Basic lua example application
 *
 * @author      Daniel Petry <daniel.petry@fu-berlin.de>
 *
* @}
 */

#include <stdio.h>
#include <errno.h>

#include "lauxlib.h"
#include "lualib.h"
#include "lua_run.h"
#include "ztimer.h"
#include "periph/pm.h"

#include "metric_logging.h"
#include "lua_stlg.h"

/* Include header generated from the benchmark file */
#include "blob/benchmark.lua.h"

#ifndef BENCH_ITERATIONS
#define BENCH_ITERATIONS 5
#endif

#ifndef LUA_MEM_SIZE
#define LUA_MEM_SIZE (350 * 1024)
#endif

extern void dump_opcodes(void);

static char lua_mem[LUA_MEM_SIZE] __attribute__ ((aligned(__BIGGEST_ALIGNMENT__)));

#ifdef LOG_MEMORY
/* Wraps the state's allocator to track the bytes Lua has allocated (requested
 * sizes, without the allocator's overhead) and their peak */
static lua_Alloc _mem_alloc;
static size_t _mem_used, _mem_peak;

static void *_mem_track(void *ud, void *ptr, size_t osize, size_t nsize)
{
    void *res = _mem_alloc(ud, ptr, osize, nsize);
    /* for ptr == NULL, osize is the type of the new object */
    size_t old = ptr ? osize : 0;

    if (nsize == 0) {
        _mem_used -= old;
    }
    else if (res != NULL) {
        _mem_used = _mem_used - old + nsize;
        if (_mem_used > _mem_peak) {
            _mem_peak = _mem_used;
        }
    }
    return res;
}

static void _mem_track_start(lua_State *L)
{
    void *ud;
    _mem_alloc = lua_getallocf(L, &ud);
    /* what the state allocated already */
    _mem_used = (size_t)lua_gc(L, LUA_GCCOUNT, 0) * 1024 +
                (size_t)lua_gc(L, LUA_GCCOUNTB, 0);
    _mem_peak = _mem_used;
    lua_setallocf(L, _mem_track, ud);
}
#endif

static int msghandler(lua_State *L) {
    const char *msg = lua_tostring(L, 1);
    if (msg == NULL) {
        if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING) {
            return 1;
        }
        msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, msg, 1); // append traceback
    return 1; // return the traceback string
}

static const char* lua_status_name(int code) {
    switch (code) {
        case LUA_OK:        return "OK";
        case LUA_ERRRUN:    return "runtime";
        case LUA_ERRMEM:    return "memory";
        case LUA_ERRERR:    return "message-handler";
        case LUA_ERRSYNTAX: return "syntax";
        default:            return "unknown";
    }
}

int lua_run_script(const uint8_t *buffer, size_t buffer_len)
{

    LOG_RUNTIME_BEGIN_INIT();
    lua_State *L = lua_riot_newstate(lua_mem, sizeof(lua_mem), NULL);

    if (L == NULL) {
        puts("cannot create state: not enough memory");
        return ENOMEM;
    }

#ifdef LOG_MEMORY
    _mem_track_start(L);
#endif

    #ifdef GC_AGGRESSIVE
    // ref: https://www.lua.org/manual/5.3/manual.html#2.5
    lua_gc(L, LUA_GCSETPAUSE, 0); // -> "values smaller then 100 mean the gc will not wait before starting a new cycle"
    #endif

    lua_riot_openlibs(L, LUAR_LOAD_BASE);
#ifdef LOAD_MATH
    lua_riot_openlibs(L, LUAR_LOAD_MATH);
#endif
#ifdef LOAD_STRING
    lua_riot_openlibs(L, LUAR_LOAD_STRING);
#endif
#ifdef LOAD_TABLE
    lua_riot_openlibs(L, LUAR_LOAD_TABLE);
#endif

    LOG_RUNTIME_END_INIT();
    LOG_RUNTIME_BEGIN_LOAD();
    LOG_STAGE(load_start);

    lua_pushcfunction(L, msghandler);
    int errfunc = lua_gettop(L);
    int status = luaL_loadbuffer(L, (const char *)buffer, buffer_len, "lua input script");

    LOG_STAGE(load_end);
    LOG_RUNTIME_END_LOAD();
    LOG_RUNTIME_BEGIN_EXECUTE();

    if (status != LUA_OK) {
        const char *msg = lua_tostring(L, -1);
        printf("Lua load %s error (%d): %s\n",
               lua_status_name(status), status, msg ? msg : "(non-string error)");

        #ifdef MEM_STATS
            /* get memory usage */
            size_t mem_used = get_peak_lua_heap();
            reset_peak_lua_heap_counter();

            printf("\npeak_allocated_bytes = %zu\n", mem_used);
        #endif

        lua_pop(L, 1);           // pop error message
        lua_riot_close(L);
        return EINTR;
    } 


    // lua_pcall(L, nargs, nresults, errfunc)
    // L: Lua state
    // nargs: number of arguments passed to the function (0 - no arguments)
    // nresults: number of return values expected (1 - expect 1 return value)
    // errfunc: stack index of error handler function (msghandler)
    status = lua_pcall(L, 0, 1, errfunc);

    LOG_RUNTIME_END_EXECUTE();

    if (status != LUA_OK) {
        const char *msg = lua_tostring(L, -1);
        printf("Lua %s runtime error (%d): %s\n",
               lua_status_name(status), status, msg ? msg : "(non-string error)");

        #ifdef MEM_STATS
            /* get memory usage */
            size_t mem_used = get_peak_lua_heap();
            reset_peak_lua_heap_counter();

            printf("\npeak_allocated_bytes = %zu\n", mem_used);
        #endif

        lua_pop(L, 1);           // pop error + traceback
        lua_pop(L, 1);           // pop msghandler
        lua_riot_close(L);
        return EINTR;
    }

#ifdef DUMP_OPCODES
    dump_opcodes();
#endif

    // Get the return value from the script
    bool correct = false;
    if (lua_isboolean(L, -1)) {
        correct = lua_toboolean(L, -1);
    } else {
        printf("Error: unexpected return value type from Lua script\n");
    }

#ifdef LOG_MEMORY
    LOG_MEMORY_HEAP(_mem_peak);
#endif
    LOG_RUNTIME_CORRECT(correct);
    LOG_RUNTIME_PRINT_ROW();

    // pop msghandler
    lua_pop(L, 1);
    lua_riot_close(L);
    return 0;
}

int main(void)
{
    ztimer_init();
    LOG_STAGE_INIT();
    ztimer_sleep(ZTIMER_USEC, 3000000);

    printf("=== Benchmark Begins ===\n");
    LOG_MALLOC_HEADER();
    LOG_RUNTIME_HEADER();

    for (int i=0; i < BENCH_ITERATIONS; i++) {
        ztimer_sleep(ZTIMER_USEC, 500000);
        LOG_MALLOC_ITERATION(i);
        LOG_MALLOC_BEGIN();
        LOG_RUNTIME_ITERATION(i);
        lua_run_script(benchmark_lua, benchmark_lua_len);
        LOG_MALLOC_END();
        LOG_MALLOC_PRINT_ROW();
    }

    LOG_STAGE_PRINT();
    LOG_MEMORY_PRINT();
    printf("=== Benchmark End ===\n");
    /* Power off to prevent hanging */
    pm_off();

    return 0;
}
