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

/* ---- combine: crc(A || B) from crc(A), crc(B) and len(B), by multiplying with x^(8 len(B)) in GF(2)[x]/P (zlib's method: one
 * multiplication per set bit of len(B), with a table of x^(2^k) mod P) ---- */
static inline uint32_t hz_multmodp(uint32_t a, uint32_t b) { /* a * b mod P, reflected bit order */
    uint32_t m = (uint32_t)1 << 31, p = 0;
    for (;;) {
        if (a & m) { p ^= b; if ((a & (m - 1)) == 0) break; }
        m >>= 1;
        b = b & 1 ? (b >> 1) ^ HZ_CRC_POLY : b >> 1;
    }
    return p;
}
static inline uint32_t hz_crc_combine(uint32_t crc1, uint32_t crc2, size_t len2) {
    static uint32_t x2n[64]; /* x^(2^k) mod P */
    if (!x2n[0]) { uint32_t p = (uint32_t)1 << 30; for (int k = 0; k < 64; k++) { x2n[k] = p; p = hz_multmodp(p, p); } }
    uint32_t p = (uint32_t)1 << 31; /* x^0 */
    for (unsigned k = 3; len2; len2 >>= 1, k++) if (len2 & 1) p = hz_multmodp(x2n[k & 63], p);
    return hz_multmodp(p, crc1) ^ crc2;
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
