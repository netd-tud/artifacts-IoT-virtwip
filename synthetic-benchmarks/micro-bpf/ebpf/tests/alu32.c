#include <stdint.h>

// ---- ALU Operation Functions ----

// ADD
static inline int32_t add_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 += w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2", "r3"
    );
    return result;
}
static inline int32_t add_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 += w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t add_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 += %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t add_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 += %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// SUB
static inline int32_t sub_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 -= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t sub_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 -= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t sub_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 -= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t sub_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 -= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// MUL
static inline int32_t mul_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 *= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t mul_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 *= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t mul_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 *= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t mul_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 *= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// DIV (unsigned)
static inline int32_t div_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 /= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t div_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 /= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t div_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 /= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t div_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 /= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// OR
static inline int32_t or_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 |= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t or_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 |= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t or_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 |= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t or_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 |= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// AND
static inline int32_t and_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 &= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t and_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 &= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t and_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 &= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t and_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 &= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// LSH (logical left shift)
static inline int32_t lsh_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 <<= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t lsh_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 <<= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t lsh_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 <<= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t lsh_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 <<= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// RSH (logical right shift)
static inline int32_t rsh_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 >>= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t rsh_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 >>= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t rsh_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 >>= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t rsh_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 >>= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// NEG
static inline int32_t neg_u32_low(uint32_t a) {
    uint32_t result;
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
static inline int32_t neg_u32_high(uint32_t a) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r8 = -r8;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a)
        : "r8"
    );
    return result;
}

// // MOD (unsigned)
// static inline int32_t mod_u32_low(uint32_t a, uint32_t b) {
//     uint32_t result;
//     asm volatile (
//         "w2 = %1;\n"
//         "w2 %%= %2;\n"
//         "%0 = w2;\n"
//         : "=r"(result)
//         : "r"(a), "r"(b)
//         : "w2"
//     );
//     return result;
// }
// static inline int32_t mod_u32_high(uint32_t a, uint32_t b) {
//     uint32_t result;
//     asm volatile (
//         "r8 = %1;\n"
//         "w8 %%= %2;\n"
//         "%0 = r8;\n"
//         : "=r"(result)
//         : "r"(a), "r"(b)
//         : "r8"
//     );
//     return result;
// }
// static inline int32_t mod_u32_imm_low(uint32_t a, int32_t imm) {
//     uint32_t result;
//     asm volatile (
//         "r2 = %1;\n"
//         "w2 %%= %2;\n"
//         "%0 = r2;\n"
//         : "=r"(result)
//         : "r"(a), "i"(imm)
//         : "r2"
//     );
//     return result;
// }
// static inline int32_t mod_u32_imm_high(uint32_t a, int32_t imm) {
//     uint32_t result;
//     asm volatile (
//         "r8 = %1;\n"
//         "w8 %%= %2;\n"
//         "%0 = r8;\n"
//         : "=r"(result)
//         : "r"(a), "i"(imm)
//         : "r8"
//     );
//     return result;
// }

// XOR
static inline int32_t xor_u32_low(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 ^= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t xor_u32_high(uint32_t a, uint32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 ^= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t xor_u32_imm_low(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 ^= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t xor_u32_imm_high(uint32_t a, int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 ^= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}

// MOV
static inline int32_t mov_u32_low(uint32_t a) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a)
        : "r2"
    );
    return result;
}
static inline int32_t mov_u32_high(uint32_t a) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a)
        : "r8"
    );
    return result;
}
static inline int32_t mov_u32_imm_low(int32_t imm) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t mov_u32_imm_high(int32_t imm) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "i"(imm)
        : "r8"
    );
    return result;
}

// ARSH (arithmetic right shift, signed)
static inline int32_t arsh_s32_low(int32_t a, int32_t b) {
    uint32_t result;
    asm volatile (
        "r2 = %1;\n"
        "r3 = %2;\n"
        "w2 s>>= w3;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r2"
    );
    return result;
}
static inline int32_t arsh_s32_high(int32_t a, int32_t b) {
    uint32_t result;
    asm volatile (
        "r8 = %1;\n"
        "r9 = %2;\n"
        "w8 s>>= w9;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "r"(b)
        : "r8"
    );
    return result;
}
static inline int32_t arsh_s32_imm_low(int32_t a, int32_t imm) {
    int32_t result;
    asm volatile (
        "r2 = %1;\n"
        "w2 s>>= %2;\n"
        "%0 = r2;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r2"
    );
    return result;
}
static inline int32_t arsh_s32_imm_high(int32_t a, int32_t imm) {
    int32_t result;
    asm volatile (
        "r8 = %1;\n"
        "w8 s>>= %2;\n"
        "%0 = r8;\n"
        : "=r"(result)
        : "r"(a), "i"(imm)
        : "r8"
    );
    return result;
}


// ---- Main Test Routine ----
int benchmark(void) {

    // --- ADD ---
    if (add_u32_low(200, 7) != 0x000000cf) return -1;
    if (add_u32_high(200, 7) != 0x000000cf) return -2;
    if (add_u32_imm_low(200, 4) != 0x000000cc) return -3;
    if (add_u32_imm_high(200, 20) != 0x000000dc) return -4;
    if (add_u32_imm_low(200, 200) != 0x00000190) return -5;
    if (add_u32_imm_high(200, 1000) != 0x000004b0) return -6;

    // --- SUB ---
    if (sub_u32_low(200, 7) != 0x000000c1) return -7;
    if (sub_u32_high(200, 7) != 0x000000c1) return -8;
    if (sub_u32_imm_low(200, 4) != 0x000000c4) return -9;
    if (sub_u32_imm_high(200, 20) != 0x000000b4) return -10;
    if (sub_u32_imm_low(200, 200) != 0x00000000) return -11;
    if (sub_u32_imm_high(200, 1000) != 0xfffffce0) return -12;

    // --- MUL ---
    if (mul_u32_low(200, 7) != 0x00000578) return -13;
    if (mul_u32_high(200, 7) != 0x00000578) return -14;
    if (mul_u32_imm_low(200, 4) != 0x00000320) return -15;
    if (mul_u32_imm_high(200, 20) != 0x00000fa0) return -16;
    if (mul_u32_imm_low(200, 200) != 0x00009c40) return -17;
    if (mul_u32_imm_high(200, 1000) != 0x00030d40) return -18;

    // --- DIV (unsigned) ---
    if (div_u32_low(200, 7) != 0x0000001c) return -19;
    if (div_u32_high(200, 7) != 0x0000001c) return -20;
    if (div_u32_imm_low(200, 4) != 0x00000032) return -21;
    if (div_u32_imm_high(200, 20) != 0x0000000a) return -22;
    if (div_u32_imm_low(200, 200) != 0x00000001) return -23;
    if (div_u32_imm_high(200, 1000) != 0x00000000) return -24;

    // // --- MOD (unsigned) ---
    // if (mod_u32_low(200, 7) != 0x00000004) return -25;
    // if (mod_u32_high(200, 7) != 0x00000004) return -26;
    // if (mod_u32_imm_low(200, 4) != 0x00000000) return -27;
    // if (mod_u32_imm_high(200, 20) != 0x00000000) return -28;
    // if (mod_u32_imm_low(200, 200) != 0x00000000) return -29;
    // if (mod_u32_imm_high(200, 1000) != 0x000000c8) return -30;

    // --- OR ---
    if (or_u32_low(200, 7) != 0x000000cf) return -31;
    if (or_u32_high(200, 7) != 0x000000cf) return -32;
    if (or_u32_imm_low(200, 4) != 0x000000cc) return -33;
    if (or_u32_imm_high(200, 20) != 0x000000dc) return -34;
    if (or_u32_imm_low(200, 200) != 0x000000c8) return -35;
    if (or_u32_imm_high(200, 1000) != 0x000003e8) return -36;

    // --- AND ---
    if (and_u32_low(200, 7) != 0x00000000) return -37;
    if (and_u32_high(200, 7) != 0x00000000) return -38;
    if (and_u32_imm_low(200, 4) != 0x00000000) return -39;
    if (and_u32_imm_high(200, 20) != 0x00000000) return -40;
    if (and_u32_imm_low(200, 200) != 0x000000c8) return -41;
    if (and_u32_imm_high(200, 1000) != 0x000000c8) return -42;

    // --- XOR ---
    if (xor_u32_low(200, 7) != 0x000000cf) return -43;
    if (xor_u32_high(200, 7) != 0x000000cf) return -44;
    if (xor_u32_imm_low(200, 4) != 0x000000cc) return -45;
    if (xor_u32_imm_high(200, 20) != 0x000000dc) return -46;
    if (xor_u32_imm_low(200, 200) != 0x00000000) return -47;
    if (xor_u32_imm_high(200, 1000) != 0x00000320) return -48;

    // --- LSH (<<, shift amount masked to 0x1F) ---
    if (lsh_u32_low(200, 7) != 0x00006400) return -49;
    if (lsh_u32_high(200, 7) != 0x00006400) return -50;
    if (lsh_u32_imm_low(200, 4) != 0x00000c80) return -51;
    if (lsh_u32_imm_high(200, 20) != 0x0c800000) return -52;
    if (lsh_u32_imm_low(200, 200) != 0x0000c800) return -53;
    if (lsh_u32_imm_high(200, 1000) != 0x0000c800) return -54;

    // --- RSH (>>, shift amount masked to 0x1F) ---
    if (rsh_u32_low(200, 7) != 0x00000001) return -55;
    if (rsh_u32_high(200, 7) != 0x00000001) return -56;
    if (rsh_u32_imm_low(200, 4) != 0x0000000c) return -57;
    if (rsh_u32_imm_high(200, 20) != 0x00000000) return -58;
    if (rsh_u32_imm_low(200, 200) != 0x00000000) return -59;
    if (rsh_u32_imm_high(200, 1000) != 0x00000000) return -60;

    // --- NEG ---
    if (neg_u32_low(200) != 0xffffff38) return -61;
    if (neg_u32_high(200) != 0xffffff38) return -62;

    // --- MOV ---
    if (mov_u32_low(7) != 0x00000007) return -63;
    if (mov_u32_high(7) != 0x00000007) return -64;
    if (mov_u32_imm_low(4) != 0x00000004) return -65;
    if (mov_u32_imm_high(20) != 0x00000014) return -66;
    if (mov_u32_imm_low(200) != 0x000000c8) return -67;
    if (mov_u32_imm_high(1000) != 0x000003e8) return -68;

    // --- ARSH (signed, shift amount masked to 0x1F) ---
    if (arsh_s32_low(0xfffffff0, 3) != 0xfffffffe) return -69;
    if (arsh_s32_high(0xfffffff0, 3) != 0xfffffffe) return -70;
    if (arsh_s32_imm_low(0xfffffff0, 4) != 0xffffffff) return -71;
    if (arsh_s32_imm_high(0xfffffff0, 20) != 0xffffffff) return -72;
    if (arsh_s32_imm_low(0xfffffff0, 200) != 0xffffffff) return -73;
    if (arsh_s32_imm_high(0xfffffff0, 1000) != 0xffffffff) return -74;

    return 1;
}
