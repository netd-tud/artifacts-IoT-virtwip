int first(volatile int *base);
int second(volatile int *base);

int benchmark(void) {
  volatile int test = 42;
  first(&test);
  return second(&test);
}

__attribute__((noinline))
int first(volatile int *base) {
    volatile int stack_var = 1295;
    *base += stack_var;

    return *base;
}

__attribute__((noinline))
int second(volatile int *base) {
    *base *= -1;

    return *base;
}

