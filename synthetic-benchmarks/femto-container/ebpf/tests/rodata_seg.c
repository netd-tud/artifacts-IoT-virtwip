 __attribute__((section(".rodata")))
 const int test = 42;

int benchmark(void) {
  return test;
}
