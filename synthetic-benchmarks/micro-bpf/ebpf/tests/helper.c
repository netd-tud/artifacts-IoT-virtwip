#include "helpers.h"

static const char *msg = "Hello, World!";
static int num = 42;

int benchmark(void) {
    bpf_print_debug(num);
    bpf_printf("Num: %d msg: %s\n", num, msg);
    return 1;
}
