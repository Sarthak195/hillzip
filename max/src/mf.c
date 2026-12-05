/* mf.c: binary-tree match finder (hash3 + hash4 heads, cyclic child arrays over a power-of-two window). */
#include <stdlib.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#include "mf.h"

#define NIL 0xFFFFFFFFu
#define H3_BITS 18

struct mf {
    const uint8_t *buf;
    size_t n;
    uint32_t *h3, *h4;      /* hash -> most recent position */
    uint32_t *son;          /* 2 children per (pos & wmask): [0] smaller suffixes, [1] larger */
    size_t wsize, wmask;
    size_t next;            /* first position not yet inserted */
    int hash_bits;
    int depth;
    uint32_t nice;
};

/* Big tables are walked at random: ask for huge pages to cut TLB misses (a hint, ignored where unsupported). */
void *mf_big_alloc(size_t bytes) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    const size_t al = (size_t)2 << 20;
    size_t sz = (bytes + al - 1) & ~(al - 1);
    void *q = aligned_alloc(al, sz);
    if (q) madvise(q, sz, MADV_HUGEPAGE);
    return q;
#else
    return malloc(bytes);
#endif
}

mf *mf_new(const uint8_t *buf, size_t n, const hz_params *p) {
    mf *m = (mf *)calloc(1, sizeof *m);
    if (!m) return NULL;
    m->buf = buf; m->n = n; m->depth = p->chain_depth; m->nice = (uint32_t)p->nice_len;
    size_t cap = (size_t)1 << p->window_log, w = 4096;
    while (w < n && w < cap) w <<= 1;
    m->wsize = w; m->wmask = w - 1;
    int hb = p->hash_bits;
    while (hb > 10 && ((size_t)1 << (hb - 1)) >= n) hb--;
    m->hash_bits = hb;
    m->h3 = (uint32_t *)malloc(sizeof(uint32_t) << H3_BITS);
    m->h4 = (uint32_t *)mf_big_alloc(sizeof(uint32_t) << hb);
    m->son = (uint32_t *)mf_big_alloc(2 * w * sizeof(uint32_t));
    if (!m->h3 || !m->h4 || !m->son) { mf_free(m); return NULL; }
    memset(m->h3, 0xFF, sizeof(uint32_t) << H3_BITS);
    memset(m->h4, 0xFF, sizeof(uint32_t) << hb);
    return m;
}

void mf_free(mf *m) {
    if (!m) return;
    free(m->h3); free(m->h4); free(m->son); free(m);
}

/* Insert pos (needs pos + 4 <= n). If out is non-NULL, also list matches. */
static inline uint32_t bt_step(mf *m, size_t pos, uint32_t maxlen, mf_match *out) {
    const uint8_t *buf = m->buf, *cur = buf + pos;
    uint32_t v;
    memcpy(&v, cur, 4);
    uint32_t i3 = ((v & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS);
    uint32_t i4 = (v * 0x85EBCA6Bu) >> (32 - m->hash_bits);
    uint32_t c3 = m->h3[i3], c4 = m->h4[i4];
    m->h3[i3] = (uint32_t)pos; m->h4[i4] = (uint32_t)pos;
    {
        /* hints only (no effect on the output): warm what the next positions will touch.
         * h4 line three ahead, first candidate two ahead, children of the first candidate one ahead. */
        const unsigned sh = 32 - m->hash_bits;
        const size_t wm = m->wmask;
        uint32_t v1, v2, v3;
        memcpy(&v1, cur + 1, 4); memcpy(&v2, cur + 2, 4); memcpy(&v3, cur + 3, 4);
        __builtin_prefetch(m->h4 + ((v3 * 0x85EBCA6Bu) >> sh));
        uint32_t n2 = m->h4[(v2 * 0x85EBCA6Bu) >> sh];
        if (n2 != NIL && pos - n2 < m->wsize) {
            __builtin_prefetch(m->son + 2 * ((size_t)n2 & wm));
            __builtin_prefetch(buf + n2);
        }
        uint32_t n1 = m->h4[(v1 * 0x85EBCA6Bu) >> sh];
        if (n1 != NIL && pos - n1 < m->wsize) {
            const uint32_t *pr = m->son + 2 * ((size_t)n1 & wm);
            uint32_t k0 = pr[0], k1 = pr[1];
            if (k0 != NIL) { __builtin_prefetch(m->son + 2 * ((size_t)k0 & wm)); __builtin_prefetch(buf + k0); }
            if (k1 != NIL) { __builtin_prefetch(m->son + 2 * ((size_t)k1 & wm)); __builtin_prefetch(buf + k1); }
        }
    }

    uint32_t limit = maxlen < m->nice ? maxlen : m->nice;
    uint32_t count = 0, best = MF_MIN_LEN - 1;
    const size_t wsize = m->wsize;
    if (out) {
        if (c3 != NIL && pos - c3 < wsize) {
            uint32_t w3;
            memcpy(&w3, buf + c3, 4);
            if (((w3 ^ v) & 0xFFFFFFu) == 0) {
                out[0].len = 3; out[0].dist = (uint32_t)(pos - c3); count = 1; best = 3;
            }
        }
        if (count) {
            uint32_t l = mf_match_len(cur, cur - out[count - 1].dist, limit);
            if (l > best) { best = l; out[count - 1].len = l; }
        }
    }

    uint32_t *son = m->son, *ptr0, *ptr1;
    size_t cyc = pos & m->wmask;
    ptr1 = son + 2 * cyc;
    ptr0 = son + 2 * cyc + 1;
    uint32_t len0 = 0, len1 = 0, cand = c4;
    int depth = m->depth;
    for (;;) {
        if (cand == NIL || pos - cand >= wsize || depth-- <= 0) { *ptr0 = NIL; *ptr1 = NIL; break; }
        const uint32_t *pair = son + 2 * ((size_t)cand & m->wmask);
        const uint8_t *pb = buf + cand;
        /* both children are read up front, alongside the data, so the walk's critical path is
         * one load plus a compare per level (the buffer has MF_PAD bytes of padding for the 8-byte loads) */
        const uint32_t c0 = pair[0], c1 = pair[1];
        uint32_t len = len0 < len1 ? len0 : len1;
        uint64_t pw, cw;
        memcpy(&pw, pb + len, 8);
        memcpy(&cw, cur + len, 8);
        const uint64_t x = pw ^ cw;
        unsigned gt = 0;
        if (x) {
            len += (uint32_t)(__builtin_ctzll(x) >> 3);
            gt = __builtin_bswap64(pw) < __builtin_bswap64(cw);
        } else {
            len += 8;
            if (len < limit) len += mf_match_len(cur + len, pb + len, limit - len);
        }
        if (len > limit) len = limit;
        if (out && len > best) {
            best = len;
            out[count].len = len; out[count].dist = (uint32_t)(pos - cand); count++;
        }
        if (len >= limit) { *ptr1 = c0; *ptr0 = c1; break; }
        if (!x) gt = pb[len] < cur[len];
        /* descend without a data-dependent branch: the compare outcome is a coin flip */
        uint32_t *wr = gt ? ptr1 : ptr0;
        uint32_t *nx = (uint32_t *)pair + gt;
        *wr = cand;
        ptr1 = gt ? nx : ptr1;
        ptr0 = gt ? ptr0 : nx;
        len1 = gt ? len : len1;
        len0 = gt ? len0 : len;
        cand = gt ? c1 : c0;
    }
    if (count && best >= m->nice && maxlen > best) {
        /* the walk was capped at the nice length: extend the longest entry */
        uint32_t l = best + mf_match_len(cur + best, cur + best - out[count - 1].dist, maxlen - best);
        out[count - 1].len = l;
    }
    return count;
}

void mf_skip(mf *m, size_t to) {
    size_t n = m->n;
    for (size_t i = m->next; i < to; i++) {
        if (i + 4 > n) continue;
        size_t rem = n - i;
        bt_step(m, i, rem < MF_MAX_LEN ? (uint32_t)rem : MF_MAX_LEN, NULL);
    }
    if (to > m->next) m->next = to;
}

uint32_t mf_find(mf *m, size_t pos, uint32_t maxlen, mf_match *out) {
    mf_skip(m, pos);
    m->next = pos + 1;
    if (maxlen < 4 || pos + 4 > m->n) return 0;
    return bt_step(m, pos, maxlen, out);
}
