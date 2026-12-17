#include <stdint.h>
volatile static int test __attribute__((section(".data"))) = 42;

void modify(void) {
    test = 1337;
}

uint64_t main(void) {
    return (uint64_t) &test;
}
