/* lz.c: LZ77 symbol model (literal / match / rep0-3) over the range coder, lazy-parse encoder, bounds-checked decoder. */
#include <stdlib.h>
#include <string.h>
#include "hz.h"
#include "mf.h"
#include "rc.h"

#define LZ_NSTATE 27 /* last three symbol kinds */
#define LZ_NREP 4
#define LZ_MIN_LEN 2
#define LZ_MAX_LEN 273 /* 2 + 8 + 8 + 256 - 1 */
#define LZ_LC_MAX 8
#define LZ_LP_MAX 4
#define LZ_LIT_BITS 8 /* lc + lp <= 8 */
#define LZ_LIT_SIZE 0x300 /* plain tree (0x100) + two matched-bit trees */
#define LZ_PB_MAX 4
#define LZ_SLOTS 64
#define LZ_SPEC_SLOTS 14 /* slots < 14 code all footer bits with a reverse bit-tree */
#define LZ_ALIGN_BITS 4

enum { K_LIT = 0, K_MATCH = 1, K_REP = 2 };

hz_params hz_params_default(void) {
    hz_params p = {
        .lc = 5, .lp = 2, .pb = 2,
        .chain_depth = 64, .nice_len = 128, .lazy_max = 64,
        .hash_bits = 22, .window_log = 26,
    };
    return p;
}

/* ---- model: only prob_t members, so it can be initialised as one flat array ---- */
typedef struct {
    prob_t choice, choice2;
    prob_t low[1 << LZ_PB_MAX][8];  /* lengths 2..9, 3-bit tree per position ctx */
    prob_t mid[1 << LZ_PB_MAX][8];  /* lengths 10..17 */
    prob_t high[256];               /* lengths 18..273 */
} len_model;

typedef struct {
    prob_t is_match[LZ_NSTATE][1 << LZ_PB_MAX];
    prob_t is_rep[LZ_NSTATE];
    prob_t rep_sel[LZ_NSTATE][LZ_NREP - 1];
    prob_t lit[1 << LZ_LIT_BITS][LZ_LIT_SIZE];
    len_model len, rep_len;
    prob_t dist_slot[4][LZ_SLOTS];          /* by min(len-2, 3) */
    prob_t dist_spec[LZ_SPEC_SLOTS][32];
    prob_t dist_align[1 << LZ_ALIGN_BITS];
} lz_model;

typedef struct {
    lz_model *m;
    unsigned st;              /* history of last 3 symbol kinds, base 3 */
    uint32_t rep[LZ_NREP];    /* 0-based distances, most recent first */
    unsigned lc, lmask, pmask; /* lmask: position mask for literal context */
} lz_ctx;

static int ctx_init(lz_ctx *c, const hz_params *p) {
    if (p->lc < 0 || p->lc > LZ_LC_MAX || p->lp < 0 || p->lp > LZ_LP_MAX || p->lc + p->lp > LZ_LIT_BITS ||
        p->pb < 0 || p->pb > LZ_PB_MAX) return -1;
    c->m = (lz_model *)malloc(sizeof(lz_model));
    if (!c->m) return -1;
    prob_t *a = (prob_t *)c->m;
    for (size_t i = 0; i < sizeof(lz_model) / sizeof(prob_t); i++) a[i] = RC_PROB_INIT;
    c->st = 0;
    for (int i = 0; i < LZ_NREP; i++) c->rep[i] = 0;
    c->lc = (unsigned)p->lc;
    c->lmask = (1u << p->lp) - 1;
    c->pmask = (1u << p->pb) - 1;
    return 0;
}

static inline void hist_push(lz_ctx *c, unsigned kind) { c->st = (c->st % 9) * 3 + kind; }

static inline void rep_touch(lz_ctx *c, int r) {
    uint32_t v = c->rep[r];
    for (int i = r; i > 0; i--) c->rep[i] = c->rep[i - 1];
    c->rep[0] = v;
}

static inline void rep_push(lz_ctx *c, uint32_t d) {
    for (int i = LZ_NREP - 1; i > 0; i--) c->rep[i] = c->rep[i - 1];
    c->rep[0] = d;
}

static inline uint32_t dist_slot_of(uint32_t d) {
    if (d < 4) return d;
    uint32_t hb = 31 - (uint32_t)__builtin_clz(d);
    return hb * 2 + ((d >> (hb - 1)) & 1);
}

/* ---- symbol encoding ---- */
static void enc_len(rc_enc *e, len_model *lm, uint32_t l, unsigned pctx) {
    if (l < 8) {
        rc_enc_bit(e, &lm->choice, 0);
        rc_enc_tree(e, lm->low[pctx], 3, l);
    } else if (l < 16) {
        rc_enc_bit(e, &lm->choice, 1); rc_enc_bit(e, &lm->choice2, 0);
        rc_enc_tree(e, lm->mid[pctx], 3, l - 8);
    } else {
        rc_enc_bit(e, &lm->choice, 1); rc_enc_bit(e, &lm->choice2, 1);
        rc_enc_tree(e, lm->high, 8, l - 16);
    }
}

static void enc_dist(rc_enc *e, lz_model *m, uint32_t d, uint32_t len) {
    uint32_t slot = dist_slot_of(d);
    rc_enc_tree(e, m->dist_slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3], 6, slot);
    if (slot >= 4) {
        int nb = (int)(slot >> 1) - 1;
        uint32_t rem = d - ((2u | (slot & 1)) << nb);
        if (slot < LZ_SPEC_SLOTS) {
            rc_enc_rtree(e, m->dist_spec[slot], nb, rem);
        } else {
            rc_enc_direct(e, rem >> LZ_ALIGN_BITS, nb - LZ_ALIGN_BITS);
            rc_enc_rtree(e, m->dist_align, LZ_ALIGN_BITS, rem & ((1u << LZ_ALIGN_BITS) - 1));
        }
    }
}

/* literal context: top lc bits of the previous byte, below lp low position bits */
static inline unsigned lit_ctx(const lz_ctx *c, size_t pos, unsigned prev) {
    return (((unsigned)pos & c->lmask) << c->lc) + (prev >> (8 - c->lc));
}

/* Literal right after a match or rep (LZMA's matched literal): the byte at the
 * rep0 distance is the likeliest value, so while the coded bits agree with it
 * they are coded under that byte's bit as extra context (0x100 / 0x200 trees).
 * After the first disagreeing bit the plain tree (offs == 0) takes over. */
static void enc_matched_lit(rc_enc *e, prob_t *probs, unsigned sym, unsigned mb) {
    unsigned m = 1, offs = 0x100;
    for (int i = 7; i >= 0; i--) {
        unsigned bit = (sym >> i) & 1;
        mb <<= 1;
        unsigned mbit = mb & offs;
        rc_enc_bit(e, &probs[offs + mbit + m], bit);
        m = (m << 1) | bit;
        offs &= bit ? mbit : ~mbit;
    }
}

static inline uint32_t dec_matched_lit(rc_dec *d, prob_t *probs, unsigned mb) {
    unsigned m = 1, offs = 0x100;
    do {
        mb <<= 1;
        unsigned mbit = mb & offs;
        unsigned bit = rc_dec_bit(d, &probs[offs + mbit + m]);
        m = (m << 1) | bit;
        offs &= bit ? mbit : ~mbit;
    } while (m < 0x100);
    return m & 0xFF;
}

static void put_lit(rc_enc *e, lz_ctx *c, const uint8_t *in, size_t pos) {
    lz_model *m = c->m;
    rc_enc_bit(e, &m->is_match[c->st][pos & c->pmask], 0);
    unsigned prev = pos ? in[pos - 1] : 0;
    prob_t *probs = m->lit[lit_ctx(c, pos, prev)];
    if (c->st % 3 != K_LIT) enc_matched_lit(e, probs, in[pos], in[pos - c->rep[0] - 1]);
    else rc_enc_tree(e, probs, 8, in[pos]);
    hist_push(c, K_LIT);
}

static void put_match(rc_enc *e, lz_ctx *c, size_t pos, uint32_t d, uint32_t len) {
    lz_model *m = c->m;
    unsigned pctx = (unsigned)pos & c->pmask;
    rc_enc_bit(e, &m->is_match[c->st][pctx], 1);
    rc_enc_bit(e, &m->is_rep[c->st], 0);
    enc_len(e, &m->len, len - LZ_MIN_LEN, pctx);
    enc_dist(e, m, d, len);
    rep_push(c, d);
    hist_push(c, K_MATCH);
}

static void put_rep(rc_enc *e, lz_ctx *c, size_t pos, int r, uint32_t len) {
    lz_model *m = c->m;
    unsigned pctx = (unsigned)pos & c->pmask;
    rc_enc_bit(e, &m->is_match[c->st][pctx], 1);
    rc_enc_bit(e, &m->is_rep[c->st], 1);
    rc_enc_bit(e, &m->rep_sel[c->st][0], r > 0);
    if (r > 0) {
        rc_enc_bit(e, &m->rep_sel[c->st][1], r > 1);
        if (r > 1) rc_enc_bit(e, &m->rep_sel[c->st][2], r > 2);
    }
    enc_len(e, &m->rep_len, len - LZ_MIN_LEN, pctx);
    rep_touch(c, r);
    hist_push(c, K_REP);
}

/* ---- parser: candidate search + lazy matching ---- */
typedef struct {
    uint32_t len;
    uint32_t dist; /* 1-based, only for rep < 0 */
    int rep;       /* rep slot, or -1 for a new match */
    int gain;      /* heuristic bytes-saved score, higher is better */
} cand_t;

static inline int ilog2u(uint32_t x) { return 31 - __builtin_clz(x | 1); }

static cand_t find_best(const uint8_t *in, size_t n, size_t pos, mf *mf, const lz_ctx *c, const hz_params *p) {
    cand_t b = { 0, 0, -1, 0 };
    uint32_t maxlen = n - pos < LZ_MAX_LEN ? (uint32_t)(n - pos) : LZ_MAX_LEN;
    for (int r = 0; r < LZ_NREP; r++) {
        if (c->rep[r] >= pos) continue;
        uint32_t l = mf_match_len(in + pos, in + pos - 1 - c->rep[r], maxlen);
        if (l < LZ_MIN_LEN) continue;
        int g = 4 * (int)l - (r ? 3 : 1);
        if (g > b.gain) { b.len = l; b.dist = 0; b.rep = r; b.gain = g; }
    }
    if (b.len < (uint32_t)p->nice_len) {
        uint32_t d, l = mf_find(mf, pos, maxlen, &d);
        if (l) {
            int g = 4 * (int)l - ilog2u(d);
            if (g >= 4 && g > b.gain) { b.len = l; b.dist = d; b.rep = -1; b.gain = g; }
        }
    }
    return b;
}

int lz_compress(const uint8_t *in, size_t n, const hz_params *p, uint8_t **out, size_t *out_n) {
    *out = NULL; *out_n = 0;
    if (n == 0) return 0;
    lz_ctx c;
    if (ctx_init(&c, p) < 0) return -1;
    mf *mf = mf_new(in, n, p);
    if (!mf) { free(c.m); return -1; }
    rc_enc e;
    rc_enc_init(&e);
    rc_enc_put(&e, (uint8_t)(p->lc | (p->lp << 4))); /* model parameters travel in the stream */
    rc_enc_put(&e, (uint8_t)p->pb);

    size_t pos = 0;
    while (pos < n) {
        cand_t cur = find_best(in, n, pos, mf, &c, p);
        if (cur.len == 0) { put_lit(&e, &c, in, pos); pos++; continue; }
        while (cur.len < (uint32_t)p->lazy_max && pos + 1 < n) {
            cand_t nx = find_best(in, n, pos + 1, mf, &c, p);
            if (nx.len && nx.gain > cur.gain + 4) {
                put_lit(&e, &c, in, pos); pos++; cur = nx;
            } else break;
        }
        if (cur.rep >= 0) put_rep(&e, &c, pos, cur.rep, cur.len);
        else put_match(&e, &c, pos, cur.dist - 1, cur.len);
        pos += cur.len;
        mf_skip(mf, pos);
    }
    rc_enc_flush(&e);
    mf_free(mf);
    free(c.m);
    if (e.err) { free(e.buf); return -1; }
    *out = e.buf; *out_n = e.len;
    return 0;
}

/* ---- decoder ---- */
static inline uint32_t dec_len(rc_dec *d, len_model *lm, unsigned pctx) {
    if (!rc_dec_bit(d, &lm->choice)) return rc_dec_tree(d, lm->low[pctx], 3);
    if (!rc_dec_bit(d, &lm->choice2)) return 8 + rc_dec_tree(d, lm->mid[pctx], 3);
    return 16 + rc_dec_tree(d, lm->high, 8);
}

static inline uint32_t dec_dist(rc_dec *d, lz_model *m, uint32_t len) {
    uint32_t slot = rc_dec_tree(d, m->dist_slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3], 6);
    if (slot < 4) return slot;
    int nb = (int)(slot >> 1) - 1;
    uint32_t base = (2u | (slot & 1)) << nb, rem;
    if (slot < LZ_SPEC_SLOTS) {
        rem = rc_dec_rtree(d, m->dist_spec[slot], nb);
    } else {
        rem = rc_dec_direct(d, nb - LZ_ALIGN_BITS) << LZ_ALIGN_BITS;
        rem |= rc_dec_rtree(d, m->dist_align, LZ_ALIGN_BITS);
    }
    return base + rem;
}

int lz_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n, const hz_params *p) {
    if (out_n == 0) return 0;
    (void)p;
    if (in_n < 2) return -1;
    hz_params sp = hz_params_default();
    sp.lc = in[0] & 15; sp.lp = in[0] >> 4; sp.pb = in[1];
    lz_ctx c;
    if (ctx_init(&c, &sp) < 0) return -1;
    lz_model *m = c.m;
    rc_dec d;
    int rc = -1;
    if (rc_dec_init(&d, in + 2, in_n - 2) < 0) goto done;

    size_t pos = 0;
    while (pos < out_n) {
        unsigned pctx = (unsigned)pos & c.pmask;
        if (!rc_dec_bit(&d, &m->is_match[c.st][pctx])) {
            unsigned prev = pos ? out[pos - 1] : 0;
            prob_t *probs = m->lit[lit_ctx(&c, pos, prev)];
            if (c.st % 3 != K_LIT) out[pos] = (uint8_t)dec_matched_lit(&d, probs, out[pos - c.rep[0] - 1]);
            else out[pos] = (uint8_t)rc_dec_tree(&d, probs, 8);
            pos++;
            hist_push(&c, K_LIT);
        } else {
            uint32_t len, dist;
            if (rc_dec_bit(&d, &m->is_rep[c.st])) {
                int r = 0;
                if (rc_dec_bit(&d, &m->rep_sel[c.st][0])) {
                    r = 1;
                    if (rc_dec_bit(&d, &m->rep_sel[c.st][1])) r = 2 + (int)rc_dec_bit(&d, &m->rep_sel[c.st][2]);
                }
                len = LZ_MIN_LEN + dec_len(&d, &m->rep_len, pctx);
                dist = c.rep[r];
                rep_touch(&c, r);
                hist_push(&c, K_REP);
            } else {
                len = LZ_MIN_LEN + dec_len(&d, &m->len, pctx);
                dist = dec_dist(&d, m, len);
                rep_push(&c, dist);
                hist_push(&c, K_MATCH);
            }
            if (d.err) goto done;
            if (dist >= pos || len > out_n - pos) goto done; /* distance beyond output / overrun */
            uint8_t *dst = out + pos;
            const uint8_t *src = dst - dist - 1;
            if (dist + 1 >= len) memcpy(dst, src, len);
            else for (uint32_t i = 0; i < len; i++) dst[i] = src[i];
            pos += len;
        }
        if (d.err) goto done;
    }
    rc = 0;
done:
    free(c.m);
    return rc;
}
