/* mf.c: binary-tree match finder (hash2 + hash3 + hash4 heads, cyclic child arrays over a power-of-two window). */
#include <stdlib.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#include "mf.h"

#define NIL 0xFFFFFFFFu
#define H2_BITS 16
#define H3_BITS 18

struct mf {
    const uint8_t *buf;
    size_t n;
    uint32_t *h2, *h3, *h4; /* hash -> most recent position */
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
    m->h2 = (uint32_t *)malloc(sizeof(uint32_t) << H2_BITS);
    m->h3 = (uint32_t *)malloc(sizeof(uint32_t) << H3_BITS);
    m->h4 = (uint32_t *)mf_big_alloc(sizeof(uint32_t) << hb);
    m->son = (uint32_t *)mf_big_alloc(2 * w * sizeof(uint32_t));
    if (!m->h2 || !m->h3 || !m->h4 || !m->son) { mf_free(m); return NULL; }
    memset(m->h2, 0xFF, sizeof(uint32_t) << H2_BITS);
    memset(m->h3, 0xFF, sizeof(uint32_t) << H3_BITS);
    memset(m->h4, 0xFF, sizeof(uint32_t) << hb);
    return m;
}

void mf_free(mf *m) {
    if (!m) return;
    free(m->h2); free(m->h3); free(m->h4); free(m->son); free(m);
}

/* Insert pos (needs pos + 4 <= n). If out is non-NULL, also list matches. */
static inline uint32_t bt_step(mf *m, size_t pos, uint32_t maxlen, mf_match *out) {
    const uint8_t *buf = m->buf, *cur = buf + pos;
    uint32_t v;
    memcpy(&v, cur, 4);
    uint32_t i2 = v & 0xFFFFu;
    uint32_t i3 = ((v & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS);
    uint32_t i4 = (v * 0x85EBCA6Bu) >> (32 - m->hash_bits);
    uint32_t c2 = m->h2[i2], c3 = m->h3[i3], c4 = m->h4[i4];
    m->h2[i2] = (uint32_t)pos; m->h3[i3] = (uint32_t)pos; m->h4[i4] = (uint32_t)pos;

    uint32_t limit = maxlen < m->nice ? maxlen : m->nice;
    uint32_t count = 0, best = 1;
    const size_t wsize = m->wsize;
    if (out) {
        if (c2 != NIL && pos - c2 < wsize) { out[0].len = 2; out[0].dist = (uint32_t)(pos - c2); count = 1; best = 2; }
        if (c3 != NIL && pos - c3 < wsize) {
            uint32_t w3;
            memcpy(&w3, buf + c3, 4);
            if (((w3 ^ v) & 0xFFFFFFu) == 0) {
                if (count && out[0].dist == (uint32_t)(pos - c3)) count = 0; /* same candidate: replace the len-2 entry */
                out[count].len = 3; out[count].dist = (uint32_t)(pos - c3); count++; best = 3;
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
        uint32_t *pair = son + 2 * ((size_t)cand & m->wmask);
        uint32_t len = len0 < len1 ? len0 : len1;
        const uint8_t *pb = buf + cand;
        if (pb[len] == cur[len]) {
            len += 1;
            len = len + mf_match_len(cur + len, pb + len, limit - len);
            if (out && len > best) {
                best = len;
                out[count].len = len; out[count].dist = (uint32_t)(pos - cand); count++;
            }
            if (len >= limit) { *ptr1 = pair[0]; *ptr0 = pair[1]; break; }
        }
        if (pb[len] < cur[len]) { *ptr1 = cand; ptr1 = pair + 1; cand = *ptr1; len1 = len; }
        else { *ptr0 = cand; ptr0 = pair; cand = *ptr0; len0 = len; }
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
