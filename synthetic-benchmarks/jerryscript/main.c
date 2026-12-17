#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "jerryscript.h"
#include "jerryscript-ext/handler.h"
// #include "jerryscript-port-default.h"
#include "ztimer.h"
#include "periph/pm.h"
#include "thread.h"

#include "metric_logging.h"
#include "jerryscript_stlg.h"

#ifndef BENCH_ITERATIONS
#define BENCH_ITERATIONS 5
#endif

#define BOOL_TO_STR(x) ((x) ? "true" : "false")

/* Include header generated from the benchmark file */
#include "blob/benchmark.js.h"

#ifdef LOG_MEMORY
/* The engine checks its stack use against the limit (STACK, KiB) with
 * ecma_get_current_stack_usage(): record the most it saw. Linked with
 * -Wl,--wrap=ecma_get_current_stack_usage. */
uintptr_t __real_ecma_get_current_stack_usage(void);
uintptr_t __wrap_ecma_get_current_stack_usage(void);

static uintptr_t _jerry_stack_max;

uintptr_t __wrap_ecma_get_current_stack_usage(void)
{
    uintptr_t usage = __real_ecma_get_current_stack_usage();
    if (usage > _jerry_stack_max) {
        _jerry_stack_max = usage;
    }
    return usage;
}

#define KIB_CEIL(bytes) (((bytes) + 1023) / 1024)
#endif

#if DUMP_BYTECODE
int print_get_type_freq(void); // defined in vm.c
int print_oc_type_freq(void); // defined in vm.c
#endif

void print_jerry_error(jerry_value_t error_value, const char* error_context)
{
    /* Get error details */
    jerry_value_t error_obj = jerry_get_value_from_error(error_value, false);
    jerry_value_t error_str = jerry_value_to_string(error_obj);
    
    /* Get the error message as a string */
    jerry_size_t error_str_size = jerry_get_string_size(error_str);
    jerry_char_t *error_buffer = malloc(error_str_size + 1);
    if (error_buffer) {
        jerry_string_to_char_buffer(error_str, error_buffer, error_str_size);
        error_buffer[error_str_size] = '\0';
        printf("%s: %s\n", error_context, error_buffer);
        free(error_buffer);
    } else {
        printf("%s: (could not allocate memory for error message)\n", error_context);
    }
    
    /* Check if it's a specific error type */
    jerry_error_t error_type = jerry_get_error_type(error_value);
    switch (error_type) {
        case JERRY_ERROR_COMMON:
            printf("Error type: Common/Generic error\n");
            break;
        case JERRY_ERROR_EVAL:
            printf("Error type: EvalError\n");
            break;
        case JERRY_ERROR_RANGE:
            printf("Error type: RangeError\n");
            break;
        case JERRY_ERROR_REFERENCE:
            printf("Error type: ReferenceError\n");
            break;
        case JERRY_ERROR_SYNTAX:
            printf("Error type: SyntaxError\n");
            break;
        case JERRY_ERROR_TYPE:
            printf("Error type: TypeError\n");
            break;
        case JERRY_ERROR_URI:
            printf("Error type: URIError\n");
            break;
        default:
            printf("Error type: Unknown (%d)\n", error_type);
            break;
    }

    jerry_release_value(error_str);
    jerry_release_value(error_obj);
}

int js_run(const jerry_char_t *script, size_t script_size)
{

    jerry_value_t parsed_code, ret_value;
    int res = 0;

    /* Initialize engine, no flags, default configuration */

    LOG_RUNTIME_BEGIN_INIT();
    jerry_init_flag_t init_flags = JERRY_INIT_EMPTY;

#ifdef DUMP_BYTECODE
    init_flags |= JERRY_INIT_SHOW_OPCODES;
    jerry_port_default_set_log_level(JERRY_LOG_LEVEL_DEBUG);
#endif

    jerry_init(init_flags);

    /* Register the print function in the global object. */
    jerryx_handler_register_global((const jerry_char_t *) "print",
                                   jerryx_handler_print);

    LOG_RUNTIME_END_INIT();
    LOG_RUNTIME_BEGIN_LOAD();
    LOG_STAGE(load_start);
    parsed_code = jerry_parse(NULL, 0, script, script_size, JERRY_PARSE_NO_OPTS);


    if (jerry_value_is_error(parsed_code)) {
        printf("Parse error occurred!\n");
        print_jerry_error(parsed_code, "Parse error message");
        res = -1;
        goto cleanup;
    }

    LOG_STAGE(load_end);
    LOG_RUNTIME_END_LOAD();
    /* Execute the parsed source code in the Global scope */
    LOG_RUNTIME_BEGIN_EXECUTE();

    ret_value = jerry_run(parsed_code);

    LOG_RUNTIME_END_EXECUTE();

#if DUMP_BYTECODE
    printf("\n--- Bytecode Execution Stats ---\n");
    print_get_type_freq();
    print_oc_type_freq();
#endif /* DUMP_BYTECODE */

    if (jerry_value_is_error(ret_value)) {
        printf("js_run(): Script execution error!\n");
        print_jerry_error(ret_value, "Error message");
        res = -1;
        jerry_release_value(ret_value);
        goto cleanup;
    }

    if (!jerry_value_is_boolean(ret_value)) {
        printf("Error: unexpected return value of jerryscript");
    } else {
        bool correct = jerry_get_boolean_value(ret_value);
        LOG_RUNTIME_CORRECT(BOOL_TO_STR(correct));
        LOG_RUNTIME_PRINT_ROW();
    }

    jerry_release_value(ret_value);

#ifdef LOG_MEMORY
    {
        jerry_heap_stats_t stats = { 0 };
        if (jerry_get_memory_stats(&stats)) {
            LOG_MEMORY_HEAP(KIB_CEIL(stats.peak_allocated_bytes));
        }
        /* STACK = 0 would turn the limit off: at least 1 KiB */
        LOG_MEMORY_STACK(_jerry_stack_max ? KIB_CEIL(_jerry_stack_max) : 1);
    }
#endif

cleanup:
    jerry_release_value(parsed_code);

    /* Cleanup engine */
    jerry_cleanup();

    return res;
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
        js_run(benchmark_js, benchmark_js_len);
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
