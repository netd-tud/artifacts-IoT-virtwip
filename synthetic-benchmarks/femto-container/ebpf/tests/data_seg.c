volatile static int test __attribute__((section(".data"))) = 42;

static inline int modify() {
    test = 1337;

    return 0;
}

int benchmark(void) {
  modify();
  return test;
}
