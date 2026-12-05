/* mf.c: hash-chain match finder (4-byte hash, ring-buffer prev links over a power-of-two window). */
#include <stdlib.h>
#include "mf.h"

#define NIL 0xFFFFFFFFu

struct mf {
    const uint8_t *buf;
    size_t n;
    uint32_t *head;  /* hash -> most recent position */
    uint32_t *prev;  /* pos & wmask -> previous position with same hash */
    size_t wsize, wmask;
    size_t next;     /* first position not yet inserted */
    int hash_bits;
    int depth;
    uint32_t nice;
};

static inline uint32_t hash4(const uint8_t *p, int bits) {
    uint32_t v;
    memcpy(&v, p, 4);
    return (v * 0x9E3779B1u) >> (32 - bits);
}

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
    m->head = (uint32_t *)malloc(sizeof(uint32_t) << hb);
    m->prev = (uint32_t *)malloc(w * sizeof(uint32_t));
    if (!m->head || !m->prev) { mf_free(m); return NULL; }
    memset(m->head, 0xFF, sizeof(uint32_t) << hb);
    return m;
}

void mf_free(mf *m) {
    if (!m) return;
    free(m->head); free(m->prev); free(m);
}

static inline void insert(mf *m, size_t pos) {
    if (pos + MF_MIN_LEN > m->n) return;
    uint32_t h = hash4(m->buf + pos, m->hash_bits);
    m->prev[pos & m->wmask] = m->head[h];
    m->head[h] = (uint32_t)pos;
}

void mf_skip(mf *m, size_t to) {
    for (size_t i = m->next; i < to; i++) insert(m, i);
    if (to > m->next) m->next = to;
}

uint32_t mf_find(mf *m, size_t pos, uint32_t maxlen, uint32_t *dist_out) {
    mf_skip(m, pos);
    if (maxlen < MF_MIN_LEN || pos + MF_MIN_LEN > m->n) { m->next = pos + 1; return 0; }
    const uint8_t *buf = m->buf, *cur = buf + pos;
    uint32_t h = hash4(cur, m->hash_bits);
    uint32_t cand = m->head[h], best = MF_MIN_LEN - 1, best_dist = 0;
    int depth = m->depth;
    while (cand != NIL && depth-- > 0) {
        size_t dist = pos - cand;
        if (dist >= m->wsize) break;
        if (buf[cand + best] == cur[best]) {
            uint32_t l = mf_match_len(cur, buf + cand, maxlen);
            if (l > best) {
                best = l; best_dist = (uint32_t)dist;
                if (l >= m->nice || l >= maxlen) break;
            }
        }
        uint32_t nx = m->prev[cand & m->wmask];
        if (nx >= cand) break; /* NIL or stale link */
        cand = nx;
    }
    m->prev[pos & m->wmask] = m->head[h];
    m->head[h] = (uint32_t)pos;
    m->next = pos + 1;
    if (best < MF_MIN_LEN) return 0;
    *dist_out = best_dist;
    return best;
}
