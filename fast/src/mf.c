/* mf.c: binary-tree match finder (hash3 + hash4 heads, cyclic child arrays over a power-of-two window). */
#include <stdlib.h>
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

/* Insert pos (needs pos + 4 <= n). If out is non-NULL, also list matches. */
static inline uint32_t bt_step(mf *m, size_t pos, uint32_t maxlen, uint32_t extmax, mf_match *out) {
    /* maxlen is the data left in the buffer: the tree walk must never stop on an artificial limit */
    const uint8_t *buf = m->buf, *cur = buf + pos;
    uint32_t v;
    memcpy(&v, cur, 4);
    uint32_t i3 = ((v & 0xFFFFFFu) * 0x9E3779B1u) >> (32 - H3_BITS);
    uint32_t i4 = (v * 0x85EBCA6Bu) >> (32 - m->hash_bits);
#ifndef F_PF1
#define F_PF1 24
#endif
#ifndef F_PF2
#define F_PF2 12
#endif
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
    if (count && best >= m->nice && extmax > best) {
        /* the walk was capped at the nice length: extend the longest entry */
        uint32_t l = best + mf_match_len(cur + best, cur + best - out[count - 1].dist, extmax - best);
        out[count - 1].len = l;
    }
    return count;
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

uint32_t mf_find(mf *m, size_t pos, uint32_t maxlen, mf_match *out) {
    mf_skip(m, pos);
    uint32_t cnt = 0;
    if (pos + 4 <= m->n) {
        size_t rem = m->n - pos;
        uint32_t room = rem < 0xFFFFFFFFu ? (uint32_t)rem : 0xFFFFFFFFu;
        if (maxlen >= 4) {
            cnt = bt_step(m, pos, room, maxlen, out);
            /* clip to maxlen (block end), keeping the first entry that reaches it */
            while (cnt > 1 && out[cnt - 2].len >= maxlen) cnt--;
            if (cnt && out[cnt - 1].len > maxlen) out[cnt - 1].len = maxlen;
        } else bt_step(m, pos, room, 0, NULL);
    }
    m->next = pos + 1;
    return cnt;
}
