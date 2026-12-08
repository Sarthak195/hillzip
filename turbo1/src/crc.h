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
#if defined(__ARM_FEATURE_CRC32) && defined(__ARM_FEATURE_AES) && defined(__ARM_NEON) && !defined(HZ_NO_PMULL)
#include <arm_neon.h>
#define HZ_PMULL 1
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
static inline const uint32_t *hz_crc_combine_x2n(void) { /* x^(2^k) mod P */
    static uint32_t x2n[64];
    if (!x2n[0]) { uint32_t p = (uint32_t)1 << 30; for (int k = 0; k < 64; k++) { x2n[k] = p; p = hz_multmodp(p, p); } }
    return x2n;
}
static inline uint32_t hz_crc_combine(uint32_t crc1, uint32_t crc2, size_t len2) {
    const uint32_t *const x2n = hz_crc_combine_x2n();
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
#if HZ_PMULL
/* x^k mod P in zlib's reflected form (bit 31 is x^0) */
static inline uint32_t hz_xpow(uint64_t k) {
    uint32_t p = (uint32_t)1 << 31;
    for (unsigned b = 0; k; k >>= 1, b++) if (k & 1) p = hz_multmodp(hz_crc_combine_x2n()[b & 63], p);
    return p;
}
/* Carry-less folding (PMULL) of 64-byte strides into four 128-bit accumulators, then the CRC32 instructions on the result and the
 * tail. A 128-bit chunk read little-endian holds its first bit at bit 0, the highest power: folding it over d bits multiplies its low
 * half by x^(d+63) mod P and its high half by x^(d-1) mod P (the extra x of a carry-less product of reflected values included). */
static inline uint64x2_t hz_fold(uint64x2_t a, uint64x2_t k) {
    const poly128_t lo = vmull_p64((poly64_t)vgetq_lane_u64(a, 0), (poly64_t)vgetq_lane_u64(k, 0));
    const poly128_t hi = vmull_high_p64(vreinterpretq_p64_u64(a), vreinterpretq_p64_u64(k));
    return veorq_u64(vreinterpretq_u64_p128(lo), vreinterpretq_u64_p128(hi));
}
static inline uint32_t hz_crc32c(const uint8_t *p, size_t n) {
    if (n < 256) return ~hz_crc32c_1(0xFFFFFFFFu, p, n);
    static uint64_t k[4];
    if (!k[0]) {
        k[0] = (uint64_t)hz_xpow(128 + 63) << 32; k[1] = (uint64_t)hz_xpow(128 - 1) << 32; /* fold by 128 bits */
        k[2] = (uint64_t)hz_xpow(512 + 63) << 32; k[3] = (uint64_t)hz_xpow(512 - 1) << 32; /* by 512 */
    }
    const uint64x2_t k1 = vld1q_u64(k), k4 = vld1q_u64(k + 2);
    uint64x2_t a0 = vld1q_u64((const uint64_t *)p), a1 = vld1q_u64((const uint64_t *)(p + 16));
    uint64x2_t a2 = vld1q_u64((const uint64_t *)(p + 32)), a3 = vld1q_u64((const uint64_t *)(p + 48));
    a0 = veorq_u64(a0, vsetq_lane_u64(0xFFFFFFFFull, vdupq_n_u64(0), 0)); /* the initial register, as a change of the first 4 bytes */
    size_t i = 64;
    for (; i + 64 <= n; i += 64) {
        a0 = veorq_u64(hz_fold(a0, k4), vld1q_u64((const uint64_t *)(p + i)));
        a1 = veorq_u64(hz_fold(a1, k4), vld1q_u64((const uint64_t *)(p + i + 16)));
        a2 = veorq_u64(hz_fold(a2, k4), vld1q_u64((const uint64_t *)(p + i + 32)));
        a3 = veorq_u64(hz_fold(a3, k4), vld1q_u64((const uint64_t *)(p + i + 48)));
    }
    a1 = veorq_u64(hz_fold(a0, k1), a1);
    a2 = veorq_u64(hz_fold(a1, k1), a2);
    a3 = veorq_u64(hz_fold(a2, k1), a3);
    for (; i + 16 <= n; i += 16) a3 = veorq_u64(hz_fold(a3, k1), vld1q_u64((const uint64_t *)(p + i)));
    uint32_t c = __crc32cd(0, vgetq_lane_u64(a3, 0));
    c = __crc32cd(c, vgetq_lane_u64(a3, 1));
    return ~hz_crc32c_1(c, p + i, n - i);
}
#else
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
#endif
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
