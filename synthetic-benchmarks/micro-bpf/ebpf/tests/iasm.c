#include <stdint.h>

static inline int32_t add_u32(uint32_t a, uint32_t b)
{
    uint32_t result;

    asm volatile (
        "r2 = %1;\n"   // move a into r0
        "r2 += %2;\n"  // r0 = r0 + b
        "%0 = r2;\n"   // move result into output variable
        : "=r"(result)         // output
        : "r"(a), "r"(b)       // inputs
        : "r2"                 // clobbered register
    );

    return result;
}

int benchmark() {
  return add_u32(42, 1337);
}
