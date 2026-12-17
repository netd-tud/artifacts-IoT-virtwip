#include "metric_logging.h"

#ifdef LOG_MALLOC
static log_malloc_row_t log_malloc_row;

void log_malloc_begin(void)
{
    log_malloc_row.initial = malloc_monitor_get_usage_high_watermark();
}

void log_malloc_end(void)
{
    log_malloc_row.final = malloc_monitor_get_usage_high_watermark();
}

void log_malloc_iteration(int i)
{
    log_malloc_row.iteration = i;
}

void log_malloc_print_row(void)
{
    size_t allocated = log_malloc_row.final - log_malloc_row.initial;
    printf("%d;%u\n", (int) log_malloc_row.iteration, allocated);
    malloc_monitor_reset_high_watermark();
}

#endif

#ifdef LOG_RUNTIME

static log_runtime_row_t log_runtime_row;

void log_runtime_begin_init(void)
{
    log_runtime_row.init_begin = ztimer_now(ZTIMER_USEC);
}

void log_runtime_end_init(void)
{
    log_runtime_row.init_end = ztimer_now(ZTIMER_USEC);
}

void log_runtime_begin_load(void)
{
    log_runtime_row.load_begin = ztimer_now(ZTIMER_USEC);
}

void log_runtime_end_load(void)
{
    log_runtime_row.load_end = ztimer_now(ZTIMER_USEC);
}

void log_runtime_begin_execution(void)
{
    log_runtime_row.execution_begin = ztimer_now(ZTIMER_USEC);
}

void log_runtime_end_execution(void)
{
    log_runtime_row.execution_end = ztimer_now(ZTIMER_USEC);
}

void log_runtime_iteration(int i)
{
    log_runtime_row.iteration = i;
}

void log_runtime_correct(bool c)
{
    log_runtime_row.correct = c;
}

void log_runtime_print_row(void)
{
    int init_us = log_runtime_row.init_end - log_runtime_row.init_begin;
    int load_us = log_runtime_row.load_end - log_runtime_row.load_begin;
    int execution_us = log_runtime_row.execution_end - log_runtime_row.execution_begin;
    printf(
        "%d;%d;%d;%d;%s\n",
        (int) log_runtime_row.iteration,
        init_us,
        load_us,
        execution_us,
        log_runtime_row.correct ? "true" : "false"
    );
}

#endif

#ifdef LOG_MEMORY
#  include <stdbool.h>
#  include <stdio.h>

#  include "thread.h"

/* stack painting and thread_get_stacksize() */
#  ifndef DEVELHELP
#    error "LOG_MEMORY needs DEVELHELP=1 to measure the RIOT stack"
#  endif

static size_t _stack, _heap, _riot_stack_reserve;
static bool _stack_set, _heap_set;

void log_memory_stack(size_t value)
{
    if (!_stack_set || (value > _stack)) {
        _stack = value;
    }
    _stack_set = true;
}

void log_memory_riot_stack_reserve(size_t value)
{
    if (value > _riot_stack_reserve) {
        _riot_stack_reserve = value;
    }
}

void log_memory_heap(size_t value)
{
    if (!_heap_set || (value > _heap)) {
        _heap = value;
    }
    _heap_set = true;
}

static void _print_field(bool set, size_t value)
{
    if (set) {
        printf("%u", (unsigned)value);
    }
}

void log_memory_print(void)
{
    thread_t *me = thread_get_active();
    size_t riot_stack = thread_get_stacksize(me) - thread_measure_stack_free(me);
    /* Bytes at the stack start that stay untouched, which stack painting
     * counts as free */
    size_t reserved = 0;
#ifdef MODULE_MPU_STACK_GUARD
    /* The MPU guard (core/sched.c) makes the 32 bytes from the stack start
     * rounded up to 32 unusable. Add the worst case: the stack's alignment
     * can differ in the build that uses the measured value. */
    reserved = 32 + 31;
#endif
    /* A runtime's reserve (LOG_MEMORY_RIOT_STACK_RESERVE()) is counted from
     * the stack start as well, so it contains the guard */
    if (_riot_stack_reserve > reserved) {
        reserved = _riot_stack_reserve;
    }
    riot_stack += reserved;

    puts("stack;heap;riot_stack");
    _print_field(_stack_set, _stack);
    putchar(';');
    _print_field(_heap_set, _heap);
    printf(";%u\n", (unsigned)riot_stack);
}

#endif
