#include <stdint.h>

// ---- ALU Operation Functions ----

// ADD
static inline int64_t add_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 += r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t add_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 += %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// SUB
static inline int64_t sub_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 -= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t sub_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 -= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// MUL
static inline int64_t mul_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 *= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t mul_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 *= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// DIV (unsigned)
static inline int64_t div_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 /= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t div_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 /= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// OR
static inline int64_t or_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 |= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t or_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 |= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// AND
static inline int64_t and_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 &= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t and_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 &= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// XOR
static inline int64_t xor_u64(uint64_t a, uint64_t b) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "r2 ^= r3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int64_t xor_u64_imm(uint64_t a, int64_t imm) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 ^= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}

// NEG
static inline int64_t neg_u64(uint64_t a) {
    uint64_t result;
    asm volatile (
        "r2 = %1;\n"
        "r2 = -r2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a)
        : "r2"
    );
    return result;
}

// ---- Main Test Routine ----
int benchmark(void) {

    // --- ADD ---
    if (add_u64(200, 7) != 207) return -1;
    if (add_u64_imm(200, 4) != 204) return -2;

    // --- SUB ---
    if (sub_u64(200, 7) != 193) return -3;
    if (sub_u64_imm(200, 4) != 196) return -4;

    // --- MUL ---
    if (mul_u64(200, 7) != 1400) return -5;
    if (mul_u64_imm(200, 4) != 800) return -6;

    // --- DIV ---
    if (div_u64(200, 7) != 28) return -7;
    if (div_u64_imm(200, 4) != 50) return -8;

    // --- OR ---
    if (or_u64(200, 7) != 207) return -9;
    if (or_u64_imm(200, 4) != 204) return -10;

    // --- AND ---
    if (and_u64(200, 7) != 0) return -11;
    if (and_u64_imm(200, 4) != 0) return -12;

    // --- XOR ---
    if (xor_u64(200, 7) != 207) return -13;
    if (xor_u64_imm(200, 4) != 204) return -14;

    // --- NEG ---
    if (neg_u64(200) != -200) return -15;

    return 1;
}
