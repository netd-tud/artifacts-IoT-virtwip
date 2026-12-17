#include <stdio.h>

#include "micropython.h"
#include "py/stackctrl.h"
#include "py/lexer.h"
#include "py/parse.h"
#include "py/compile.h"
#include "py/nlr.h"
#include "py/obj.h"
#include "py/runtime.h"

#include "ztimer.h"
#include "periph/pm.h"

#include "metric_logging.h"
#include "micropython_stlg.h"

#include "blob/benchmark.py.h"

static char mp_heap[MP_RIOT_HEAPSIZE];

#ifdef LOG_MEMORY
#include "py/gc.h"
#include "py/mpstate.h"

/* Peak of live heap bytes, sampled right after every collection. Linked with
 * -Wl,--wrap=gc_collect. The GC collects after every LOG_MEMORY_GC_THRESHOLD
 * bytes allocated, so the live data between two collections can exceed the
 * sample by at most that much: the result is a lower bound of the peak of
 * live data, at most LOG_MEMORY_GC_THRESHOLD below it. (Collecting before
 * every allocation would be exact, but is ~100x slower.) */
#ifndef LOG_MEMORY_GC_THRESHOLD
#define LOG_MEMORY_GC_THRESHOLD 1024
#endif

void __real_gc_collect(void);
void __wrap_gc_collect(void);

static size_t _heap_used_max, _heap_pool;

void __wrap_gc_collect(void)
{
    __real_gc_collect();
    gc_info_t info;
    gc_info(&info);
    _heap_pool = info.total;
    if (info.used > _heap_used_max) {
        _heap_used_max = info.used;
    }
}

/* HEAP also holds the GC's allocation tables: scale the peak by the share
 * of the heap that is usable pool */
static size_t _heap_needed(void)
{
    return (_heap_used_max * sizeof(mp_heap) + _heap_pool - 1) / _heap_pool;
}
#endif

void mp_exec(const char *src, size_t len) {
    LOG_RUNTIME_BEGIN_LOAD();
    LOG_STAGE(load_start);
    mp_lexer_t *lex = mp_lexer_new_from_str_len(MP_QSTR__lt_stdin_gt_, src, len, 0);
    if (lex == NULL) {
        printf("MemoryError: lexer could not allocate memory\n");
        return;
    }

    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        qstr source_name = lex->source_name;
        LOG_STAGE(parsing_start);
        mp_parse_tree_t parse_tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
        LOG_STAGE(parsing_end);
        LOG_STAGE(compiling_start);
        mp_obj_t module_fun = mp_compile(&parse_tree, source_name, MP_EMIT_OPT_NONE, false);
        LOG_STAGE(compiling_end);
        LOG_STAGE(load_end);

        LOG_RUNTIME_END_LOAD();
        LOG_RUNTIME_BEGIN_EXECUTE();
        mp_call_function_0(module_fun);
        mp_obj_t benchmark_function = mp_load_global(qstr_from_str("benchmark"));
        mp_obj_t result = mp_call_function_0(benchmark_function);
        LOG_RUNTIME_END_EXECUTE();

        bool correct = false;
        if (result == mp_const_true) {
            correct = true;
        } else if (result == mp_const_false) {
            correct = false;
        } else {
            printf("Warning: unexpected return value type from Python script\n");
        }

        LOG_RUNTIME_CORRECT(correct);
        LOG_RUNTIME_PRINT_ROW();

        nlr_pop();
    } else {
        printf("Exception...\n");
        // uncaught exception
        mp_obj_print_exception(&mp_plat_print, (mp_obj_t)nlr.ret_val);
    }
}

int main(void)
{
    ztimer_init();
    LOG_STAGE_INIT();
    ztimer_sleep(ZTIMER_USEC, 3000000);
    printf("=== Benchmark Begins ===\n");
    LOG_RUNTIME_HEADER();
    LOG_MALLOC_HEADER();

    for (int i=0; i < BENCH_ITERATIONS; i++) {
        LOG_MALLOC_ITERATION(i);
        LOG_MALLOC_BEGIN();
        LOG_RUNTIME_ITERATION(i);
        LOG_RUNTIME_BEGIN_INIT();
        /* let MicroPython know the top of this thread's stack */
        uint32_t stack_dummy;
        mp_stack_set_top((char*)&stack_dummy);

        /* Make MicroPython's stack limit somewhat smaller than actual stack limit */
        mp_stack_set_limit(THREAD_STACKSIZE_MAIN - MP_STACK_SAFEAREA);
        mp_riot_init(mp_heap, sizeof(mp_heap));
#ifdef LOG_MEMORY
        /* collect after every LOG_MEMORY_GC_THRESHOLD bytes (the threshold
         * counts GC blocks) */
        MP_STATE_MEM(gc_alloc_threshold) =
            LOG_MEMORY_GC_THRESHOLD / MICROPY_BYTES_PER_GC_BLOCK;
#endif

        LOG_RUNTIME_END_INIT();

        mp_exec((const char *)benchmark_py, benchmark_py_len);
#ifdef LOG_MEMORY
        LOG_MEMORY_HEAP(_heap_needed());
#endif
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
