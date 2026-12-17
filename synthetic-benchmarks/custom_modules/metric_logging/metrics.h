#ifndef LOG_MALLOC
#  define LOG_MALLOC_HEADER()     do {} while (0)
#  define LOG_MALLOC_ITERATION(x) do {} while (0)
#  define LOG_MALLOC_RESET()      do {} while (0)
#  define LOG_MALLOC_BEGIN()      do {} while (0)
#  define LOG_MALLOC_END()        do {} while (0)
#else
#  include "malloc_monitor.h"

#  define LOG_MALLOC_HEADER()     printf("iteration;allocated\n")
#  define LOG_MALLOC_ITERATION(x) printf("%d;", x)
#  define LOG_MALLOC_RESET()      malloc_monitor_reset_high_watermark()
#  define LOG_MALLOC_BEGIN()      size_t before = malloc_monitor_get_usage_high_watermark()
#  define LOG_MALLOC_END()        printf("%u\n", (unsigned int) (malloc_monitor_get_usage_high_watermark() - before))
#endif

#ifndef LOG_RUNTIME
#  define LOG_RUNTIME_BEGIN(x)        do {} while (0)
#  define LOG_RUNTIME_END(x)          do {} while (0)
#  define LOG_RUNTIME_HEADER()        do {} while (0)
#  define LOG_RUNTIME_CORRECT(x)      do {(void) x} while (0)
#  define LOG_RUNTIME_ITERATION(x)    do {} while (0)
#else
#  include <stdio.h>
#  include <stdint.h>

#  include "ztimer.h"

#  define LOG_RUNTIME_BEGIN(x)     uint32_t x##_begin = ztimer_now(ZTIMER_USEC)
#  define LOG_RUNTIME_END(x)       printf("%d;", (int) (ztimer_now(ZTIMER_USEC) - x##_begin))
#  define LOG_RUNTIME_HEADER()     printf("iteration;init_runtime_us;load_program_us;execution_time_us;correct\n")
#  define LOG_RUNTIME_CORRECT(x)   printf("%s\n", BOOL_TO_STR(x))
#  define LOG_RUNTIME_ITERATION(x) printf("%d;", x)
#endif
