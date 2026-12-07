/* crc.h: CRC32C (Castagnoli) of the original data. ARM CRC32 instructions when available, table fallback otherwise. */
#ifndef HZ_CRC_H
#define HZ_CRC_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#if defined(__ARM_FEATURE_CRC32)
#include <arm_acle.h>
#endif

#if defined(__ARM_FEATURE_CRC32)
/* Raw CRC32C state update (no pre/post inversion) over n bytes, 8-byte aligned loads. */
static inline uint32_t hz_crc_raw(uint32_t c, const uint8_t *p, size_t n) {
    while (n && ((uintptr_t)p & 7)) { c = __crc32cb(c, *p++); n--; }
    while (n >= 8) { uint64_t a; memcpy(&a, p, 8); c = __crc32cd(c, a); p += 8; n -= 8; }
    while (n--) c = __crc32cb(c, *p++);
    return c;
}
/* Multiplies the 32-bit state by x^(8 * nbytes) (appending nbytes zero bytes), GF(2) matrix by repeated squaring. */
static inline uint32_t gf2_times(const uint32_t *m, uint32_t v) {
    uint32_t s = 0;
    for (; v; v >>= 1, m++) if (v & 1) s ^= *m;
    return s;
}
static inline void gf2_square(uint32_t *sq, const uint32_t *m) { for (int i = 0; i < 32; i++) sq[i] = gf2_times(m, m[i]); }
static inline uint32_t hz_crc_shift(uint32_t c, size_t nbytes) {
    uint32_t even[32], odd[32];
    odd[0] = 0x82F63B78u; /* the operator for one zero bit */
    for (int i = 1; i < 32; i++) odd[i] = 1u << (i - 1);
    gf2_square(even, odd); /* 2 bits */
    gf2_square(odd, even); /* 4 bits */
    do { /* first square gives 8 bits = 1 byte */
        gf2_square(even, odd);
        if (nbytes & 1) c = gf2_times(even, c);
        nbytes >>= 1;
        if (!nbytes) break;
        gf2_square(odd, even);
        if (nbytes & 1) c = gf2_times(odd, c);
        nbytes >>= 1;
    } while (nbytes);
    return c;
}
/* Three independent chains over thirds of the buffer (the CRC instruction has a latency of several cycles and a throughput of one
 * per cycle), combined with the zero-shift operator. */
static inline uint32_t hz_crc32c(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    size_t L = (n / 3) & ~(size_t)7;
    if (L >= 4096) {
        uint32_t c0 = c, c1 = 0, c2 = 0;
        const uint8_t *p0 = p, *p1 = p + L, *p2 = p + 2 * L;
        for (size_t i = 0; i < L; i += 8) {
            uint64_t a, b, d;
            memcpy(&a, p0 + i, 8); memcpy(&b, p1 + i, 8); memcpy(&d, p2 + i, 8);
            c0 = __crc32cd(c0, a); c1 = __crc32cd(c1, b); c2 = __crc32cd(c2, d);
        }
        c = hz_crc_shift(c0, 2 * L) ^ hz_crc_shift(c1, L) ^ c2;
        p += 3 * L; n -= 3 * L;
    }
    return ~hz_crc_raw(c, p, n);
}
#else
static inline uint32_t hz_crc32c(const uint8_t *p, size_t n) {
    static uint32_t t[256];
    static int init = 0;
    if (!init) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = (v >> 1) ^ (0x82F63B78u & (0u - (v & 1)));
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
