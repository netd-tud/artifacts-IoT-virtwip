/*
 * Simple MD5 implementation
 * by Creationix
 * https://gist.github.com/creationix/4710780
 * Licensed under MIT
 *
 * modified by Julian Kunkel for Embench-iot
 * Compile with: gcc -o md5 -O3 -lm md5.c
 */

/* ==========================================
   [Modification Summary]
   ==========================================
   Purpose: Adjustments to be used with RIOT.
   Date: April 20th 2026
   Author: Anonymous Author(s)
   Details:
      - formated according to the RIOT formating convention
      - moved to stdint types
      - provided loop based memcpy and memset implementation
      - added main
      - inlined functions
      - removed debug prints
      - moved form the beeps allocator to RIOT's memarray
   ========================================== */

// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>

#ifndef SCALE_FACTOR
#  error "SCALE_FACTOR not set!"
#endif /* ifndef SCALE_FACTOR */

#define MSG_SIZE        1000
#define MSG_SIZE_PADDED (((((MSG_SIZE + 8) / 64) + 1) * 64) - 8)
/* Result obtained with a single run on the native target on x86 with a MSG_SIZE
 * of 1000 and a msg initiated incrementally from 0 to 999 as in benchmark_body.
 * If MSG_SIZE or the initialization mechanism of the array change the RESULT
 * value needs to be updated accordingly. */
#define RESULT          0x33f673b4

static uint8_t starting_message[MSG_SIZE];
static uint8_t msg_buff[MSG_SIZE_PADDED + 64];

// leftrotate function definition
#define LEFTROTATE(x, c) (((x) << (c)) | ((x) >> (32 - (c))))

// These vars will contain the hash
static uint32_t h0, h1, h2, h3;

static inline void *memcpy(void *dest, const void *src, size_t len)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < len; i++) {
        d[i] = s[i];
    }
    return dest;
}

static inline void *memset(void *s, uint8_t c, size_t n) {
    for (size_t i = 0; i < n; i++)
      ((uint8_t *)s)[i] = c;
    return s;
}

static inline int benchmark_body(unsigned int lsf);
static inline int benchmark(void);
static inline int verify_benchmark(int32_t r);
static inline void initialise_benchmark(void);

int main(void)
{
    initialise_benchmark();
    int result = benchmark();
    return verify_benchmark(result);
}

void md5(uint8_t *initial_msg)
{
    // Message (to prepare)
    uint8_t *msg = NULL;

    // Note: All variables are unsigned 32 bit and wrap modulo 2^32 when calculating

    // r specifies the per-round shift amounts

    uint32_t r[] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                     5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                     4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                     6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

    // Use binary integer part of the sines of integers (in radians) as constants// Initialize variables:
    uint32_t k[] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee,
        0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
        0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa,
        0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
        0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
        0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
        0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
        0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
        0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
    };

    h0 = 0x67452301;
    h1 = 0xefcdab89;
    h2 = 0x98badcfe;
    h3 = 0x10325476;

    // Pre-processing: adding a single 1 bit
    //append "1" bit to message
    /* Notice: the input bytes are considered as bits strings,
       where the first bit is the most significant bit of the byte.[37] */

    // Pre-processing: padding with zeros
    //append "0" bit until message length in bit ≡ 448 (mod 512)
    //append length mod (2 pow 64) to message

    msg = msg_buff;
    memset(msg, 0, sizeof(msg_buff));

    memcpy(msg, initial_msg, MSG_SIZE);
    msg[MSG_SIZE] = 128; // write the "1" bit

    uint32_t bits_len = 8 * MSG_SIZE;            // note, we append the len
    memcpy(msg + MSG_SIZE_PADDED, &bits_len, 4); // in bits at the end of the buffer

    // Process the message in successive 512-bit chunks:
    //for each 512-bit chunk of message:
    int offset;
    for (offset = 0; offset < MSG_SIZE_PADDED; offset += (512 / 8)) {
        // break chunk into sixteen 32-bit words w[j], 0 ≤ j ≤ 15
        uint32_t *w = (uint32_t *)(msg + offset);

        // Initialize hash value for this chunk:
        uint32_t a = h0;
        uint32_t b = h1;
        uint32_t c = h2;
        uint32_t d = h3;

        // Main loop:
        uint32_t i;
        for (i = 0; i < 64; i++) {
            uint32_t f, g;

            if (i < 16) {
                f = (b & c) | ((~b) & d);
                g = i;
            }
            else if (i < 32) {
                f = (d & b) | ((~d) & c);
                g = (5 * i + 1) % 16;
            }
            else if (i < 48) {
                f = b ^ c ^ d;
                g = (3 * i + 5) % 16;
            }
            else {
                f = c ^ (b | (~d));
                g = (7 * i) % 16;
            }

            uint32_t temp = d;
            d = c;
            c = b;
            b = b + LEFTROTATE((a + f + k[i] + w[g]), r[i]);
            a = temp;
        }

        // Add this chunk's hash to result so far:

        h0 += a;
        h1 += b;
        h2 += c;
        h3 += d;
    }
}

void initialise_benchmark(void)
{
}

int benchmark(void)
{
    return benchmark_body(SCALE_FACTOR);
}

static inline int benchmark_body(unsigned int lsf)
{
    int i, j;

    for (uint32_t lsf_cnt = 0; lsf_cnt < lsf; lsf_cnt++) {
        for (i = 0; i < MSG_SIZE; i++) {
            starting_message[i] = i;
        }
        md5(starting_message);
    }

    return h0 ^ h1 ^ h2 ^ h3;
}

int verify_benchmark(int r)
{
    return r == RESULT;
}
