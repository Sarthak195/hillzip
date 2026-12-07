/* crc.h: CRC32C (Castagnoli) of the original data. ARM CRC32 instructions when available (three interleaved lanes, joined
 * with the zlib-style combine), table fallback otherwise. */
#ifndef HZ_CRC_H
#define HZ_CRC_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#endif

#define HZ_CRC_POLY 0x82F63B78u

/* ---- combine: crc(A || B) from crc(A), crc(B) and len(B), by multiplying with x^(8 len(B)) in GF(2)[x]/P ---- */
static inline uint32_t hz_gf2_times(const uint32_t *mat, uint32_t vec) {
    uint32_t sum = 0;
    while (vec) { if (vec & 1) sum ^= *mat; vec >>= 1; mat++; }
    return sum;
}
static inline void hz_gf2_square(uint32_t *sq, const uint32_t *mat) {
    for (int n = 0; n < 32; n++) sq[n] = hz_gf2_times(mat, mat[n]);
}
static inline uint32_t hz_crc_combine(uint32_t crc1, uint32_t crc2, size_t len2) {
    uint32_t even[32], odd[32];
    if (len2 == 0) return crc1;
    odd[0] = HZ_CRC_POLY;
    uint32_t row = 1;
    for (int n = 1; n < 32; n++) { odd[n] = row; row <<= 1; }
    hz_gf2_square(even, odd);
    hz_gf2_square(odd, even);
    do {
        hz_gf2_square(even, odd);
        if (len2 & 1) crc1 = hz_gf2_times(even, crc1);
        len2 >>= 1;
        if (len2 == 0) break;
        hz_gf2_square(odd, even);
        if (len2 & 1) crc1 = hz_gf2_times(odd, crc1);
        len2 >>= 1;
    } while (len2 != 0);
    return crc1 ^ crc2;
}

#if defined(__ARM_FEATURE_CRC32)
static inline uint32_t hz_crc32c_1(uint32_t c, const uint8_t *p, size_t n) { /* raw register update, one lane */
    while (n && ((uintptr_t)p & 7)) { c = __crc32cb(c, *p++); n--; }
    while (n >= 32) {
        uint64_t a, b, d, e;
        memcpy(&a, p, 8); memcpy(&b, p + 8, 8); memcpy(&d, p + 16, 8); memcpy(&e, p + 24, 8);
        c = __crc32cd(c, a); c = __crc32cd(c, b); c = __crc32cd(c, d); c = __crc32cd(c, e);
        p += 32; n -= 32;
    }
    while (n >= 8) { uint64_t a; memcpy(&a, p, 8); c = __crc32cd(c, a); p += 8; n -= 8; }
    while (n--) c = __crc32cb(c, *p++);
    return c;
}
static inline uint32_t hz_crc32c(const uint8_t *p, size_t n) {
    if (n < 3 * 4096) return ~hz_crc32c_1(0xFFFFFFFFu, p, n);
    const size_t L = (n / 3) & ~(size_t)7; /* three lanes of L bytes, the rest goes to the last lane */
    const uint8_t *p0 = p, *p1 = p + L, *p2 = p + 2 * L;
    uint32_t c0 = 0xFFFFFFFFu, c1 = 0xFFFFFFFFu, c2 = 0xFFFFFFFFu;
    for (size_t i = 0; i < L; i += 8) {
        uint64_t a, b, d;
        memcpy(&a, p0 + i, 8); memcpy(&b, p1 + i, 8); memcpy(&d, p2 + i, 8);
        c0 = __crc32cd(c0, a); c1 = __crc32cd(c1, b); c2 = __crc32cd(c2, d);
    }
    c0 = ~c0; c1 = ~c1;
    uint32_t c = hz_crc_combine(c0, c1, L);
    c2 = hz_crc32c_1(c2, p2 + L, n - 3 * L); /* the lane's tail continues its own register */
    c = hz_crc_combine(c, ~c2, n - 2 * L);
    return c;
}
#else
static inline uint32_t hz_crc32c(const uint8_t *p, size_t n) {
    static uint32_t t[256];
    static int init = 0;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = (v >> 1) ^ (HZ_CRC_POLY & (0u - (v & 1)));
            t[i] = v;
        }
        init = 1;
    }
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = t[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return ~c;
}
#endif
#endif
