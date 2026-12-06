/* mf.c: binary-tree match finder (hash3 + hash4 heads, cyclic child arrays over a power-of-two window). */
#include <stdlib.h>
#include "mf.h"

#define NIL 0xFFFFFFFFu
#define H3_BITS 18
#ifndef F_LA
#define F_LA 8 /* positions whose tree walks run interleaved */
#endif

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
    /* look-ahead results: mf_find lists the matches of F_LA consecutive positions at once (see mf_batch) */
    size_t rpos, rend;      /* first position of the batch and the end of the block it was made for */
    unsigned rn;
    uint32_t rcnt[F_LA];
    mf_match rout[F_LA][MF_MAX_MATCHES];
};

mf *mf_new(const uint8_t *buf, size_t n, const hf_params *p) {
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
    m->h4 = (uint32_t *)malloc(sizeof(uint32_t) << hb);
    m->son = (uint32_t *)malloc(2 * w * sizeof(uint32_t));
    if (!m->h3 || !m->h4 || !m->son) { mf_free(m); return NULL; }
    memset(m->h3, 0xFF, sizeof(uint32_t) << H3_BITS);
    memset(m->h4, 0xFF, sizeof(uint32_t) << hb);
    return m;
}

void mf_free(mf *m) {
    if (!m) return;
    free(m->h3); free(m->h4); free(m->son); free(m);
}

#ifndef F_PF1
#define F_PF1 24
#endif
#ifndef F_PF2
#define F_PF2 12
#endif

/* State of one tree walk: insert pos and, when out is set, list its matches. */
typedef struct {
    size_t pos;
    uint32_t *ptr0, *ptr1;
    uint32_t cand, len0, len1, limit, extmax, count, best;
    int depth;
    mf_match *lst;
} walk_t;

/* Head slots of pos (needs pos + 4 <= n): read the old heads, write pos, check the 3-byte candidate, start the walk.
 * maxlen is the data left in the buffer: the tree walk must never stop on an artificial limit. */
static inline void bt_begin(mf *m, walk_t *w, size_t pos, uint32_t maxlen, uint32_t extmax, mf_match *out) {
    const uint8_t *buf = m->buf, *cur = buf + pos;
    uint32_t v;
    memcpy(&v, cur, 4);
    uint32_t i3 = ((v & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS);
    uint32_t i4 = (v * 0x85EBCA6Bu) >> (32 - m->hash_bits);
    if (pos + F_PF1 + 4 <= m->n) { /* hide the cache misses of upcoming positions: head slots first, then the nodes they point to */
        uint32_t v1, v2;
        memcpy(&v1, buf + pos + F_PF1, 4);
        __builtin_prefetch(&m->h4[(v1 * 0x85EBCA6Bu) >> (32 - m->hash_bits)]);
        __builtin_prefetch(&m->h3[((v1 & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS)]);
        memcpy(&v2, buf + pos + F_PF2, 4);
        uint32_t p4 = m->h4[(v2 * 0x85EBCA6Bu) >> (32 - m->hash_bits)], p3 = m->h3[((v2 & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS)];
        if (p4 != NIL) { __builtin_prefetch(m->son + 2 * ((size_t)p4 & m->wmask)); __builtin_prefetch(buf + p4); }
        if (p3 != NIL) __builtin_prefetch(buf + p3);
    }
    uint32_t c3 = m->h3[i3], c4 = m->h4[i4];
    m->h3[i3] = (uint32_t)pos; m->h4[i4] = (uint32_t)pos;

    w->pos = pos; w->lst = out;
    w->limit = maxlen < m->nice ? maxlen : m->nice;
    w->extmax = extmax; w->count = 0; w->best = MF_MIN_LEN - 1;
    const size_t wsize = m->wsize;
    if (out) {
        if (c3 != NIL && pos - c3 < wsize) {
            uint32_t w3;
            memcpy(&w3, buf + c3, 4);
            if (((w3 ^ v) & 0xFFFFFFu) == 0) {
                out[0].len = 3; out[0].dist = (uint32_t)(pos - c3); w->count = 1; w->best = 3;
            }
        }
        if (w->count) {
            uint32_t l = mf_match_len(cur, cur - out[w->count - 1].dist, w->limit);
            if (l > w->best) { w->best = l; out[w->count - 1].len = l; }
        }
    }
    size_t cyc = pos & m->wmask;
    w->ptr1 = m->son + 2 * cyc;
    w->ptr0 = m->son + 2 * cyc + 1;
    w->len0 = w->len1 = 0; w->cand = c4; w->depth = m->depth;
    if (c4 != NIL) { __builtin_prefetch(m->son + 2 * ((size_t)c4 & m->wmask)); __builtin_prefetch(buf + c4); }
}

/* One step of the walk; returns 0 when it is finished. */
static inline int bt_iter(mf *m, walk_t *w) {
    const uint8_t *buf = m->buf, *cur = buf + w->pos;
    uint32_t cand = w->cand;
    if (cand == NIL || w->pos - cand >= m->wsize || w->depth-- <= 0) { *w->ptr0 = NIL; *w->ptr1 = NIL; return 0; }
    uint32_t *pair = m->son + 2 * ((size_t)cand & m->wmask);
    uint32_t len = w->len0 < w->len1 ? w->len0 : w->len1;
    const uint8_t *pb = buf + cand;
    if (pb[len] == cur[len]) {
        len += 1;
        len = len + mf_match_len(cur + len, pb + len, w->limit - len);
        if (w->lst && len > w->best) {
            w->best = len;
            w->lst[w->count].len = len; w->lst[w->count].dist = (uint32_t)(w->pos - cand); w->count++;
        }
        if (len >= w->limit) { *w->ptr1 = pair[0]; *w->ptr0 = pair[1]; return 0; }
    }
    uint32_t nx;
    if (pb[len] < cur[len]) { *w->ptr1 = cand; w->ptr1 = pair + 1; nx = *w->ptr1; w->len1 = len; }
    else { *w->ptr0 = cand; w->ptr0 = pair; nx = *w->ptr0; w->len0 = len; }
    w->cand = nx;
    if (nx != NIL) { /* other walks run while the next node arrives */
        __builtin_prefetch(m->son + 2 * ((size_t)nx & m->wmask));
        __builtin_prefetch(buf + nx + (w->len0 < w->len1 ? w->len0 : w->len1));
    }
    return 1;
}

static inline uint32_t bt_end(mf *m, walk_t *w) {
    if (w->count && w->best >= m->nice && w->extmax > w->best) {
        /* the walk was capped at the nice length: extend the longest entry */
        const uint8_t *cur = m->buf + w->pos;
        uint32_t l = w->best + mf_match_len(cur + w->best, cur + w->best - w->lst[w->count - 1].dist, w->extmax - w->best);
        w->lst[w->count - 1].len = l;
    }
    return w->count;
}

/* Insert pos (needs pos + 4 <= n). If out is non-NULL, also list matches. */
static inline uint32_t bt_step(mf *m, size_t pos, uint32_t maxlen, uint32_t extmax, mf_match *out) {
    walk_t w;
    bt_begin(m, &w, pos, maxlen, extmax, out);
    while (bt_iter(m, &w)) {}
    return bt_end(m, &w);
}

void mf_skip(mf *m, size_t to) {
    size_t n = m->n;
    for (size_t i = m->next; i < to; i++) {
        if (i + 4 > n) continue;
        size_t rem = n - i;
        bt_step(m, i, rem < 0xFFFFFFFFu ? (uint32_t)rem : 0xFFFFFFFFu, 0, NULL);
    }
    if (to > m->next) m->next = to;
}

/* Insert and search up to F_LA consecutive positions from pos at once, their tree walks interleaved so that the cache misses of
 * one overlap with the work of the others. The result is the same as doing them one by one: a walk only reads and writes
 * the nodes of the tree of its own hash head, so walks with different heads are independent, and the batch ends at the first
 * position whose head equals an earlier one. end: the end of the block (match lengths are clipped to it). */
static void mf_batch(mf *m, size_t pos, size_t end) {
    walk_t w[F_LA];
    uint32_t heads[F_LA];
    unsigned k = 0, act = 0;
    while (k < F_LA && pos + k + 4 <= m->n && end - (pos + k) >= 4) {
        uint32_t v;
        memcpy(&v, m->buf + pos + k, 4);
        uint32_t i4 = (v * 0x85EBCA6Bu) >> (32 - m->hash_bits);
        unsigned j = 0;
        while (j < k && heads[j] != i4) j++;
        if (j < k) break;
        heads[k] = i4;
        size_t rem = m->n - (pos + k);
        bt_begin(m, &w[k], pos + k, rem < 0xFFFFFFFFu ? (uint32_t)rem : 0xFFFFFFFFu, (uint32_t)(end - (pos + k)), m->rout[k]);
        act |= 1u << k;
        k++;
    }
    while (act) {
        for (unsigned j = 0; j < k; j++) if ((act >> j & 1) && !bt_iter(m, &w[j])) act &= ~(1u << j);
    }
    for (unsigned j = 0; j < k; j++) m->rcnt[j] = w[j].count; /* the longest entry is extended when the position is served: most are skipped over */
    m->rpos = pos; m->rend = end; m->rn = k;
}

uint32_t mf_find(mf *m, size_t pos, uint32_t maxlen, mf_match *out) {
    size_t end = pos + maxlen;
    if (!(m->rn && pos >= m->rpos && pos < m->rpos + m->rn && m->rend == end)) {
        m->rn = 0;
        mf_skip(m, pos);
        if (pos + 4 > m->n || maxlen < 4) { /* too close to the end of the data or the block: insert only */
            if (pos + 4 <= m->n) {
                size_t rem = m->n - pos;
                bt_step(m, pos, rem < 0xFFFFFFFFu ? (uint32_t)rem : 0xFFFFFFFFu, 0, NULL);
            }
            m->next = pos + 1;
            return 0;
        }
        mf_batch(m, pos, end);
        m->next = pos + m->rn;
    }
    unsigned k = (unsigned)(pos - m->rpos);
    uint32_t cnt = m->rcnt[k];
    memcpy(out, m->rout[k], cnt * sizeof *out);
    if (cnt && out[cnt - 1].len >= m->nice && maxlen > out[cnt - 1].len) { /* the walk was capped at the nice length: extend the longest entry */
        const uint8_t *cur = m->buf + pos;
        uint32_t b = out[cnt - 1].len;
        out[cnt - 1].len = b + mf_match_len(cur + b, cur + b - out[cnt - 1].dist, maxlen - b);
    }
    /* clip to maxlen (block end), keeping the first entry that reaches it */
    while (cnt > 1 && out[cnt - 2].len >= maxlen) cnt--;
    if (cnt && out[cnt - 1].len > maxlen) out[cnt - 1].len = maxlen;
    return cnt;
}
