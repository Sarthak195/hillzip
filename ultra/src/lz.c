/* lz.c: LZ77 symbol model (literal / match / rep0-3) over the range coder, optimal-parse encoder, bounds-checked decoder. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "hz.h"
#include "mf.h"
#include "rc.h"
#include "litctx.h"
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#define LZ_NSTATE 27 /* last three symbol kinds */
#define LZ_NREP 4
#define LZ_MIN_LEN 2
#define LZ_MAX_LEN MF_MAX_LEN /* 273 = 2 + 8 + 8 + 256 - 1 */
#define LZ_LC_MAX 8
#define LZ_LP_MAX 4
#define LZ_LIT_BITS 8 /* lc + lp <= 8 */
#define LZ_LIT_SIZE 0x300 /* plain tree (0x100) + two matched-bit trees */
#define LZ_PB_MAX 4
#define LZ_SLOTS 64
#define LZ_SPEC_SLOTS 14 /* slots < 14 code all footer bits with a reverse bit-tree */
#define LZ_ALIGN_BITS 4
#define LIT_MARGIN 0.995
#define LZ_HDR (3 + RC_NGROUP) /* [lc|lp][pb, bit 7: stored pieces][lit_mode][ladder per group] */

enum { K_LIT = 0, K_MATCH = 1, K_REP = 2 };

hz_params hz_params_default(void) {
    hz_params p = {
        .lc = 5, .lp = 2, .pb = 2, .lit_mode = LC_MODE_PLAIN,
        .chain_depth = 512, .nice_len = 273,
        .hash_bits = 22, .window_log = 26, .no_litctx = 0,
        .sh = { 0, 0, 0, 0 }, .tune = 0,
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
    prob_t rep0_long[LZ_NSTATE][1 << LZ_PB_MAX]; /* rep0: 0 = one-byte short rep, 1 = a match of 2 or more */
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
    litctx lt;
    unsigned pmask;
    uint8_t sh[RC_NGROUP][1 << RC_CB]; /* adaptation ladder per model group */
} lz_ctx;

static int ctx_init(lz_ctx *c, const hz_params *p) {
    if (p->lc < 0 || p->lc > LZ_LC_MAX || p->lp < 0 || p->lp > LZ_LP_MAX || p->lit_mode < 0 ||
        p->pb < 0 || p->pb > LZ_PB_MAX || litctx_build(&c->lt, (unsigned)p->lit_mode, (unsigned)p->lc, (unsigned)p->lp) < 0) return -1;
    for (int g = 0; g < RC_NGROUP; g++) if (p->sh[g] >= RC_NCAND) return -1;
    c->m = (lz_model *)malloc(sizeof(lz_model));
    if (!c->m) return -1;
    prob_t *a = (prob_t *)c->m;
    for (size_t i = 0; i < sizeof(lz_model) / sizeof(prob_t); i++) a[i] = RC_PROB_INIT;
    c->st = 0;
    for (int i = 0; i < LZ_NREP; i++) c->rep[i] = 0;
    c->pmask = (1u << p->pb) - 1;
    for (int g = 0; g < RC_NGROUP; g++) memcpy(c->sh[g], rc_shcand[p->sh[g]], sizeof c->sh[g]);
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
        rc_enc_bit(e, RG_LEN, &lm->choice, 0);
        rc_enc_tree(e, RG_LEN, lm->low[pctx], 3, l);
    } else if (l < 16) {
        rc_enc_bit(e, RG_LEN, &lm->choice, 1); rc_enc_bit(e, RG_LEN, &lm->choice2, 0);
        rc_enc_tree(e, RG_LEN, lm->mid[pctx], 3, l - 8);
    } else {
        rc_enc_bit(e, RG_LEN, &lm->choice, 1); rc_enc_bit(e, RG_LEN, &lm->choice2, 1);
        rc_enc_tree(e, RG_LEN, lm->high, 8, l - 16);
    }
}

static void enc_dist(rc_enc *e, lz_model *m, uint32_t d, uint32_t len) {
    uint32_t slot = dist_slot_of(d);
    rc_enc_tree(e, RG_DIST, m->dist_slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3], 6, slot);
    if (slot >= 4) {
        int nb = (int)(slot >> 1) - 1;
        uint32_t rem = d - ((2u | (slot & 1)) << nb);
        if (slot < LZ_SPEC_SLOTS) {
            rc_enc_rtree(e, RG_DIST, m->dist_spec[slot], nb, rem);
        } else {
            rc_enc_direct(e, rem >> LZ_ALIGN_BITS, nb - LZ_ALIGN_BITS);
            rc_enc_rtree(e, RG_DIST, m->dist_align, LZ_ALIGN_BITS, rem & ((1u << LZ_ALIGN_BITS) - 1));
        }
    }
}

/* literal context of the bytes before pos (see litctx.h) */
static inline unsigned lit_ctx(const lz_ctx *c, size_t pos, const uint8_t *buf) {
    return litctx_get(&c->lt, pos, pos ? buf[pos - 1] : 0, pos > 1 ? buf[pos - 2] : 0);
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
        rc_enc_bit(e, RG_LIT, &probs[offs + mbit + m], bit);
        m = (m << 1) | bit;
        offs &= bit ? mbit : ~mbit;
    }
}

static inline uint32_t dec_matched_lit(rc_dec *d, prob_t *probs, unsigned mb, const uint8_t *sh) {
    unsigned m = 1, offs = 0x100;
    do {
        mb <<= 1;
        unsigned mbit = mb & offs;
        unsigned bit = rc_dec_bit(d, &probs[offs + mbit + m], sh);
        m = (m << 1) | bit;
        offs &= bit ? mbit : ~mbit;
    } while (m < 0x100);
    return m & 0xFF;
}

static void put_lit(rc_enc *e, lz_ctx *c, const uint8_t *in, size_t pos) {
    lz_model *m = c->m;
    rc_enc_bit(e, RG_FLAG, &m->is_match[c->st][pos & c->pmask], 0);
    prob_t *probs = m->lit[lit_ctx(c, pos, in)];
    if (c->st % 3 != K_LIT) enc_matched_lit(e, probs, in[pos], in[pos - c->rep[0] - 1]);
    else rc_enc_tree(e, RG_LIT, probs, 8, in[pos]);
    hist_push(c, K_LIT);
}

static void put_match(rc_enc *e, lz_ctx *c, size_t pos, uint32_t d, uint32_t len) {
    lz_model *m = c->m;
    unsigned pctx = (unsigned)pos & c->pmask;
    rc_enc_bit(e, RG_FLAG, &m->is_match[c->st][pctx], 1);
    rc_enc_bit(e, RG_FLAG, &m->is_rep[c->st], 0);
    enc_len(e, &m->len, len - LZ_MIN_LEN, pctx);
    enc_dist(e, m, d, len);
    rep_push(c, d);
    hist_push(c, K_MATCH);
}

static void put_rep(rc_enc *e, lz_ctx *c, size_t pos, int r, uint32_t len) {
    lz_model *m = c->m;
    unsigned pctx = (unsigned)pos & c->pmask;
    rc_enc_bit(e, RG_FLAG, &m->is_match[c->st][pctx], 1);
    rc_enc_bit(e, RG_FLAG, &m->is_rep[c->st], 1);
    rc_enc_bit(e, RG_FLAG, &m->rep_sel[c->st][0], r > 0);
    if (r > 0) {
        rc_enc_bit(e, RG_FLAG, &m->rep_sel[c->st][1], r > 1);
        if (r > 1) rc_enc_bit(e, RG_FLAG, &m->rep_sel[c->st][2], r > 2);
    } else {
        rc_enc_bit(e, RG_FLAG, &m->rep0_long[c->st][pctx], len > 1);
    }
    if (len > 1) enc_len(e, &m->rep_len, len - LZ_MIN_LEN, pctx);
    rep_touch(c, r);
    hist_push(c, K_REP);
}

/* ---- price model (encoder only): bit costs in 1/64 bit from the live probabilities ---- */
#define PRICE_UNIT 64
#define OPT_N 4096 /* parse window: nodes per optimum block */
#define PRICE_INF 0x0FFFFFFFu

#define PRICE_BITS 12
#define PRICE_ONE (1u << PRICE_BITS)
static uint16_t g_price[PRICE_ONE + 1]; /* cost of an event with probability p / 4096 */

static void price_init(void) {
    rc_cost_init();
    if (g_price[1]) return;
    for (unsigned p = 1; p <= PRICE_ONE; p++) g_price[p] = (uint16_t)(-log2((double)p / PRICE_ONE) * PRICE_UNIT + 0.5);
    g_price[0] = g_price[1];
}

static inline uint32_t pbit(prob_t e, unsigned bit) {
    uint32_t p = e >> (RC_PROB_BITS - PRICE_BITS);
    return g_price[bit ? PRICE_ONE - p : p];
}

static uint32_t ptree(const prob_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1, c = 0;
    for (int i = nbits - 1; i >= 0; i--) { unsigned b = (sym >> i) & 1; c += pbit(probs[m], b); m = (m << 1) | b; }
    return c;
}

static uint32_t prtree(const prob_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1, c = 0;
    for (int i = 0; i < nbits; i++) { unsigned b = sym & 1; sym >>= 1; c += pbit(probs[m], b); m = (m << 1) | b; }
    return c;
}

#define NLEN (LZ_MAX_LEN - LZ_MIN_LEN + 1)

typedef struct {
    uint16_t len[2][1 << LZ_PB_MAX][NLEN]; /* [0] new match, [1] rep match; index = len - 2 */
    uint16_t slot[4][LZ_SLOTS];
    uint16_t spec[LZ_SPEC_SLOTS][32];      /* footer cost by remainder, slots < 14 */
    uint16_t align[1 << LZ_ALIGN_BITS];
} prices;

static void build_len_prices(uint16_t (*dst)[NLEN], const len_model *lm, unsigned npctx) {
    uint16_t hi[256];
    for (uint32_t i = 0; i < 256; i++) hi[i] = (uint16_t)(pbit(lm->choice, 1) + pbit(lm->choice2, 1) + ptree(lm->high, 8, i));
    for (unsigned pc = 0; pc < npctx; pc++) {
        for (uint32_t l = 0; l < 8; l++) dst[pc][l] = (uint16_t)(pbit(lm->choice, 0) + ptree(lm->low[pc], 3, l));
        for (uint32_t l = 0; l < 8; l++) dst[pc][8 + l] = (uint16_t)(pbit(lm->choice, 1) + pbit(lm->choice2, 0) + ptree(lm->mid[pc], 3, l));
        memcpy(&dst[pc][16], hi, sizeof hi);
    }
}

static void build_prices(prices *pr, const lz_model *m, unsigned npctx) {
    build_len_prices(pr->len[0], &m->len, npctx);
    build_len_prices(pr->len[1], &m->rep_len, npctx);
    for (int lc = 0; lc < 4; lc++)
        for (uint32_t s = 0; s < LZ_SLOTS; s++) pr->slot[lc][s] = (uint16_t)ptree(m->dist_slot[lc], 6, s);
    for (uint32_t s = 4; s < LZ_SPEC_SLOTS; s++) {
        int nb = (int)(s >> 1) - 1;
        for (uint32_t r = 0; r < (1u << nb); r++) pr->spec[s][r] = (uint16_t)prtree(m->dist_spec[s], nb, r);
    }
    for (uint32_t r = 0; r < (1u << LZ_ALIGN_BITS); r++) pr->align[r] = (uint16_t)prtree(m->dist_align, LZ_ALIGN_BITS, r);
}

/* footer cost of a zero-based distance (everything after the slot) */
static inline uint32_t dist_foot_price(const prices *pr, uint32_t d, uint32_t slot) {
    if (slot < 4) return 0;
    int nb = (int)(slot >> 1) - 1;
    uint32_t rem = d - ((2u | (slot & 1)) << nb);
    if (slot < LZ_SPEC_SLOTS) return pr->spec[slot][rem];
    return (uint32_t)(nb - LZ_ALIGN_BITS) * PRICE_UNIT + pr->align[rem & ((1u << LZ_ALIGN_BITS) - 1)];
}

static uint32_t lit_price(const lz_model *m, unsigned ctx, unsigned byte) {
    const prob_t *pr = m->lit[ctx];
    uint32_t mm = 1, c = 0;
    for (int i = 7; i >= 0; i--) { unsigned b = (byte >> i) & 1; c += pbit(pr[mm], b); mm = (mm << 1) | b; }
    return c;
}

/* price of a literal coded as a matched literal against match byte mb */
static uint32_t mlit_price(const lz_model *m, unsigned ctx, unsigned byte, unsigned mb) {
    const prob_t *pr = m->lit[ctx];
    uint32_t mm = 1, c = 0, offs = 0x100;
    for (int i = 7; i >= 0; i--) {
        unsigned b = (byte >> i) & 1;
        mb <<= 1;
        unsigned mbit = mb & offs;
        c += pbit(pr[offs + mbit + mm], b);
        mm = (mm << 1) | b;
        offs &= b ? mbit : ~mbit;
    }
    return c;
}


/* ---- per-file literal context choice (encoder only) ----
 * Every candidate context function codes the same sample of the input as plain bytes under the real
 * adaptive bit model; the cheapest wins, and the default is kept unless the gain clears a margin. */
typedef struct { uint8_t mode, lc, lp; } lit_cand;
static const lit_cand lit_cands[] = {
    { LC_MODE_PLAIN, 5, 2 }, /* default, must be first */
    { LC_MODE_PLAIN, 3, 0 }, { LC_MODE_PLAIN, 4, 0 }, { LC_MODE_PLAIN, 4, 1 }, { LC_MODE_PLAIN, 6, 0 }, { LC_MODE_PLAIN, 8, 0 },
    { LC_MODE_UTF8, 0, 0 }, { LC_MODE_SIGNED, 0, 0 }, { LC_MODE_SIGNED, 0, 2 }, { LC_MODE_HI2, 0, 0 }, { LC_MODE_MIX, 0, 0 },
    { LC_MODE_MIX, 0, 1 },
};
#define LIT_SAMPLE_CHUNK 65536
#define LIT_SAMPLE_CHUNKS 12

/* Sample positions that a greedy match finder would leave as literals (bytes inside a repeat of 5 or more
 * bytes are skipped: they are not coded under a literal context). Returns the number of positions. */
static size_t lit_sample_positions(const uint8_t *in, size_t n, uint32_t *pos_out) {
    uint32_t *tab = (uint32_t *)calloc(1 << 16, sizeof *tab);
    if (!tab) return 0;
    size_t nch = n / LIT_SAMPLE_CHUNK;
    if (nch > LIT_SAMPLE_CHUNKS) nch = LIT_SAMPLE_CHUNKS;
    if (nch == 0) nch = 1;
    size_t cnt = 0;
    for (size_t ch = 0; ch < nch; ch++) {
        size_t beg = nch > 1 ? (n - LIT_SAMPLE_CHUNK) / (nch - 1) * ch : 0;
        size_t end = beg + LIT_SAMPLE_CHUNK < n ? beg + LIT_SAMPLE_CHUNK : n;
        for (size_t pos = beg; pos < end;) {
            size_t len = 0;
            if (pos + 8 <= end) {
                uint32_t w; memcpy(&w, in + pos, 4);
                uint32_t h = (w * 2654435761u) >> 16;
                uint32_t cand = tab[h];
                tab[h] = (uint32_t)pos + 1;
                if (cand && cand - 1 < pos) {
                    const uint8_t *a = in + cand - 1, *b = in + pos;
                    while (len < 273 && pos + len < end && a[len] == b[len]) len++;
                }
            }
            if (len >= 5) pos += len;
            else pos_out[cnt++] = (uint32_t)pos++;
        }
    }
    free(tab);
    return cnt;
}

static uint64_t lit_sample_cost(const lit_cand *k, const uint8_t *in, const uint32_t *lp, size_t nl, prob_t *probs, const uint8_t *sh) {
    litctx t;
    if (litctx_build(&t, k->mode, k->lc, k->lp) < 0) return UINT64_MAX;
    for (size_t i = 0; i < (size_t)1 << LZ_LIT_BITS << 8; i++) probs[i] = RC_PROB_INIT;
    uint64_t cost = 0;
    for (size_t j = 0; j < nl; j++) {
        size_t pos = lp[j];
        prob_t *pr = probs + ((size_t)litctx_get(&t, pos, pos ? in[pos - 1] : 0, pos > 1 ? in[pos - 2] : 0) << 8);
        unsigned sym = in[pos], m = 1;
        for (int i = 7; i >= 0; i--) {
            unsigned b = (sym >> i) & 1;
            cost += pbit(pr[m], b);
            pr[m] = (prob_t)rc_upd(pr[m], b ? RC_T1 : RC_T0, sh);
            m = (m << 1) | b;
        }
    }
    return cost;
}

static void choose_litctx(hz_params *p, const uint8_t *in, size_t n) {
    prob_t *probs = (prob_t *)malloc(sizeof(prob_t) << (LZ_LIT_BITS + 8));
    uint32_t *lpos = (uint32_t *)malloc((size_t)LIT_SAMPLE_CHUNK * LIT_SAMPLE_CHUNKS * sizeof *lpos);
    size_t nl = lpos ? lit_sample_positions(in, n, lpos) : 0;
    if (!probs || !nl) { free(probs); free(lpos); return; }
    const size_t nc = sizeof lit_cands / sizeof lit_cands[0];
    const uint8_t *sh = rc_shcand[p->sh[RG_LIT] < RC_NCAND ? p->sh[RG_LIT] : 0];
    /* the incoming setting (default, or the per-file tuned lc/lp) is the baseline every menu entry must beat */
    const lit_cand cur = { (uint8_t)p->lit_mode, (uint8_t)p->lc, (uint8_t)p->lp };
    uint64_t base = lit_sample_cost(&cur, in, lpos, nl, probs, sh), best = base;
    size_t bi = nc;
    for (size_t i = 0; i < nc; i++) {
        uint64_t c = lit_sample_cost(&lit_cands[i], in, lpos, nl, probs, sh);
        if (c < best) { best = c; bi = i; }
    }
    if (bi < nc && (double)best < (double)base * LIT_MARGIN) {
        p->lit_mode = lit_cands[bi].mode; p->lc = lit_cands[bi].lc; p->lp = lit_cands[bi].lp;
    }
    free(probs); free(lpos);
}

/* ---- optimum parser: forward DP over a window, LZMA style ---- */
/* The nodes are kept as three parallel arrays so a run of them can be relaxed with vector ops:
 * oprice = cheapest cost to reach the node, oprev = node its last symbol starts from,
 * oback = -1 literal, 0..3 rep slot, 4 + zero-based distance for a new match. */

#define OPT_CAP (OPT_N + LZ_MAX_LEN + 8)

/* Relax nodes cur + lo .. cur + hi with price pp(l) = base + lpz[l - LZ_MIN_LEN] (strictly cheaper wins). */
static inline void relax_run(uint32_t *price, int32_t *prev, int32_t *back, const uint16_t *lpz, uint32_t base,
                             uint32_t lo, uint32_t hi, uint32_t cur, int32_t bk) {
    uint32_t l = lo;
#if defined(__ARM_NEON)
    const uint32x4_t vb = vdupq_n_u32(base);
    const int32x4_t vcur = vdupq_n_s32((int32_t)cur), vbk = vdupq_n_s32(bk);
    for (; l + 3 <= hi; l += 4) {
        uint32x4_t pp = vaddq_u32(vb, vmovl_u16(vld1_u16(lpz + (l - LZ_MIN_LEN))));
        uint32x4_t old = vld1q_u32(price + cur + l);
        uint32x4_t lt = vcltq_u32(pp, old);
        vst1q_u32(price + cur + l, vbslq_u32(lt, pp, old));
        vst1q_s32(prev + cur + l, vbslq_s32(lt, vcur, vld1q_s32(prev + cur + l)));
        vst1q_s32(back + cur + l, vbslq_s32(lt, vbk, vld1q_s32(back + cur + l)));
    }
#endif
    for (; l <= hi; l++) {
        uint32_t pp = base + lpz[l - LZ_MIN_LEN];
        if (pp < price[cur + l]) { price[cur + l] = pp; prev[cur + l] = (int32_t)cur; back[cur + l] = bk; }
    }
}

/* ---- stored chunks ----
 * The encoder codes every chunk of about LZ_CHUNK bytes tentatively (model, rep state and range coder are
 * snapshotted first) and rolls the chunk back when coding would not save a margin: those bytes are then
 * emitted raw. Stored bytes still feed the match finder, so later data can match into them.
 * Without a stored chunk the stream is just [lc|lp][pb][lit_mode][4 ladder bytes][range coder bytes]. With one, bit 7 of the pb
 * byte is set and the body is a list of pieces: varint n (bytes decoded by this piece's range coder),
 * varint rc_len, varint raw_len, rc_len coder bytes, raw_len raw bytes. Model and rep state carry
 * across pieces; only the range coder restarts. */
#define LZ_CHUNK (64u << 10)

typedef struct { uint8_t *b; size_t n, cap; int err; } obuf;

static void ob_put(obuf *o, const uint8_t *p, size_t k) {
    if (o->err) return;
    if (k > o->cap - o->n) {
        size_t nc = o->cap ? o->cap : 4096;
        while (nc < o->n + k) nc *= 2;
        uint8_t *nb = (uint8_t *)realloc(o->b, nc);
        if (!nb) { o->err = 1; return; }
        o->b = nb; o->cap = nc;
    }
    if (k) memcpy(o->b + o->n, p, k);
    o->n += k;
}

static void ob_varint(obuf *o, uint64_t v) {
    uint8_t t[10];
    int k = 0;
    while (v >= 0x80) { t[k++] = (uint8_t)(v | 0x80); v >>= 7; }
    t[k++] = (uint8_t)v;
    ob_put(o, t, (size_t)k);
}

typedef struct {
    lz_model *snap; rc_enc esnap; unsigned st; uint32_t rep[LZ_NREP];
    size_t t_start, t_end; int trial;
    size_t piece_start;                 /* first byte of the current coded piece */
    int pend, used;                     /* a closed piece with its raw run awaits writing; any raw run ever */
    size_t run_start, run_end, hold_delta, hold_n;
    uint8_t *hold;
    obuf ob;
} stor_t;

static void stor_commit(stor_t *S, const uint8_t *in) {
    if (!S->pend) return;
    ob_varint(&S->ob, S->hold_delta); ob_varint(&S->ob, S->hold_n); ob_varint(&S->ob, S->run_end - S->run_start);
    ob_put(&S->ob, S->hold, S->hold_n);
    ob_put(&S->ob, in + S->run_start, S->run_end - S->run_start);
    free(S->hold); S->hold = NULL; S->pend = 0;
}

static void stor_begin(stor_t *S, const lz_ctx *c, const rc_enc *e, size_t pos, size_t n) {
    memcpy(S->snap, c->m, sizeof(lz_model));
    S->esnap = *e; S->st = c->st; memcpy(S->rep, c->rep, sizeof S->rep);
    S->t_start = pos; S->t_end = n - pos > LZ_CHUNK ? pos + LZ_CHUNK : n; S->trial = 1;
}

/* The tentative chunk ends at pos: keep its coding, or roll back and store it raw. Returns 1 when stored. */
static int stor_end(stor_t *S, lz_ctx *c, rc_enc *e, const uint8_t *in, size_t pos) {
    size_t raw = pos - S->t_start;
    size_t coded = (e->len - S->esnap.len) + (size_t)e->cache_size + 4;
    S->trial = 0;
    /* store only when coding clearly expands the chunk (random data costs about 1.5% in an untrained model):
     * a rolled-back chunk teaches the model nothing, which costs the chunks after it more than a small saving gains */
    if (coded < raw + raw / 80) return 0;
    memcpy(c->m, S->snap, sizeof(lz_model));
    c->st = S->st; memcpy(c->rep, S->rep, sizeof c->rep);
    e->low = S->esnap.low; e->range = S->esnap.range; e->cache = S->esnap.cache; e->cache_size = S->esnap.cache_size; e->len = S->esnap.len;
    S->used = 1;
    if (S->pend && S->piece_start == S->t_start) { S->run_end = pos; }
    else {
        stor_commit(S, in);
        if (S->t_start > S->piece_start) { rc_enc_flush(e); S->hold = e->buf; S->hold_n = e->len; }
        else { free(e->buf); S->hold = NULL; S->hold_n = 0; }
        S->hold_delta = S->t_start - S->piece_start;
        S->pend = 1; S->run_start = S->t_start; S->run_end = pos;
        rc_enc_init(e);
        for (int g = 0; g < RC_NGROUP; g++) memcpy(e->sh[g], c->sh[g], sizeof e->sh[g]);
    }
    S->piece_start = pos;
    return 1;
}


typedef struct { uint32_t pos, len; int32_t bk; } lz_tok; /* bk as in the parser: -1 literal, 0..3 rep slot, 4 + distance */
typedef struct { lz_tok *t; size_t n, cap; int err; } lz_toks;

static size_t g_lits, g_matches; /* token counts of the last lz_encode */
void lz_last_counts(size_t *lits, size_t *matches) { *lits = g_lits; *matches = g_matches; }

static int lz_encode(const uint8_t *in, size_t n, const hz_params *p, uint8_t **out, size_t *out_n, lz_toks *rec) {
    *out = NULL; *out_n = 0; g_lits = g_matches = 0;
    if (n == 0) return 0;
    if (n >= 0xFFFFFFF0u) return -1; /* match finder positions are 32-bit */
    price_init();
    lz_ctx c;
    if (ctx_init(&c, p) < 0) return -1;
    /* parse from a huge-page copy of the input: the match finder reads it at random */
    uint8_t *copy = (uint8_t *)mf_big_alloc(n + MF_PAD);
    if (!copy) { free(c.m); return -1; }
    memcpy(copy, in, n);
    memset(copy + n, 0, MF_PAD);
    in = copy;
    mf *mf = mf_new(in, n, p);
    prices *pr = (prices *)malloc(sizeof *pr);
    uint32_t *oprice = (uint32_t *)calloc(OPT_CAP + 8, sizeof *oprice);
    int32_t *oprev = (int32_t *)calloc(OPT_CAP + 8, sizeof *oprev), *oback = (int32_t *)calloc(OPT_CAP + 8, sizeof *oback);
    uint8_t *ost = (uint8_t *)malloc(OPT_CAP);
    uint32_t (*orep)[LZ_NREP] = (uint32_t (*)[LZ_NREP])malloc(OPT_CAP * sizeof *orep);
    uint32_t *stk_len = (uint32_t *)malloc(OPT_CAP * sizeof *stk_len);
    int32_t *stk_back = (int32_t *)malloc(OPT_CAP * sizeof *stk_back);
    rc_enc e;
    rc_enc_init(&e);
    for (int g = 0; g < RC_NGROUP; g++) memcpy(e.sh[g], c.sh[g], sizeof e.sh[g]);
    stor_t S;
    memset(&S, 0, sizeof S);
    S.snap = (lz_model *)malloc(sizeof(lz_model));
    if (!S.snap) goto fail;
    if (!mf || !pr || !oprice || !oprev || !oback || !ost || !orep || !stk_len || !stk_back) goto fail;

    const lz_model *model = c.m;
    const uint32_t nice = (uint32_t)p->nice_len;
    const unsigned npctx = c.pmask + 1;
    size_t pos = 0, last_refresh = 0;
    build_prices(pr, model, npctx);
    while (pos < n) {
        if (pos >= S.t_end) {
            if (S.trial && stor_end(&S, &c, &e, in, pos)) { build_prices(pr, model, npctx); last_refresh = pos; }
            stor_begin(&S, &c, &e, pos, n);
        }
        if (pos - last_refresh >= 512) { build_prices(pr, model, npctx); last_refresh = pos; }
        uint32_t cur = 0, lenend = 0, end;
        oprice[0] = 0;
        ost[0] = (uint8_t)c.st;
        memcpy(orep[0], c.rep, sizeof c.rep);
        for (;;) {
            const size_t ap = pos + cur;
            const uint32_t avail = (uint32_t)(n - ap < LZ_MAX_LEN ? n - ap : LZ_MAX_LEN);
            if (cur > 0) { /* derive this node's state from its predecessor */
                uint32_t pv = (uint32_t)oprev[cur];
                int32_t bk = oback[cur];
                memcpy(orep[cur], orep[pv], sizeof orep[0]);
                unsigned kind;
                if (bk < 0) kind = K_LIT;
                else if (bk < LZ_NREP) {
                    uint32_t v = orep[cur][bk];
                    for (int i = bk; i > 0; i--) orep[cur][i] = orep[cur][i - 1];
                    orep[cur][0] = v; kind = K_REP;
                } else {
                    for (int i = LZ_NREP - 1; i > 0; i--) orep[cur][i] = orep[cur][i - 1];
                    orep[cur][0] = (uint32_t)(bk - LZ_NREP); kind = K_MATCH;
                }
                ost[cur] = (uint8_t)((ost[pv] % 9) * 3 + kind);
            }
            const unsigned st = ost[cur], pctx = (unsigned)ap & c.pmask;
            const uint32_t *reps = orep[cur];
            const uint32_t base = oprice[cur];

            uint32_t nm;
            const mf_match *mm = mf_find(mf, ap, &nm);
            uint32_t mainlen = nm ? mm[nm - 1].len : 0;
            uint32_t rl[LZ_NREP], rbest = 0;
            int rbi = 0, short_ok = 0;
            for (int r = 0; r < LZ_NREP; r++) {
                rl[r] = 0;
                if (reps[r] >= ap) continue;
                uint32_t l = mf_match_len(in + ap, in + ap - 1 - reps[r], avail);
                if (r == 0 && l >= 1) short_ok = 1;
                if (l < LZ_MIN_LEN) continue;
                rl[r] = l;
                if (l > rbest) { rbest = l; rbi = r; }
            }
            const uint32_t pm1 = pbit(model->is_match[st][pctx], 1);
            if (rbest >= nice || mainlen >= nice) {
                uint32_t len, price; int32_t bk;
                if (rbest >= nice) {
                    len = rbest; bk = rbi;
                    price = base + pm1 + pbit(model->is_rep[st], 1) + pbit(model->rep_sel[st][0], rbi > 0)
                          + (rbi > 0 ? pbit(model->rep_sel[st][1], rbi > 1) : 0)
                          + (rbi > 1 ? pbit(model->rep_sel[st][2], rbi > 2) : 0) + (rbi == 0 ? pbit(model->rep0_long[st][pctx], 1) : 0)
                          + pr->len[1][pctx][len - LZ_MIN_LEN];
                } else {
                    len = mainlen; bk = LZ_NREP + (int32_t)mm[nm - 1].dist - 1;
                    uint32_t d0 = mm[nm - 1].dist - 1, slot = dist_slot_of(d0);
                    price = base + pm1 + pbit(model->is_rep[st], 0) + pr->len[0][pctx][len - LZ_MIN_LEN]
                          + pr->slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3][slot] + dist_foot_price(pr, d0, slot);
                }
                oprice[cur + len] = price; oprev[cur + len] = (int32_t)cur; oback[cur + len] = bk;
                end = cur + len;
                mf_skip(mf, pos + end);
                break;
            }
            /* make sure node cur+1 exists, then relax it with a literal */
            uint32_t reach = cur + 1;
            if (mainlen > reach - cur) reach = cur + mainlen;
            if (rbest > reach - cur) reach = cur + rbest;
            while (lenend < reach) oprice[++lenend] = PRICE_INF;
            {
                const unsigned lctx = lit_ctx(&c, ap, in);
                uint32_t lp = base + pbit(model->is_match[st][pctx], 0)
                            + (st % 3 != K_LIT ? mlit_price(model, lctx, in[ap], in[ap - reps[0] - 1])
                                               : lit_price(model, lctx, in[ap]));
                if (lp < oprice[cur + 1]) { oprice[cur + 1] = lp; oprev[cur + 1] = (int32_t)cur; oback[cur + 1] = -1; }
            }
            if (short_ok) { /* one-byte rep0 */
                uint32_t sp = base + pm1 + pbit(model->is_rep[st], 1) + pbit(model->rep_sel[st][0], 0) + pbit(model->rep0_long[st][pctx], 0);
                if (sp < oprice[cur + 1]) { oprice[cur + 1] = sp; oprev[cur + 1] = (int32_t)cur; oback[cur + 1] = 0; }
            }
            if (rbest >= LZ_MIN_LEN) {
                const uint32_t rb = base + pm1 + pbit(model->is_rep[st], 1);
                for (int r = 0; r < LZ_NREP; r++) {
                    if (!rl[r]) continue;
                    uint32_t bp = rb + pbit(model->rep_sel[st][0], r > 0) + (r == 0 ? pbit(model->rep0_long[st][pctx], 1) : 0)
                                + (r > 0 ? pbit(model->rep_sel[st][1], r > 1) : 0) + (r > 1 ? pbit(model->rep_sel[st][2], r > 2) : 0);
                    const uint16_t *lpz = pr->len[1][pctx];
                    relax_run(oprice, oprev, oback, lpz, bp, LZ_MIN_LEN, rl[r], cur, r);
                }
            }
            if (nm) {
                const uint32_t mb = base + pm1 + pbit(model->is_rep[st], 0);
                const uint16_t *lpz = pr->len[0][pctx];
                uint32_t l = LZ_MIN_LEN;
                for (uint32_t k = 0; k < nm; k++) {
                    uint32_t d0 = mm[k].dist - 1, slot = dist_slot_of(d0);
                    uint32_t foot = dist_foot_price(pr, d0, slot);
                    uint32_t dp[4];
                    for (int q = 0; q < 4; q++) dp[q] = mb + foot + pr->slot[q][slot];
                    int32_t bk = LZ_NREP + (int32_t)d0;
                    for (; l <= mm[k].len && l < LZ_MIN_LEN + 3; l++) { /* the length class changes the slot price */
                        uint32_t pp = dp[l - LZ_MIN_LEN] + lpz[l - LZ_MIN_LEN];
                        if (pp < oprice[cur + l]) { oprice[cur + l] = pp; oprev[cur + l] = (int32_t)cur; oback[cur + l] = bk; }
                    }
                    if (l <= mm[k].len) { relax_run(oprice, oprev, oback, lpz, dp[3], l, mm[k].len, cur, bk); l = mm[k].len + 1; }
                }
            }
            cur++;
            if (cur >= lenend || cur >= OPT_N) { end = cur; break; }
        }
        /* walk the chosen path back from end, then emit it forwards */
        int k = 0;
        for (uint32_t i = end; i > 0; i = (uint32_t)oprev[i]) { stk_len[k] = i - (uint32_t)oprev[i]; stk_back[k] = oback[i]; k++; }
        size_t q = pos;
        while (k-- > 0) {
            int32_t bk = stk_back[k];
            uint32_t len = stk_len[k];
            if (rec) {
                if (rec->n == rec->cap) {
                    size_t nc = rec->cap ? rec->cap * 2 : 4096;
                    lz_tok *nt = (lz_tok *)realloc(rec->t, nc * sizeof *nt);
                    if (nt) { rec->t = nt; rec->cap = nc; } else rec->err = 1;
                }
                if (!rec->err) { rec->t[rec->n].pos = (uint32_t)q; rec->t[rec->n].len = len; rec->t[rec->n].bk = bk; rec->n++; }
            }
            if (bk < 0) put_lit(&e, &c, in, q);
            else if (bk < LZ_NREP) put_rep(&e, &c, q, bk, len);
            else put_match(&e, &c, q, (uint32_t)(bk - LZ_NREP), len);
            if (bk < 0) g_lits++; else g_matches++;
            q += len;
        }
        pos += end;
    }
    if (S.trial) stor_end(&S, &c, &e, in, pos);
    mf_free(mf); free(pr); free(oprice); free(oprev); free(oback); free(ost); free(orep); free(stk_len); free(stk_back);
    free(c.m); free(S.snap);
    uint8_t *res = NULL; size_t rn = 0;
    int bad = e.err;
    if (!S.used) { /* no stored chunk: the plain stream */
        rc_enc_flush(&e);
        bad = e.err;
        res = (uint8_t *)malloc(e.len + LZ_HDR);
        if (res) { memcpy(res + LZ_HDR, e.buf, e.len); rn = e.len + LZ_HDR; }
        free(e.buf);
    } else {
        stor_commit(&S, in);
        if (S.piece_start < n) {
            rc_enc_flush(&e);
            ob_varint(&S.ob, n - S.piece_start); ob_varint(&S.ob, e.len); ob_varint(&S.ob, 0);
            ob_put(&S.ob, e.buf, e.len);
        }
        bad |= e.err | S.ob.err;
        free(e.buf);
        res = (uint8_t *)malloc(S.ob.n + LZ_HDR);
        if (res) { memcpy(res + LZ_HDR, S.ob.b, S.ob.n); rn = S.ob.n + LZ_HDR; }
        free(S.ob.b); free(S.hold);
    }
    free(copy);
    if (!res || bad) { free(res); return -1; }
    res[0] = (uint8_t)(p->lc | (p->lp << 4)); /* model parameters travel in the stream */
    res[1] = (uint8_t)(p->pb | (S.used ? 0x80 : 0));
    res[2] = (uint8_t)p->lit_mode;
    for (int g = 0; g < RC_NGROUP; g++) res[3 + g] = p->sh[g];
    *out = res; *out_n = rn;
    return 0;
fail:
    mf_free(mf); free(pr); free(oprice); free(oprev); free(oback); free(ost); free(orep); free(stk_len); free(stk_back);
    free(c.m); free(copy); free(e.buf); free(S.snap);
    return -1;
}


/* ---- per-file model tuning (encoder only) ----
 * A sample of the input is parsed once into a token list; the list is then entropy-coded in cost-only
 * mode under each candidate setting. The four model groups use disjoint probabilities, so one pass per
 * ladder candidate prices every group at once and each group takes its own best candidate. The default
 * is kept unless a candidate wins by a margin. */
#define TUNE_CHUNK ((size_t)512 << 10)
#define TUNE_NCHUNK 2
typedef struct { int lc, lp, pb; } lpb_cand;
static const lpb_cand tune_lpb[] = { { 5, 2, 2 }, { 3, 0, 2 }, { 4, 0, 2 }, { 4, 1, 2 }, { 8, 0, 2 }, { 0, 0, 2 }, { 5, 2, 0 }, { 5, 0, 2 }, { 3, 0, 0 } };
#define TUNE_NLPB ((int)(sizeof tune_lpb / sizeof tune_lpb[0]))

static int replay_cost(const uint8_t *in, const lz_toks *tk, const hz_params *p, uint64_t cost[RC_NGROUP]) {
    lz_ctx c;
    if (ctx_init(&c, p) < 0) return -1;
    rc_enc e;
    rc_enc_init(&e);
    e.dry = 1;
    for (int g = 0; g < RC_NGROUP; g++) memcpy(e.sh[g], c.sh[g], sizeof e.sh[g]);
    for (size_t i = 0; i < tk->n; i++) {
        const lz_tok *t = &tk->t[i];
        if (i == tk->n / 2) for (int g = 0; g < RC_NGROUP; g++) e.cost[g] = 0; /* price only the warmed-up second half: a short sample otherwise favours fast adaptation */
        if (t->bk < 0) put_lit(&e, &c, in, t->pos);
        else if (t->bk < LZ_NREP) put_rep(&e, &c, t->pos, t->bk, t->len);
        else put_match(&e, &c, t->pos, (uint32_t)(t->bk - LZ_NREP), t->len);
    }
    for (int g = 0; g < RC_NGROUP; g++) cost[g] = e.cost[g];
    free(c.m);
    return 0;
}

static uint64_t sum4(const uint64_t *c) { return c[0] + c[1] + c[2] + c[3]; }

static void tune_params(const uint8_t *in, size_t n, hz_params *p) {
    if (n < ((size_t)64 << 10)) return;
    size_t sn = n <= TUNE_CHUNK * TUNE_NCHUNK ? n : TUNE_CHUNK * TUNE_NCHUNK;
    uint8_t *smp = (uint8_t *)malloc(sn);
    if (!smp) return;
    if (sn == n) memcpy(smp, in, n);
    else for (int k = 0; k < TUNE_NCHUNK; k++) {
        size_t off = (size_t)((double)(n - TUNE_CHUNK) * (k + 0.5) / TUNE_NCHUNK);
        memcpy(smp + (size_t)k * TUNE_CHUNK, in + off, TUNE_CHUNK);
    }
    hz_params q = *p;
    q.tune = 0; q.chain_depth = 12; q.nice_len = 64;
    lz_toks tk = { NULL, 0, 0, 0 };
    uint8_t *o = NULL; size_t on = 0;
    int ok = lz_encode(smp, sn, &q, &o, &on, &tk) == 0 && !tk.err;
    free(o);
    const int dbg = getenv("HZ_TUNE_DEBUG") != NULL;
    if (ok) {
        const double mslow = sn == n ? 0.002 : 0.003, mfast = sn == n ? 0.004 : 0.010, mlpb = sn == n ? 0.003 : 0.008;
        uint64_t cs[RC_NCAND][RC_NGROUP];
        for (int k = 0; k < RC_NCAND && ok; k++) {
            hz_params r = q;
            for (int g = 0; g < RC_NGROUP; g++) r.sh[g] = (uint8_t)k;
            ok = replay_cost(smp, &tk, &r, cs[k]) == 0;
        }
        if (ok) {
            for (int g = 0; g < RC_NGROUP; g++) {
                int best = 0;
                for (int k = 1; k < RC_NCAND; k++) if (cs[k][g] < cs[best][g]) best = k;
                /* a short sample favours fast adaptation, so a faster floor than the default must win by more */
                const double mg = rc_shcand[best][(1 << RC_CB) - 1] <= rc_shcand[0][(1 << RC_CB) - 1] ? mfast : mslow;
                if (best && (double)cs[best][g] < (double)cs[0][g] * (1.0 - mg)) p->sh[g] = (uint8_t)best;
                if (dbg) fprintf(stderr, "tune: group %d best %d (%.3f%%) chosen %d\n", g, best, 100.0 * ((double)cs[best][g] / (double)cs[0][g] - 1.0), p->sh[g]);
            }
            hz_params r = q;
            for (int g = 0; g < RC_NGROUP; g++) r.sh[g] = p->sh[g];
            uint64_t cl[TUNE_NLPB][RC_NGROUP];
            int best = 0;
            for (int k = 0; k < TUNE_NLPB && ok; k++) {
                r.lc = tune_lpb[k].lc; r.lp = tune_lpb[k].lp; r.pb = tune_lpb[k].pb;
                ok = replay_cost(smp, &tk, &r, cl[k]) == 0;
                if (ok && sum4(cl[k]) < sum4(cl[best])) best = k;
            }
            if (ok) {
                if (best && (double)sum4(cl[best]) < (double)sum4(cl[0]) * (1.0 - mlpb)) {
                    p->lc = tune_lpb[best].lc; p->lp = tune_lpb[best].lp; p->pb = tune_lpb[best].pb;
                }
                if (dbg) fprintf(stderr, "tune: lpb best %d (%.3f%%) chosen lc%d lp%d pb%d\n", best, 100.0 * ((double)sum4(cl[best]) / (double)sum4(cl[0]) - 1.0), p->lc, p->lp, p->pb);
            }
        }
    }
    free(tk.t); free(smp);
}

int lz_compress(const uint8_t *in, size_t n, const hz_params *p, uint8_t **out, size_t *out_n) {
    hz_params q = *p;
    if (n > 0 && n < 0xFFFFFFF0u) {
        price_init();
        if (q.tune) tune_params(in, n, &q);
        if (!q.no_litctx) choose_litctx(&q, in, n); /* literal context menu, against the tuned lc/lp as baseline */
    }
    return lz_encode(in, n, &q, out, out_n, NULL);
}

/* ---- decoder ---- */
static inline uint32_t dec_len(rc_dec *d, len_model *lm, unsigned pctx, const uint8_t *sh) {
    if (!rc_dec_bit(d, &lm->choice, sh)) return rc_dec_tree(d, lm->low[pctx], 3, sh);
    if (!rc_dec_bit(d, &lm->choice2, sh)) return 8 + rc_dec_tree(d, lm->mid[pctx], 3, sh);
    return 16 + rc_dec_tree(d, lm->high, 8, sh);
}

static inline uint32_t dec_dist(rc_dec *d, lz_model *m, uint32_t len, const uint8_t *sh) {
    uint32_t slot = rc_dec_tree(d, m->dist_slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3], 6, sh);
    if (slot < 4) return slot;
    int nb = (int)(slot >> 1) - 1;
    uint32_t base = (2u | (slot & 1)) << nb, rem;
    if (slot < LZ_SPEC_SLOTS) {
        rem = rc_dec_rtree(d, m->dist_spec[slot], nb, sh);
    } else {
        rem = rc_dec_direct(d, nb - LZ_ALIGN_BITS) << LZ_ALIGN_BITS;
        rem |= rc_dec_rtree(d, m->dist_align, LZ_ALIGN_BITS, sh);
    }
    return base + rem;
}

HZ_AI uint32_t dec_len_fast(rc_dec *d, len_model *lm, unsigned pctx, const uint8_t *sh) {
    if (!rcf_flag(d, &lm->choice, sh)) return rcf_tree(d, lm->low[pctx], 3, sh);
    if (!rcf_flag(d, &lm->choice2, sh)) return 8 + rcf_tree(d, lm->mid[pctx], 3, sh);
    return 16 + rcf_tree(d, lm->high, 8, sh);
}

HZ_AI uint32_t dec_dist_fast(rc_dec *d, lz_model *m, uint32_t len, const uint8_t *sh) {
    uint32_t slot = rcf_tree_bl(d, m->dist_slot[len - LZ_MIN_LEN < 3 ? len - LZ_MIN_LEN : 3], 6, sh);
    if (slot < 4) return slot;
    int nb = (int)(slot >> 1) - 1;
    uint32_t base = (2u | (slot & 1)) << nb, rem;
    if (slot < LZ_SPEC_SLOTS) {
        prob_t *ds = m->dist_spec[slot];
        switch (nb) { /* constant tree depth per case, so the loop unrolls */
        case 1: rem = rcf_rtree_bl(d, ds, 1, sh); break;
        case 2: rem = rcf_rtree_bl(d, ds, 2, sh); break;
        case 3: rem = rcf_rtree_bl(d, ds, 3, sh); break;
        case 4: rem = rcf_rtree_bl(d, ds, 4, sh); break;
        default: rem = rcf_rtree_bl(d, ds, 5, sh); break; /* nb <= 5 for slot < LZ_SPEC_SLOTS */
        }
    } else {
        rem = rcf_direct(d, nb - LZ_ALIGN_BITS) << LZ_ALIGN_BITS;
        rem |= rcf_rtree_bl(d, m->dist_align, LZ_ALIGN_BITS, sh);
    }
    return base + rem;
}

/* Fast matched literal: same coding as dec_matched_lit. While the decoded bits
 * agree with the match byte they are cheap to predict, so that part branches;
 * after the first disagreement the remaining bits are close to random and go
 * through a branch-free tree walk with the next probability fetched ahead. */
HZ_AI uint32_t rcf_matched_lit(rc_dec *d, prob_t *probs, unsigned mb, const uint8_t *sh) {
    uint32_t m = 1, range = d->range, code = d->code;
    for (int i = 0; i < 8; i++) {
        mb <<= 1;
        uint32_t mbit = (mb >> 8) & 1;
        prob_t *pp = &probs[0x100 + (mbit << 8) + m];
        uint32_t bound = (range >> RC_PROB_BITS) * rc_pr(pp), bit;
        if (code < bound) { range = bound; *pp = rc_upd(*pp, RC_T0, sh); bit = 0; }
        else { code -= bound; range -= bound; *pp = rc_upd(*pp, RC_T1, sh); bit = 1; }
        if (range < RC_TOP) { range <<= 8; code = (code << 8) | *d->p++; }
        m = (m << 1) | bit;
        if (bit != mbit) break;
    }
    if (m < 0x100) {
        uint32_t p = rc_pr(&probs[m]);
        do {
            uint32_t lo = rc_pr(&probs[2 * m]), hi = rc_pr(&probs[2 * m + 1]); /* in the 0x300-entry row for every m < 0x100 */
            uint32_t bound = (range >> RC_PROB_BITS) * p;
#if defined(__aarch64__)
            uint32_t nr, nc, pu, pn, mn;
            __asm__(HZ_TREE_CSEL : HZ_TREE_OUT : HZ_TREE_IN : "cc");
            range = nr; code = nc; probs[m] = (prob_t)rc_upd(p, pu, sh); p = pn; m = mn;
#else
            uint32_t bit = code >= bound, mask = 0u - bit;
            range = bound ^ ((bound ^ (range - bound)) & mask);
            code -= bound & mask;
            probs[m] = (prob_t)rc_upd(p, RC_T0 ^ ((RC_T0 ^ RC_T1) & mask), sh);
            p = lo ^ ((lo ^ hi) & mask);
            m = (m << 1) | bit;
#endif
            if (range < RC_TOP) { range <<= 8; code = (code << 8) | *d->p++; }
        } while (m < 0x100);
    }
    d->range = range; d->code = code;
    return m & 0xFF;
}

/* ---- fast decoder: runs while >= HZ_FAST_MARGIN input bytes remain ---- */
static const uint8_t st_next[LZ_NSTATE][3] = {
#define R(s) { ((s) % 9) * 3, ((s) % 9) * 3 + 1, ((s) % 9) * 3 + 2 }
    R(0), R(1), R(2), R(3), R(4), R(5), R(6), R(7), R(8), R(9), R(10), R(11), R(12), R(13),
    R(14), R(15), R(16), R(17), R(18), R(19), R(20), R(21), R(22), R(23), R(24), R(25), R(26),
#undef R
};

/* Copy a match in 16-byte steps (8 or bytewise when the source overlaps the
 * destination more tightly). May write up to 15 bytes past dst+len, so the
 * caller guarantees that much room. */
HZ_AI void copy_match_wild(uint8_t *dst, uint32_t dist1, uint32_t len) {
    const uint8_t *src = dst - dist1;
    uint8_t *end = dst + len;
    if (dist1 >= 16) {
        do { memcpy(dst, src, 16); dst += 16; src += 16; } while (dst < end);
    } else if (dist1 >= 8) {
        do { memcpy(dst, src, 8); dst += 8; src += 8; } while (dst < end);
    } else {
        for (; dst < end; dst++, src++) *dst = *src;
    }
}

/* Decodes symbols from *ppos while input margin and output room allow.
 * Returns -1 on a malformed stream, 0 otherwise (caller finishes with the checked loop). */
HZ_AI int dec_fast_impl(lz_ctx *c, rc_dec *dp, uint8_t *out, size_t *ppos, size_t out_n, const int plain) {
    lz_model *m = c->m;
    rc_dec d = *dp;
    unsigned st = c->st;
    uint32_t rep0 = c->rep[0], rep1 = c->rep[1], rep2 = c->rep[2], rep3 = c->rep[3];
    const litctx *lt = &c->lt;
    const unsigned pmask = c->pmask;
    /* literal context as a row offset into m->lit: byte -1 and -2 are kept in registers and the tables hold offsets */
    uint32_t la[256], lb[256];
    for (unsigned i = 0; i < 256; i++) { la[i] = lt->a[i] * LZ_LIT_SIZE; lb[i] = lt->b[i] * LZ_LIT_SIZE; }
    const unsigned lmask = lt->lmask, lstep = LZ_LIT_SIZE << lt->lshift, lcshift = 8 - lt->lshift;
    const uint8_t *shl = c->sh[RG_LIT], *shf = c->sh[RG_FLAG], *shn = c->sh[RG_LEN], *shd = c->sh[RG_DIST];
    size_t pos = *ppos;
    int rc = 0;
    unsigned p1 = pos ? out[pos - 1] : 0, p2 = pos > 1 ? out[pos - 2] : 0;
    while (pos < out_n && (size_t)(d.end - d.p) >= HZ_FAST_MARGIN) {
        unsigned pctx = (unsigned)pos & pmask;
        prob_t *lp = m->lit[0] + ((unsigned)pos & lmask) * lstep + (plain ? (p1 >> lcshift) * LZ_LIT_SIZE : la[p1] + lb[p2]);
        __builtin_prefetch(lp); __builtin_prefetch(lp + 32);
        if (!rcf_flag(&d, &m->is_match[st][pctx], shf)) {
            unsigned sym;
            if (st % 3 != K_LIT) sym = rcf_matched_lit(&d, lp, out[pos - rep0 - 1], shl);
            else sym = rcf_tree_bl(&d, lp, 8, shl);
            out[pos++] = (uint8_t)sym;
            p2 = p1; p1 = sym & 0xFF;
            st = st_next[st][K_LIT];
            continue;
        }
        uint32_t len, dist;
        if (rcf_flag(&d, &m->is_rep[st], shf)) {
            if (!rcf_flag(&d, &m->rep_sel[st][0], shf)) {
                dist = rep0;
                if (!rcf_flag(&d, &m->rep0_long[st][pctx], shf)) { /* short rep: one byte */
                    if (dist >= pos) { rc = -1; break; }
                    p2 = p1; p1 = out[pos - dist - 1];
                    out[pos++] = (uint8_t)p1;
                    st = st_next[st][K_REP];
                    continue;
                }
            } else if (!rcf_flag(&d, &m->rep_sel[st][1], shf)) {
                dist = rep1; rep1 = rep0; rep0 = dist;
            } else if (!rcf_flag(&d, &m->rep_sel[st][2], shf)) {
                dist = rep2; rep2 = rep1; rep1 = rep0; rep0 = dist;
            } else {
                dist = rep3; rep3 = rep2; rep2 = rep1; rep1 = rep0; rep0 = dist;
            }
            len = LZ_MIN_LEN + dec_len_fast(&d, &m->rep_len, pctx, shn);
            st = st_next[st][K_REP];
        } else {
            len = LZ_MIN_LEN + dec_len_fast(&d, &m->len, pctx, shn);
            dist = dec_dist_fast(&d, m, len, shd);
            rep3 = rep2; rep2 = rep1; rep1 = rep0; rep0 = dist;
            st = st_next[st][K_MATCH];
        }
        if (dist >= pos || len > out_n - pos) { rc = -1; break; }
        uint8_t *dst = out + pos;
        if (out_n - pos - len >= 16) copy_match_wild(dst, dist + 1, len);
        else { const uint8_t *s = dst - dist - 1; for (uint32_t i = 0; i < len; i++) dst[i] = s[i]; }
        pos += len;
        p2 = out[pos - 2]; p1 = out[pos - 1]; /* pos >= 2: dist < pos and len >= 2 */
    }
    c->st = st; c->rep[0] = rep0; c->rep[1] = rep1; c->rep[2] = rep2; c->rep[3] = rep3;
    *dp = d; *ppos = pos;
    return rc;
}

static int dec_fast(lz_ctx *c, rc_dec *dp, uint8_t *out, size_t *ppos, size_t out_n) {
    if (c->lt.mode == LC_MODE_PLAIN) return dec_fast_impl(c, dp, out, ppos, out_n, 1);
    return dec_fast_impl(c, dp, out, ppos, out_n, 0);
}

/* Decodes one range-coder piece: output bytes [*ppos, stop) from buf[0..len). */
static int dec_piece(lz_ctx *c, const uint8_t *buf, size_t len, uint8_t *out, size_t *ppos, size_t stop) {
    lz_model *m = c->m;
    rc_dec d;
    if (rc_dec_init(&d, buf, len) < 0) return -1;
    size_t pos = *ppos;
    if (dec_fast(c, &d, out, &pos, stop) < 0) return -1;
    while (pos < stop) {
        unsigned pctx = (unsigned)pos & c->pmask;
        if (!rc_dec_bit(&d, &m->is_match[c->st][pctx], c->sh[RG_FLAG])) {
            prob_t *probs = m->lit[lit_ctx(c, pos, out)];
            if (c->st % 3 != K_LIT) out[pos] = (uint8_t)dec_matched_lit(&d, probs, out[pos - c->rep[0] - 1], c->sh[RG_LIT]);
            else out[pos] = (uint8_t)rc_dec_tree(&d, probs, 8, c->sh[RG_LIT]);
            pos++;
            hist_push(c, K_LIT);
        } else {
            uint32_t len2, dist;
            if (rc_dec_bit(&d, &m->is_rep[c->st], c->sh[RG_FLAG])) {
                int r = 0, one = 0;
                if (rc_dec_bit(&d, &m->rep_sel[c->st][0], c->sh[RG_FLAG])) {
                    r = 1;
                    if (rc_dec_bit(&d, &m->rep_sel[c->st][1], c->sh[RG_FLAG])) r = 2 + (int)rc_dec_bit(&d, &m->rep_sel[c->st][2], c->sh[RG_FLAG]);
                } else {
                    one = !rc_dec_bit(&d, &m->rep0_long[c->st][pctx], c->sh[RG_FLAG]);
                }
                len2 = one ? 1 : LZ_MIN_LEN + dec_len(&d, &m->rep_len, pctx, c->sh[RG_LEN]);
                dist = c->rep[r];
                rep_touch(c, r);
                hist_push(c, K_REP);
            } else {
                len2 = LZ_MIN_LEN + dec_len(&d, &m->len, pctx, c->sh[RG_LEN]);
                dist = dec_dist(&d, m, len2, c->sh[RG_DIST]);
                rep_push(c, dist);
                hist_push(c, K_MATCH);
            }
            if (d.err) return -1;
            if (dist >= pos || len2 > stop - pos) return -1; /* distance beyond output / overrun */
            uint8_t *dst = out + pos;
            const uint8_t *src = dst - dist - 1;
            if (dist + 1 >= len2) memcpy(dst, src, len2);
            else for (uint32_t i = 0; i < len2; i++) dst[i] = src[i];
            pos += len2;
        }
        if (d.err) return -1;
    }
    /* the encoder's flush writes exactly the bytes the decoder consumes: anything left over is trailing garbage */
    if (d.p != d.end) return -1;
    *ppos = pos;
    return 0;
}

static int get_vi(const uint8_t **pp, const uint8_t *end, uint64_t *v) {
    const uint8_t *p = *pp;
    uint64_t r = 0;
    for (int sh = 0; sh < 70; sh += 7) {
        if (p >= end) return -1;
        uint8_t b = *p++;
        r |= (uint64_t)(b & 0x7F) << sh;
        if (!(b & 0x80)) { *pp = p; *v = r; return 0; }
    }
    return -1;
}

int lz_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n, const hz_params *p) {
    if (out_n == 0) return 0;
    (void)p;
    if (in_n < LZ_HDR) return -1;
    hz_params sp = hz_params_default();
    sp.lc = in[0] & 15; sp.lp = in[0] >> 4; sp.pb = in[1] & 0x7F; sp.lit_mode = in[2];
    for (int g = 0; g < RC_NGROUP; g++) sp.sh[g] = in[3 + g];
    lz_ctx c;
    if (ctx_init(&c, &sp) < 0) return -1;
    int rc = -1;
    size_t pos = 0;
    const uint8_t *ip = in + LZ_HDR, *iend = in + in_n;
    if (!(in[1] & 0x80)) {
        if (dec_piece(&c, ip, in_n - LZ_HDR, out, &pos, out_n) < 0) goto done;
    } else {
        while (pos < out_n) { /* pieces: coded part, then a raw run */
            uint64_t dl, rl, raw;
            if (get_vi(&ip, iend, &dl) || get_vi(&ip, iend, &rl) || get_vi(&ip, iend, &raw)) goto done;
            if (dl > out_n - pos || raw > out_n - pos - dl) goto done;
            if (rl > (size_t)(iend - ip) || raw > (size_t)(iend - ip) - rl) goto done;
            if (dl == 0 && raw == 0) goto done; /* no progress */
            if (dl && dec_piece(&c, ip, (size_t)rl, out, &pos, pos + (size_t)dl) < 0) goto done;
            ip += rl;
            memcpy(out + pos, ip, (size_t)raw);
            ip += raw; pos += (size_t)raw;
        }
        if (ip != iend) goto done; /* trailing bytes after the last piece */
    }
    rc = 0;
done:
    free(c.m);
    return rc;
}
