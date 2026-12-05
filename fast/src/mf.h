/* mf.h: hash-chain match finder interface (encoder side only). */
#ifndef HF_MF_H
#define HF_MF_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "hf.h"

#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "little-endian target required"
#endif

#define MF_MIN_LEN 4 /* shortest match mf_find returns (= bytes hashed) */

typedef struct mf mf;

mf *mf_new(const uint8_t *buf, size_t n, const hf_params *p);
void mf_free(mf *m);

/* Insert every position in [next, to) into the chains without searching. */
void mf_skip(mf *m, size_t to);

/* Insert pos, return the longest match (>= MF_MIN_LEN, <= maxlen) among the
 * chain candidates, or 0. *dist_out is the distance (1 = previous byte). */
uint32_t mf_find(mf *m, size_t pos, uint32_t maxlen, uint32_t *dist_out);

/* Length of common prefix of a and b, up to maxlen. */
static inline uint32_t mf_match_len(const uint8_t *a, const uint8_t *b, uint32_t maxlen) {
    uint32_t l = 0;
    while (l + 8 <= maxlen) {
        uint64_t x, y;
        memcpy(&x, a + l, 8);
        memcpy(&y, b + l, 8);
        x ^= y;
        if (x) return l + (uint32_t)(__builtin_ctzll(x) >> 3);
        l += 8;
    }
    while (l < maxlen && a[l] == b[l]) l++;
    return l;
}

#endif
