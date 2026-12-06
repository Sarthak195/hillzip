/* rc.h: adaptive binary range coder (count-driven adaptation rate, LZMA-style carry) and bit-tree helpers. */
#ifndef HZ_RC_H
#define HZ_RC_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>

/* A context is a 16-bit state: a 14-bit probability of a zero bit in the high bits and a
 * saturating 2-bit use count in the low bits. The adaptation shift comes from the count
 * (rc_shtab: 2, 3, 4, then 5), so a context seen for the first time learns fast and then
 * settles to a window of 32. The state itself, count bits included, is the coding
 * probability in 1/65536 units (the count adds at most 3/65536).
 *
 * The probability moves toward RC_T0 or RC_T1 and stays in [RC_T1, RC_T0 - 31]
 * = [160, 16255] (a step down rounds away from p and lands on RC_T1, a step up rounds toward
 * p and stalls 31 short of RC_T0 at the final shift). Both symbols keep well over 256/65536 of the range, so one byte
 * shift always renormalises. */
typedef uint16_t prob_t;
#define RC_PROB_BITS 16
#define RC_PROB_ONE (1u << RC_PROB_BITS)
#define RC_TOP (1u << 24)
#define RC_CB 2 /* count bits */
#define RC_CMAX ((1u << RC_CB) - 1)
#define RC_PROB_INIT ((1u << (16 - RC_CB - 1)) << RC_CB)
#ifndef RC_F
#define RC_F 160u /* lowest probability, in 1/16384 */
#endif
#ifndef RC_STALL
#define RC_STALL 62u
#endif
#define RC_T0 (16384u - RC_F + RC_STALL) /* target after a zero bit */
#define RC_T1 RC_F                       /* target after a one bit */

/* Adaptation ladders: a candidate gives the shift for use count 0, 1, 2, 3 (the last is the floor).
 * Each of the four model groups (literals, flags, lengths, distances) picks one candidate per file;
 * the encoder tunes the choice and stores it, the decoder only indexes the table. Candidate 0 is the default. */
#define RC_NGROUP 4
enum { RG_LIT = 0, RG_FLAG = 1, RG_LEN = 2, RG_DIST = 3 };
#define RC_NCAND 8
static const uint8_t rc_shcand[RC_NCAND][1 << RC_CB] = {
    { 2, 3, 4, 5 }, { 2, 3, 4, 4 }, { 2, 3, 3, 4 }, { 2, 3, 4, 6 },
    { 2, 3, 5, 7 }, { 2, 4, 6, 7 }, { 2, 3, 5, 6 }, { 3, 4, 5, 6 },
};

/* State after a bit with target t (RC_T0 or RC_T1): p moves a 1/2^shift step toward t. */
static inline uint32_t rc_upd(uint32_t e, uint32_t t, const uint8_t *sh) {
    uint32_t c = e & RC_CMAX, p = e >> RC_CB;
    int32_t d = (int32_t)(t - p) >> sh[c];
    return ((p + (uint32_t)d) << RC_CB) | (c + (c < RC_CMAX));
}
/* coding probability of a zero bit */
static inline uint32_t rc_pr(const prob_t *e) { return *e; }

/* ---------------- encoder ---------------- */
typedef struct {
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    uint64_t cache_size;
    uint8_t *buf;
    size_t len, cap;
    int err; /* set on allocation failure */
    uint8_t sh[RC_NGROUP][1 << RC_CB]; /* adaptation ladder per model group */
    int dry;                           /* cost-only mode: no output, accumulate cost[] (1/256 bit) per group */
    uint64_t cost[RC_NGROUP];
} rc_enc;

/* cost of coding an event of probability p / 65536, in 1/256 bit (encoder tuning only) */
static uint16_t rc_cost_tab[4097];
static inline void rc_cost_init(void) {
    if (rc_cost_tab[1]) return;
    for (unsigned p = 1; p <= 4096; p++) rc_cost_tab[p] = (uint16_t)(-log2((double)p / 4096) * 256 + 0.5);
    rc_cost_tab[0] = rc_cost_tab[1];
}

static inline void rc_enc_init(rc_enc *e) {
    e->low = 0; e->range = 0xFFFFFFFFu; e->cache = 0; e->cache_size = 1;
    e->buf = NULL; e->len = e->cap = 0; e->err = 0; e->dry = 0;
    for (int g = 0; g < RC_NGROUP; g++) { e->cost[g] = 0; for (int i = 0; i < (1 << RC_CB); i++) e->sh[g][i] = rc_shcand[0][i]; }
}

static inline void rc_enc_put(rc_enc *e, uint8_t b) {
    if (e->len == e->cap) {
        size_t nc = e->cap ? e->cap * 2 : (size_t)1 << 16;
        uint8_t *nb = (uint8_t *)realloc(e->buf, nc);
        if (!nb) { e->err = 1; return; }
        e->buf = nb; e->cap = nc;
    }
    e->buf[e->len++] = b;
}

static inline void rc_enc_shift_low(rc_enc *e) {
    if ((uint32_t)e->low < 0xFF000000u || (e->low >> 32) != 0) {
        uint8_t carry = (uint8_t)(e->low >> 32);
        uint8_t t = e->cache;
        do { rc_enc_put(e, (uint8_t)(t + carry)); t = 0xFF; } while (--e->cache_size != 0);
        e->cache = (uint8_t)(e->low >> 24);
    }
    e->cache_size++;
    e->low = (e->low & 0x00FFFFFFu) << 8;
}

static inline void rc_enc_bit(rc_enc *e, int g, prob_t *p, unsigned bit) {
    if (e->dry) {
        uint32_t q = rc_pr(p) >> 4;
        e->cost[g] += rc_cost_tab[bit ? 4096 - q : q];
        *p = rc_upd(*p, bit ? RC_T1 : RC_T0, e->sh[g]);
        return;
    }
    uint32_t bound = (e->range >> RC_PROB_BITS) * rc_pr(p);
    if (!bit) { e->range = bound; *p = rc_upd(*p, RC_T0, e->sh[g]); }
    else { e->low += bound; e->range -= bound; *p = rc_upd(*p, RC_T1, e->sh[g]); }
    while (e->range < RC_TOP) { e->range <<= 8; rc_enc_shift_low(e); }
}

/* nbits equiprobable bits, MSB first */
static inline void rc_enc_direct(rc_enc *e, uint32_t v, int nbits) {
    if (e->dry) { e->cost[RG_DIST] += (uint64_t)nbits * 256; return; }
    for (int i = nbits - 1; i >= 0; i--) {
        e->range >>= 1;
        if ((v >> i) & 1) e->low += e->range;
        while (e->range < RC_TOP) { e->range <<= 8; rc_enc_shift_low(e); }
    }
}

static inline void rc_enc_flush(rc_enc *e) {
    for (int i = 0; i < 5; i++) rc_enc_shift_low(e);
}

/* probs must hold 1<<nbits entries */
static inline void rc_enc_tree(rc_enc *e, int g, prob_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = nbits - 1; i >= 0; i--) {
        unsigned b = (sym >> i) & 1;
        rc_enc_bit(e, g, &probs[m], b);
        m = (m << 1) | b;
    }
}

static inline void rc_enc_rtree(rc_enc *e, int g, prob_t *probs, int nbits, uint32_t sym) {
    uint32_t m = 1;
    for (int i = 0; i < nbits; i++) {
        unsigned b = sym & 1;
        sym >>= 1;
        rc_enc_bit(e, g, &probs[m], b);
        m = (m << 1) | b;
    }
}

/* ---------------- decoder ---------------- */
typedef struct {
    const uint8_t *p, *end;
    uint32_t range, code;
    int err; /* set when input is exhausted or malformed; outputs are then garbage */
} rc_dec;

static inline int rc_dec_init(rc_dec *d, const uint8_t *buf, size_t len) {
    d->p = buf; d->end = buf + len; d->range = 0xFFFFFFFFu; d->code = 0; d->err = 0;
    if (len < 5 || buf[0] != 0) { d->err = 1; return -1; }
    for (int i = 1; i < 5; i++) d->code = (d->code << 8) | buf[i];
    d->p = buf + 5;
    return 0;
}

static inline void rc_dec_norm(rc_dec *d) {
    if (d->range < RC_TOP) {
        uint32_t b = 0;
        if (d->p < d->end) b = *d->p++; else d->err = 1;
        d->range <<= 8;
        d->code = (d->code << 8) | b;
    }
}

static inline unsigned rc_dec_bit(rc_dec *d, prob_t *p, const uint8_t *sh) {
    uint32_t bound = (d->range >> RC_PROB_BITS) * rc_pr(p);
    unsigned bit;
    if (d->code < bound) { d->range = bound; *p = rc_upd(*p, RC_T0, sh); bit = 0; }
    else { d->code -= bound; d->range -= bound; *p = rc_upd(*p, RC_T1, sh); bit = 1; }
    rc_dec_norm(d);
    return bit;
}

static inline uint32_t rc_dec_direct(rc_dec *d, int nbits) {
    uint32_t v = 0;
    for (int i = 0; i < nbits; i++) {
        d->range >>= 1;
        unsigned b = d->code >= d->range;
        if (b) d->code -= d->range;
        v = (v << 1) | b;
        rc_dec_norm(d);
    }
    return v;
}

static inline uint32_t rc_dec_tree(rc_dec *d, prob_t *probs, int nbits, const uint8_t *sh) {
    uint32_t m = 1;
    for (int i = 0; i < nbits; i++) m = (m << 1) | rc_dec_bit(d, &probs[m], sh);
    return m - (1u << nbits);
}

static inline uint32_t rc_dec_rtree(rc_dec *d, prob_t *probs, int nbits, const uint8_t *sh) {
    uint32_t m = 1, sym = 0;
    for (int i = 0; i < nbits; i++) {
        unsigned b = rc_dec_bit(d, &probs[m], sh);
        m = (m << 1) | b;
        sym |= b << i;
    }
    return sym;
}

/* ---- fast decoder primitives ----
 * Used only while at least HZ_FAST_MARGIN input bytes remain, so refills read
 * without an end check and never set err. Every primitive is bit-identical to
 * its rc_dec_* counterpart above; only the instruction schedule differs.
 * Two flavours, picked per call site by measurement on the target core:
 *  - branching (rcf_flag, rcf_tree, rcf_rtree): the CPU predicts the bit and
 *    runs ahead, best when the bits are skewed (flags, length and slot trees);
 *  - branch-free (rcf_tree_bl, rcf_rtree_bl): masks instead of branches, best
 *    when bits are close to random (literals, distance footers). */
#define HZ_AI static inline __attribute__((always_inline))
#define HZ_FAST_MARGIN 128 /* one LZ symbol consumes fewer than 64 input bytes */

HZ_AI void rcf_norm(rc_dec *d) {
    if (d->range < RC_TOP) { d->range <<= 8; d->code = (d->code << 8) | *d->p++; }
}

HZ_AI unsigned rcf_flag(rc_dec *d, prob_t *pp, const uint8_t *sh) {
    uint32_t bound = (d->range >> RC_PROB_BITS) * rc_pr(pp);
    unsigned bit;
    if (d->code < bound) { d->range = bound; *pp = rc_upd(*pp, RC_T0, sh); bit = 0; }
    else { d->code -= bound; d->range -= bound; *pp = rc_upd(*pp, RC_T1, sh); bit = 1; }
    rcf_norm(d);
    return bit;
}

HZ_AI uint32_t rcf_direct(rc_dec *d, int nbits) {
    uint32_t v = 0, range = d->range, code = d->code;
    for (int i = 0; i < nbits; i++) {
        range >>= 1;
#if defined(__aarch64__)
        uint32_t nc, nv;
        __asm__("cmp %w[code], %w[range]\n\t"
                "csel %w[nc], %w[c1], %w[code], hs\n\t"
                "cinc %w[nv], %w[v2], hs"
                : [nc] "=&r"(nc), [nv] "=&r"(nv)
                : [code] "r"(code), [range] "r"(range), [c1] "r"(code - range), [v2] "r"(v << 1)
                : "cc");
        code = nc; v = nv;
#else
        uint32_t mask = 0u - (code >= range);
        code -= range & mask;
        v = (v << 1) | (mask & 1);
#endif
        if (range < RC_TOP) { range <<= 8; code = (code << 8) | *d->p++; }
    }
    d->range = range; d->code = code;
    return v;
}

HZ_AI uint32_t rcf_tree(rc_dec *d, prob_t *probs, int nbits, const uint8_t *sh) {
    uint32_t m = 1;
    for (int i = 0; i < nbits; i++) m = (m << 1) | rcf_flag(d, &probs[m], sh);
    return m - (1u << nbits);
}

#if defined(__aarch64__)
/* One compare feeds the conditional selects for range, code, the updated state,
 * the next node's coding probability, and the node index. */
#define HZ_TREE_CSEL                                  \
    "cmp %w[code], %w[bound]\n\t"                     \
    "csel %w[nr], %w[r1], %w[bound], hs\n\t"          \
    "csel %w[nc], %w[c1], %w[code], hs\n\t"           \
    "csel %w[pu], %w[t1], %w[t0], hs\n\t"           \
    "csel %w[pn], %w[hi], %w[lo], hs\n\t"             \
    "cinc %w[mn], %w[m2], hs"
#define HZ_TREE_OUT [nr] "=&r"(nr), [nc] "=&r"(nc), [pu] "=&r"(pu), [pn] "=&r"(pn), [mn] "=&r"(mn)
#define HZ_TREE_IN                                                                         \
    [code] "r"(code), [bound] "r"(bound), [r1] "r"(range - bound), [c1] "r"(code - bound), \
    [t1] "r"((uint32_t)RC_T1), [t0] "r"((uint32_t)RC_T0),                                            \
    [hi] "r"(hi), [lo] "r"(lo), [m2] "r"(m << 1)
#endif

/* Branch-free tree decode with the next probability fetched ahead: the two
 * children of node m are loaded as soon as m is known, so the per-bit
 * dependency chain is multiply, compare, select (no load). The last level
 * skips the fetch, which would read past the tree. Returns the tree symbol,
 * or the bit-reversed symbol when rev is set. */
HZ_AI uint32_t rcf_tree_bl_gen(rc_dec *d, prob_t *probs, const int nbits, const int rev, const uint8_t *sh) {
    uint32_t m = 1, sym = 0, range = d->range, code = d->code, p = rc_pr(&probs[1]);
#pragma GCC unroll 8
    for (int i = 0; i < nbits; i++) {
        uint32_t lo = 0, hi = 0;
        if (i + 1 < nbits) { lo = rc_pr(&probs[2 * m]); hi = rc_pr(&probs[2 * m + 1]); }
        uint32_t bound = (range >> RC_PROB_BITS) * p;
#if defined(__aarch64__)
        uint32_t nr, nc, pu, pn, mn;
        if (rev) {
            uint32_t ns;
            __asm__(HZ_TREE_CSEL "\n\tcsel %w[ns], %w[so], %w[sym], hs"
                    : HZ_TREE_OUT, [ns] "=&r"(ns)
                    : HZ_TREE_IN, [so] "r"(sym | (1u << i)), [sym] "r"(sym)
                    : "cc");
            sym = ns;
        } else {
            __asm__(HZ_TREE_CSEL : HZ_TREE_OUT : HZ_TREE_IN : "cc");
        }
        range = nr; code = nc; probs[m] = (prob_t)rc_upd(p, pu, sh); p = pn; m = mn;
#else
        uint32_t bit = code >= bound;
        uint32_t mask = 0u - bit;
        range = bound ^ ((bound ^ (range - bound)) & mask);
        code -= bound & mask;
        probs[m] = (prob_t)rc_upd(p, RC_T0 ^ ((RC_T0 ^ RC_T1) & mask), sh);
        p = lo ^ ((lo ^ hi) & mask);
        m = (m << 1) | bit;
        sym |= bit << i;
#endif
        if (range < RC_TOP) { range <<= 8; code = (code << 8) | *d->p++; }
    }
    d->range = range; d->code = code;
    return rev ? sym : m - (1u << nbits);
}
HZ_AI uint32_t rcf_tree_bl(rc_dec *d, prob_t *probs, const int nbits, const uint8_t *sh) { return rcf_tree_bl_gen(d, probs, nbits, 0, sh); }
HZ_AI uint32_t rcf_rtree_bl(rc_dec *d, prob_t *probs, const int nbits, const uint8_t *sh) { return rcf_tree_bl_gen(d, probs, nbits, 1, sh); }

#endif
