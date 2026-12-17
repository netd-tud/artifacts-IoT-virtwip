#ifndef LOG_MALLOC
#  define LOG_MALLOC_BEGIN()      do {} while (0)
#  define LOG_MALLOC_END()        do {} while (0)
#  define LOG_MALLOC_ITERATION(i) do {} while (0)
#  define LOG_MALLOC_PRINT_ROW()  do {} while (0)
#  define LOG_MALLOC_HEADER()     do {} while (0)
#else
#  include <stddef.h>
#  include <stdio.h>

#  include "malloc_monitor.h"

typedef struct {
    size_t initial;
    size_t final;
    uint32_t iteration;
} log_malloc_row_t;

void log_malloc_begin(void);
void log_malloc_end(void);
void log_malloc_iteration(int i);
void log_malloc_print_row(void);

#  define LOG_MALLOC_BEGIN()      log_malloc_begin()
#  define LOG_MALLOC_END()        log_malloc_end()
#  define LOG_MALLOC_ITERATION(i) log_malloc_iteration(i)
#  define LOG_MALLOC_PRINT_ROW()  log_malloc_print_row()
#  define LOG_MALLOC_HEADER()     printf("iteration;allocated\n")

#endif

#ifndef LOG_RUNTIME
#  define LOG_RUNTIME_BEGIN_INIT()    do {} while (0)
#  define LOG_RUNTIME_END_INIT()      do {} while (0)
#  define LOG_RUNTIME_BEGIN_LOAD()    do {} while (0)
#  define LOG_RUNTIME_END_LOAD()      do {} while (0)
#  define LOG_RUNTIME_BEGIN_EXECUTE() do {} while (0)
#  define LOG_RUNTIME_END_EXECUTE()   do {} while (0)
#  define LOG_RUNTIME_ITERATION(i)    do {} while (0)
#  define LOG_RUNTIME_CORRECT(c)      do {(void) c;} while (0)
#  define LOG_RUNTIME_PRINT_ROW()     do {} while (0)
#  define LOG_RUNTIME_HEADER()        do {} while (0)
#else
#  include <stdint.h>
#  include <stdio.h>

#  include "ztimer.h"

typedef struct {
    uint32_t init_begin;
    uint32_t init_end;
    uint32_t load_begin;
    uint32_t load_end;
    uint32_t execution_begin;
    uint32_t execution_end;
    uint32_t iteration;
    bool correct;
} log_runtime_row_t;

void log_runtime_begin_init(void);
void log_runtime_end_init(void);
void log_runtime_begin_load(void);
void log_runtime_end_load(void);
void log_runtime_begin_execution(void);
void log_runtime_end_execution(void);
void log_runtime_iteration(int i);
void log_runtime_correct(bool c);
void log_runtime_print_row(void);

#  define LOG_RUNTIME_BEGIN_INIT()    log_runtime_begin_init();
#  define LOG_RUNTIME_END_INIT()      log_runtime_end_init();
#  define LOG_RUNTIME_BEGIN_LOAD()    log_runtime_begin_load();
#  define LOG_RUNTIME_END_LOAD()      log_runtime_end_load();
#  define LOG_RUNTIME_BEGIN_EXECUTE() log_runtime_begin_execution();
#  define LOG_RUNTIME_END_EXECUTE()   log_runtime_end_execution();
#  define LOG_RUNTIME_ITERATION(i)    log_runtime_iteration(i);
#  define LOG_RUNTIME_CORRECT(c)      log_runtime_correct(c);
#  define LOG_RUNTIME_PRINT_ROW()     log_runtime_print_row();
#  define LOG_RUNTIME_HEADER()        printf("iteration;init_runtime_us;load_program_us;execution_time_us;correct\n")
#endif

/*
 * LOG_MEMORY: the memory a benchmark needs, printed once at the end as
 *
 *     stack;heap;riot_stack
 *
 * in the units of the Makefile variables STACK, HEAP and RIOT_STACK, so the
 * values can go into a config directly. A field is empty if the environment
 * does not use that variable.
 *
 * - stack:      the runtime's own stack (femto flow stack, WAMR wasm stack,
 *               JerryScript stack limit); report it with LOG_MEMORY_STACK()
 * - heap:       the runtime's heap (Lua, MicroPython, JerryScript), reported
 *               with LOG_MEMORY_HEAP(). For a garbage collected heap this is
 *               the peak of live data, a lower bound of the smallest HEAP
 *               that works: allocator overhead and fragmentation add to it
 * - riot_stack: the high-water mark of the RIOT thread that calls
 *               LOG_MEMORY_PRINT() (stack painting, needs DEVELHELP=1),
 *               plus the larger of 63 bytes for the MPU stack guard (where
 *               it is active) and the reserve given with
 *               LOG_MEMORY_RIOT_STACK_RESERVE(): stack from the stack start
 *               the runtime requires to be free without using it (WAMR's
 *               native stack overflow check), invisible to painting
 *
 * LOG_MEMORY_STACK() and LOG_MEMORY_HEAP() keep the maximum of all calls, so
 * they can be called once per iteration.
 */
#ifndef LOG_MEMORY
#  define LOG_MEMORY_STACK(x) do {(void) (x);} while (0)
#  define LOG_MEMORY_HEAP(x)  do {(void) (x);} while (0)
#  define LOG_MEMORY_PRINT()  do {} while (0)
#  define LOG_MEMORY_RIOT_STACK_RESERVE(x) do {(void) (x);} while (0)
#else
#  include <stddef.h>

void log_memory_stack(size_t value);
void log_memory_heap(size_t value);
void log_memory_print(void);
void log_memory_riot_stack_reserve(size_t value);

#  define LOG_MEMORY_STACK(x) log_memory_stack(x)
#  define LOG_MEMORY_HEAP(x)  log_memory_heap(x)
#  define LOG_MEMORY_PRINT()  log_memory_print()
#  define LOG_MEMORY_RIOT_STACK_RESERVE(x) log_memory_riot_stack_reserve(x)
#endif
