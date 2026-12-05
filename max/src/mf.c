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
    /* matches already found for the batch of positions [pbase, pbase + pn) (they are inserted in the trees too) */
    size_t pbase;
    unsigned pn;
    uint32_t pcnt[MF_BATCH];
    mf_match pres[MF_BATCH][MF_MAX_MATCHES];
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

/* One search-and-insert in progress. */
typedef struct {
    size_t pos;
    const uint8_t *cur;
    uint32_t *ptr0, *ptr1;
    uint32_t len0, len1, cand, limit, best, count, maxlen;
    int depth, active;
    mf_match *out;
} lane;

static inline uint32_t hash3(uint32_t v) { return ((v & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS); }
static inline uint32_t hash4(const mf *m, uint32_t v) { return (v * 0x85EBCA6Bu) >> (32 - m->hash_bits); }

/* Start inserting pos (needs pos + 4 <= n): take the hash heads, list the 3-byte candidate, set up the walk. */
static inline void lane_init(mf *m, lane *L, size_t pos, uint32_t v, uint32_t i3, uint32_t i4, mf_match *out) {
    const uint8_t *buf = m->buf, *cur = buf + pos;
    const uint32_t c3 = m->h3[i3], c4 = m->h4[i4];
    m->h3[i3] = (uint32_t)pos; m->h4[i4] = (uint32_t)pos;
    const size_t rem = m->n - pos;
    const uint32_t maxlen = rem < MF_MAX_LEN ? (uint32_t)rem : MF_MAX_LEN;
    const uint32_t limit = maxlen < m->nice ? maxlen : m->nice;
    uint32_t count = 0, best = MF_MIN_LEN - 1;
    if (out) {
        if (c3 != NIL && pos - c3 < m->wsize) {
            uint32_t w3;
            memcpy(&w3, buf + c3, 4);
            if (((w3 ^ v) & 0xFFFFFFu) == 0) {
                out[0].len = 3; out[0].dist = (uint32_t)(pos - c3); count = 1; best = 3;
                uint32_t l = mf_match_len(cur, cur - out[0].dist, limit);
                if (l > best) { best = l; out[0].len = l; }
            }
        }
    }
    const size_t cyc = pos & m->wmask;
    L->pos = pos; L->cur = cur;
    L->ptr1 = m->son + 2 * cyc; L->ptr0 = m->son + 2 * cyc + 1;
    L->len0 = L->len1 = 0; L->cand = c4;
    L->limit = limit; L->best = best; L->count = count; L->maxlen = maxlen;
    L->depth = m->depth; L->active = 1; L->out = out;
}

/* One tree node of the walk. Clears L->active when the walk ends (and finishes the match list). */
static inline void lane_step(const mf *m, lane *L) {
    /* Candidates older than wsize - MF_BATCH are dropped. A lane that inserts pos + j overwrites the child slot of
     * pos + j - wsize; an earlier lane of the same batch (distance <= MF_BATCH - 1 less) must not be able to reach that
     * node, or the lockstep walk would differ from the one-by-one walk. With this margin the batches stay exact
     * after the window has wrapped, so no batch has to fall back to a single lane. */
    const size_t pos = L->pos, wsize = m->wsize - MF_BATCH;
    const uint8_t *cur = L->cur, *buf = m->buf;
    const uint32_t cand = L->cand, limit = L->limit;
    if (cand == NIL || pos - cand >= wsize || L->depth-- <= 0) {
        *L->ptr0 = NIL; *L->ptr1 = NIL;
        goto done;
    }
    const uint32_t *pair = m->son + 2 * ((size_t)cand & m->wmask);
    const uint8_t *pb = buf + cand;
    /* both children are read up front, alongside the data, so the walk's critical path is
     * one load plus a compare per level (the buffer has MF_PAD bytes of padding for the 8-byte loads) */
    const uint32_t c0 = pair[0], c1 = pair[1];
    uint32_t len = L->len0 < L->len1 ? L->len0 : L->len1;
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
    if (L->out && len > L->best) {
        L->best = len;
        L->out[L->count].len = len; L->out[L->count].dist = (uint32_t)(pos - cand); L->count++;
    }
    if (len >= limit) { *L->ptr1 = c0; *L->ptr0 = c1; goto done; }
    if (!x) gt = pb[len] < cur[len];
    /* descend without a data-dependent branch: the compare outcome is a coin flip */
    uint32_t *wr = gt ? L->ptr1 : L->ptr0;
    uint32_t *nx = (uint32_t *)pair + gt;
    *wr = cand;
    L->ptr1 = gt ? nx : L->ptr1;
    L->ptr0 = gt ? L->ptr0 : nx;
    L->len1 = gt ? len : L->len1;
    L->len0 = gt ? L->len0 : len;
    const uint32_t nc = gt ? c1 : c0;
    L->cand = nc;
    /* start the next level's loads now; the other lanes run before this lane's next step */
    __builtin_prefetch(m->son + 2 * ((size_t)nc & m->wmask));
    __builtin_prefetch(buf + nc);
    return;
done:
    L->active = 0;
    if (L->count && L->best >= m->nice && L->maxlen > L->best) {
        /* the walk was capped at the nice length: extend the longest entry */
        uint32_t l = L->best + mf_match_len(cur + L->best, cur + L->best - L->out[L->count - 1].dist, L->maxlen - L->best);
        L->out[L->count - 1].len = l;
    }
}

/* Insert nb positions [pos, pos + nb) whose hash groups are pairwise distinct, walking their trees in
 * lockstep: the walks are chains of cache misses, and independent chains overlap. out[j] (may be NULL)
 * gets the matches of pos + j. Distinct groups make the walks independent, so the trees come out as
 * if the positions had been inserted one after the other. */
static inline __attribute__((always_inline)) void bt_batch_k(mf *m, size_t pos, const unsigned nb, const uint32_t *vs, const uint32_t *i3s,
                                                            const uint32_t *i4s, mf_match **outs, uint32_t *counts) {
    lane L[MF_BATCH];
#pragma GCC unroll 8
    for (unsigned j = 0; j < nb; j++) lane_init(m, &L[j], pos + j, vs[j], i3s[j], i4s[j], outs ? outs[j] : NULL);
    for (unsigned live = nb; live;) {
        live = 0;
#pragma GCC unroll 8
        for (unsigned j = 0; j < nb; j++)
            if (L[j].active) { lane_step(m, &L[j]); live += (unsigned)L[j].active; }
    }
    if (counts) for (unsigned j = 0; j < nb; j++) counts[j] = L[j].count;
}

static void bt_batch(mf *m, size_t pos, unsigned nb, const uint32_t *vs, const uint32_t *i3s, const uint32_t *i4s,
                     mf_match **outs, uint32_t *counts) {
    switch (nb) {
    case 8: bt_batch_k(m, pos, 8, vs, i3s, i4s, outs, counts); break;
    case 7: bt_batch_k(m, pos, 7, vs, i3s, i4s, outs, counts); break;
    case 6: bt_batch_k(m, pos, 6, vs, i3s, i4s, outs, counts); break;
    case 5: bt_batch_k(m, pos, 5, vs, i3s, i4s, outs, counts); break;
    case 4: bt_batch_k(m, pos, 4, vs, i3s, i4s, outs, counts); break;
    case 3: bt_batch_k(m, pos, 3, vs, i3s, i4s, outs, counts); break;
    case 2: bt_batch_k(m, pos, 2, vs, i3s, i4s, outs, counts); break;
    default: bt_batch_k(m, pos, 1, vs, i3s, i4s, outs, counts); break;
    }
}

/* How many positions starting at pos can be walked together (at most want, and only while pos + j + 4 <= n,
 * with distinct hash groups: positions in one group share a tree, so their walks depend on each other). Fills the per-lane hashes. */
static inline unsigned batch_prepare(const mf *m, size_t pos, unsigned want, uint32_t *vs, uint32_t *i3s, uint32_t *i4s) {
    unsigned nb = 0;
    while (nb < want && pos + nb + 4 <= m->n) {
        uint32_t v;
        memcpy(&v, m->buf + pos + nb, 4);
        uint32_t a = hash3(v), b = hash4(m, v);
        unsigned j = 0;
        while (j < nb && i4s[j] != b) j++;
        if (j < nb) break;
        vs[nb] = v; i3s[nb] = a; i4s[nb] = b; nb++;
    }
    return nb;
}

void mf_skip(mf *m, size_t to) {
    uint32_t vs[MF_BATCH], i3s[MF_BATCH], i4s[MF_BATCH];
    while (m->next < to) {
        size_t i = m->next;
        if (i + 4 > m->n) { m->next = to; break; }
        size_t left = to - i;
        unsigned nb = batch_prepare(m, i, left < MF_BATCH ? (unsigned)left : MF_BATCH, vs, i3s, i4s);
        bt_batch(m, i, nb, vs, i3s, i4s, NULL, NULL);
        m->next = i + nb;
    }
}

const mf_match *mf_find(mf *m, size_t pos, uint32_t *count) {
    if (pos >= m->pbase && pos - m->pbase < m->pn) {
        unsigned j = (unsigned)(pos - m->pbase);
        *count = m->pcnt[j];
        return m->pres[j];
    }
    mf_skip(m, pos);
    if (pos + 4 > m->n) { m->next = pos + 1; *count = 0; return m->pres[0]; }
    uint32_t vs[MF_BATCH], i3s[MF_BATCH], i4s[MF_BATCH];
    unsigned nb = batch_prepare(m, pos, MF_BATCH, vs, i3s, i4s);
    mf_match *outs[MF_BATCH];
    for (unsigned j = 0; j < nb; j++) outs[j] = m->pres[j];
    {   /* hints only (no effect on the output): warm the hash heads of the next batch */
        const unsigned sh = 32 - m->hash_bits;
        for (unsigned j = 0; j < MF_BATCH; j++) {
            uint32_t v;
            memcpy(&v, m->buf + pos + MF_BATCH + j, 4);
            __builtin_prefetch(m->h4 + ((v * 0x85EBCA6Bu) >> sh));
        }
    }
    bt_batch(m, pos, nb, vs, i3s, i4s, outs, m->pcnt);
    m->pbase = pos; m->pn = nb;
    m->next = pos + nb;
    *count = m->pcnt[0];
    return m->pres[0];
}
