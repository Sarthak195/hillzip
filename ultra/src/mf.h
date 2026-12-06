/* mf.h: binary-tree match finder interface (encoder side only). */
#ifndef HZ_MF_H
#define HZ_MF_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "hz.h"

#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "little-endian target required"
#endif

#define MF_MIN_LEN 3 /* shortest match mf_find returns (shorter ones only come from rep distances) */
#define MF_MAX_LEN 273 /* longest match the format codes */
#define MF_MAX_MATCHES 288
#define MF_BATCH 8 /* positions searched together by mf_find */
#define MF_PAD (2 * MF_BATCH + 8) /* mf_new needs this many readable bytes after buf[n-1] (8-byte compares, hash look-ahead) */

typedef struct { uint32_t len, dist; } mf_match; /* dist: 1 = previous byte */

typedef struct mf mf;

/* malloc that asks for huge pages on big blocks (for tables walked at random). Free with free(). */
void *mf_big_alloc(size_t bytes);

mf *mf_new(const uint8_t *buf, size_t n, const hz_params *p);
void mf_free(mf *m);

/* Insert every position in [next, to) into the trees without searching. */
void mf_skip(mf *m, size_t to);

/* Insert pos and list its matches: the returned array holds strictly increasing lengths
 * (>= MF_MIN_LEN, <= maxlen), each with the smallest distance found for it,
 * where maxlen = min(MF_MAX_LEN, n - pos). Its entry count goes to *count.
 * The search stops at the tree depth limit or once a match reaches the nice
 * length (then it is extended up to maxlen). Positions must be asked for in
 * increasing order. The array stays valid until the next mf_find call; a few positions after pos may be searched ahead of time
 * (their results are kept for their own call), so a later mf_skip over them is a no-op. */
const mf_match *mf_find(mf *m, size_t pos, uint32_t *count);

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
