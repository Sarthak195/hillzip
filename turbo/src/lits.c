/* lits.c: literals section. One Huffman table per block (or the previous block's), 4 interleaved streams. */
#include <stdlib.h>
#include "th.h"

#ifndef TH_HLOG
#define TH_HLOG 11 /* longest literal code */
#endif
_Static_assert(5 * TH_HLOG + 7 <= 64, "five literals per put");

/* ---- decoder ---- */
static int read_table(const uint8_t **pp, const uint8_t *end, htab_t *ht) {
    uint8_t lens[TH_LIT_ALPHA];
    int single, tl;
    if (huff_read_lens(pp, end, lens, TH_LIT_ALPHA, TH_LIT_MAXLEN, &single, &tl)) return -1;
    if (single >= 0) {
        uint16_t e = (uint16_t)(single << 8);
        ht->tlog = 0;
        for (int i = 0; i < (1 << TH_LIT_MAXLEN); i++) ht->e[i] = e;
        ht->valid = 1;
        return 0;
    }
    uint16_t codes[TH_LIT_ALPHA];
    huff_codes(lens, TH_LIT_ALPHA, codes);
    const unsigned nent = 1u << tl;
    for (int s = 0; s < TH_LIT_ALPHA; s++) {
        unsigned l = lens[s];
        if (!l) continue;
        const uint16_t e = (uint16_t)(s << 8 | l);
        for (unsigned i = codes[s]; i < nent; i += 1u << l) ht->e[i] = e;
    }
    ht->tlog = tl; ht->valid = 1;
    return 0;
}

int lits_decode(const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t n, uint8_t *dst, const uint8_t **litp, htab_t *ht) {
    const uint8_t *p = *pp;
    if (mode == LM_RAW) {
        if ((size_t)(end - p) < n) return -1;
        *litp = p; *pp = p + n;
        return 0;
    }
    if (mode == LM_RLE) {
        if (p >= end || n == 0) return -1;
        memset(dst, *p, n); *litp = dst; *pp = p + 1;
        return 0;
    }
    if (n < 16) return -1;
    if (mode == LM_HUFF) { if (read_table(&p, end, ht)) return -1; }
    else if (!ht->valid) return -1;
    uint32_t sz[4];
    for (int i = 0; i < 4; i++) if (get_varint(&p, end, &sz[i])) return -1;
    if ((uint64_t)sz[0] + sz[1] + sz[2] + sz[3] > (uint64_t)(end - p)) return -1;
    uint32_t seg = (n + 3) / 4, cnt[4] = { seg, seg, seg, n - 3 * seg };
    br_t b0, b1, b2, b3;
    br_init(&b0, p, sz[0]); p += sz[0];
    br_init(&b1, p, sz[1]); p += sz[1];
    br_init(&b2, p, sz[2]); p += sz[2];
    br_init(&b3, p, sz[3]); p += sz[3];
    uint8_t *o0 = dst, *o1 = dst + seg, *o2 = dst + 2 * seg, *o3 = dst + 3 * seg;
    const uint32_t mask = (1u << ht->tlog) - 1;
    const uint16_t *tab = ht->e;
#define SYM(b, o) do { uint32_t e = tab[(b).bits & mask]; *(o)++ = (uint8_t)(e >> 8); (b).bits >>= e & 63; (b).nb -= (int)(e & 255); } while (0)
#define SYM5(b, o) do { br_refill(&(b)); SYM(b, o); SYM(b, o); SYM(b, o); SYM(b, o); SYM(b, o); } while (0)
    uint32_t iters = cnt[3] / 5;
    for (uint32_t it = 0; it < iters; it++) { SYM5(b0, o0); SYM5(b1, o1); SYM5(b2, o2); SYM5(b3, o3); }
    for (uint32_t k = iters * 5; k < cnt[0]; k++) { br_refill(&b0); SYM(b0, o0); }
    for (uint32_t k = iters * 5; k < cnt[1]; k++) { br_refill(&b1); SYM(b1, o1); }
    for (uint32_t k = iters * 5; k < cnt[2]; k++) { br_refill(&b2); SYM(b2, o2); }
    for (uint32_t k = iters * 5; k < cnt[3]; k++) { br_refill(&b3); SYM(b3, o3); }
#undef SYM5
#undef SYM
    if (br_overrun(&b0) || br_overrun(&b1) || br_overrun(&b2) || br_overrun(&b3)) return -1;
    *litp = dst; *pp = p;
    return 0;
}

/* ---- encoder ---- */
static struct { int valid; uint8_t lens[TH_LIT_ALPHA]; } g_prev;
void lits_reset(void) { g_prev.valid = 0; }
size_t lits_state_size(void) { return sizeof g_prev; }
void lits_state_get(void *d) { memcpy(d, &g_prev, sizeof g_prev); }
void lits_state_set(const void *s) { memcpy(&g_prev, s, sizeof g_prev); }

static inline uint8_t *put_bits_flush(uint8_t *op, uint64_t *bits, unsigned *nb) {
    memcpy(op, bits, 8);
    op += *nb >> 3; *bits >>= (*nb & ~7u); *nb &= 7;
    return op;
}

/* Encodes cnt symbols with ct[sym] = code | len << 16 into op (8 bytes of slack needed); returns the end. */
static uint8_t *enc_tail(uint8_t *op, uint64_t bits, unsigned nb, const uint8_t *src, uint32_t cnt, const uint32_t *ct) {
    uint32_t i = 0;
    for (; i + 4 <= cnt; i += 4) {
        for (int k = 0; k < 4; k++) { uint32_t e = ct[src[i + k]]; bits |= (uint64_t)(e & 0xFFFF) << nb; nb += e >> 16; }
        op = put_bits_flush(op, &bits, &nb);
    }
    for (; i < cnt; i++) { uint32_t e = ct[src[i]]; bits |= (uint64_t)(e & 0xFFFF) << nb; nb += e >> 16; }
    op = put_bits_flush(op, &bits, &nb);
    if (nb) *op++ = (uint8_t)bits;
    return op;
}

/* Returns 0 and sets *mode (LM_RAW when coding does not pay, then the raw bytes are written). */
int lits_encode(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode) {
    *mode = LM_RAW;
    if (n == 0) return 0;
    uint32_t f8[8][TH_LIT_ALPHA];
    memset(f8, 0, sizeof f8);
    uint32_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, lit + i, 8);
        f8[0][w & 255]++; f8[1][(w >> 8) & 255]++; f8[2][(w >> 16) & 255]++; f8[3][(w >> 24) & 255]++;
        f8[4][(w >> 32) & 255]++; f8[5][(w >> 40) & 255]++; f8[6][(w >> 48) & 255]++; f8[7][w >> 56]++;
    }
    for (; i < n; i++) f8[0][lit[i]]++;
    uint32_t freq[TH_LIT_ALPHA], mx = 0;
    for (int s = 0; s < TH_LIT_ALPHA; s++) {
        freq[s] = f8[0][s] + f8[1][s] + f8[2][s] + f8[3][s] + f8[4][s] + f8[5][s] + f8[6][s] + f8[7][s];
        if (freq[s] > mx) mx = freq[s];
    }
    if (mx == n) { *mode = LM_RLE; return buf_byte(out, lit[0]); }
    if (n < 64) return buf_put(out, lit, n);
    uint8_t lens[TH_LIT_ALPHA];
    huff_build(freq, TH_LIT_ALPHA, TH_HLOG, lens);
    uint64_t bits = 0;
    for (int s = 0; s < TH_LIT_ALPHA; s++) bits += (uint64_t)freq[s] * lens[s];
    buf_t hb = { 0 };
    if (huff_write_lens(&hb, lens, TH_LIT_ALPHA)) { free(hb.p); return -1; }
    uint64_t cost_new = bits / 8 + hb.n + 24, cost_prev = UINT64_MAX;
    if (g_prev.valid) {
        uint64_t pb = 0;
        for (int s = 0; s < TH_LIT_ALPHA && pb != UINT64_MAX; s++) {
            if (freq[s] && !g_prev.lens[s]) pb = UINT64_MAX; else pb += (uint64_t)freq[s] * g_prev.lens[s];
        }
        if (pb != UINT64_MAX) cost_prev = pb / 8 + 24;
    }
    int reuse = cost_prev <= cost_new;
    if (reuse) hb.n = 0; /* no table header */
    uint64_t cost = reuse ? cost_prev : cost_new;
    if (cost + 16 >= n) { free(hb.p); return buf_put(out, lit, n); }
    const uint8_t *use = reuse ? g_prev.lens : lens;
    uint16_t codes[TH_LIT_ALPHA];
    uint32_t ct[TH_LIT_ALPHA];
    huff_codes(use, TH_LIT_ALPHA, codes);
    for (int s = 0; s < TH_LIT_ALPHA; s++) ct[s] = codes[s] | (uint32_t)use[s] << 16;
    uint32_t seg = (n + 3) / 4, cnt3 = n - 3 * seg;
    size_t stride = (size_t)seg * TH_HLOG / 8 + 32;
    if (buf_reserve(out, hb.n + 4 * 5 + 4 * stride + 16)) { free(hb.p); return -1; }
    /* streams are written at fixed strides past the header and sizes, then packed down */
    uint8_t *base = out->p + out->n, *sp[4];
    uint8_t *scratch = base + hb.n + 20; /* streams start here, then move */
    uint64_t sb[4] = { 0, 0, 0, 0 };
    unsigned sn[4] = { 0, 0, 0, 0 };
    uint8_t *so[4];
    for (int k = 0; k < 4; k++) { sp[k] = scratch + (size_t)k * stride; so[k] = sp[k]; }
    const uint8_t *src[4] = { lit, lit + seg, lit + 2 * seg, lit + 3 * seg };
    uint32_t g = cnt3 / 5; /* five symbols (at most 55 bits, plus under 8 pending) fit one 64-bit put */
    for (uint32_t j = 0; j < g; j++) {
        for (int k = 0; k < 4; k++) {
            const uint8_t *s = src[k] + 5 * j;
            for (int m = 0; m < 5; m++) { uint32_t e = ct[s[m]]; sb[k] |= (uint64_t)(e & 0xFFFF) << sn[k]; sn[k] += e >> 16; }
            so[k] = put_bits_flush(so[k], &sb[k], &sn[k]);
        }
    }
    uint32_t cnts[4] = { seg, seg, seg, cnt3 };
    uint32_t sz[4];
    for (int k = 0; k < 4; k++) {
        so[k] = enc_tail(so[k], sb[k], sn[k], src[k] + 5 * g, cnts[k] - 5 * g, ct);
        sz[k] = (uint32_t)(so[k] - sp[k]);
    }
    /* header, sizes, streams (the streams move down: memmove, since the regions can overlap only forward) */
    uint8_t *w = base;
    memcpy(w, hb.p, hb.n); w += hb.n;
    for (int k = 0; k < 4; k++) { uint32_t v = sz[k]; while (v >= 128) { *w++ = (uint8_t)(v | 128); v >>= 7; } *w++ = (uint8_t)v; }
    for (int k = 0; k < 4; k++) { memmove(w, sp[k], sz[k]); w += sz[k]; }
    out->n = (size_t)(w - out->p);
    free(hb.p);
    *mode = reuse ? LM_REUSE : LM_HUFF;
    if (!reuse) { g_prev.valid = 1; memcpy(g_prev.lens, lens, sizeof lens); }
    return 0;
}

/* ---- level 1 encoder (enc1.c) ---- */
#ifndef L_REUSE
#define L_REUSE 6 /* the previous table is kept without a look at a new one while it codes within 1/2^L_REUSE of the entropy */
#endif
/* the last table sent: lengths and encoder codes */
static struct { int valid; uint8_t lens[TH_LIT_ALPHA]; uint32_t ct[TH_LIT_ALPHA]; } g_prev1;

void lits1_reset(void) { g_prev1.valid = 0; }
size_t lits1_state_size(void) { return sizeof g_prev1; }
void lits1_state_get(void *d) { memcpy(d, &g_prev1, sizeof g_prev1); }
void lits1_state_set(const void *s) { memcpy(&g_prev1, s, sizeof g_prev1); }

/* As lits_encode, quicker: four counter sets, the previous table kept without building a new one when it codes within a hair of the
 * entropy, and its codes cached. */
int lits_encode1(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode) {
    *mode = LM_RAW;
    if (n == 0) return 0;
    uint32_t f4[4][TH_LIT_ALPHA]; /* four sets of counters, 16 bytes a step */
    memset(f4, 0, sizeof f4);
    uint32_t i = 0;
    for (; i + 16 <= n; i += 16) {
        uint64_t w, x;
        memcpy(&w, lit + i, 8); memcpy(&x, lit + i + 8, 8);
        f4[0][w & 255]++; f4[1][(w >> 8) & 255]++; f4[2][(w >> 16) & 255]++; f4[3][(w >> 24) & 255]++;
        f4[0][(w >> 32) & 255]++; f4[1][(w >> 40) & 255]++; f4[2][(w >> 48) & 255]++; f4[3][w >> 56]++;
        f4[0][x & 255]++; f4[1][(x >> 8) & 255]++; f4[2][(x >> 16) & 255]++; f4[3][(x >> 24) & 255]++;
        f4[0][(x >> 32) & 255]++; f4[1][(x >> 40) & 255]++; f4[2][(x >> 48) & 255]++; f4[3][x >> 56]++;
    }
    for (; i < n; i++) f4[0][lit[i]]++;
    uint32_t freq[TH_LIT_ALPHA], mx = 0;
    for (int s = 0; s < TH_LIT_ALPHA; s++) {
        freq[s] = f4[0][s] + f4[1][s] + f4[2][s] + f4[3][s];
        if (freq[s] > mx) mx = freq[s];
    }
    if (mx == n) { *mode = LM_RLE; return buf_byte(out, lit[0]); }
    if (n < 64) return buf_put(out, lit, n);
    uint64_t pb = UINT64_MAX; /* bits with the previous table, if it codes every symbol present */
    if (g_prev1.valid) {
        pb = 0;
        for (int s = 0; s < TH_LIT_ALPHA && pb != UINT64_MAX; s++) {
            if (freq[s] && !g_prev1.lens[s]) pb = UINT64_MAX; else pb += (uint64_t)freq[s] * g_prev1.lens[s];
        }
    }
    uint8_t lens[TH_LIT_ALPHA];
    uint8_t hbuf[TH_LIT_ALPHA + 8]; /* a table header is at most 256 nibbles (one per symbol), so this never grows */
    buf_t hb = { hbuf, 0, sizeof hbuf, 0 };
    int reuse;
    uint64_t cost, bits = 0;
    if (pb != UINT64_MAX && (double)pb <= th_ent_bits(freq, TH_LIT_ALPHA, n) * (1.0 + 1.0 / (1 << L_REUSE))) { reuse = 1; cost = pb / 8 + 24; } /* within a hair of the entropy: no new table is built */
    else {
        huff_build(freq, TH_LIT_ALPHA, TH_HLOG, lens);
        for (int s = 0; s < TH_LIT_ALPHA; s++) bits += (uint64_t)freq[s] * lens[s];
        if (huff_write_lens(&hb, lens, TH_LIT_ALPHA)) return -1;
        uint64_t cost_new = bits / 8 + hb.n + 24, cost_prev = pb == UINT64_MAX ? UINT64_MAX : pb / 8 + 24;
        reuse = cost_prev <= cost_new;
        if (reuse) hb.n = 0; /* no table header */
        cost = reuse ? cost_prev : cost_new;
    }
    if (cost + 16 >= n) return buf_put(out, lit, n);
    uint32_t ctn[TH_LIT_ALPHA];
    const uint32_t *ct = g_prev1.ct;
    if (!reuse) {
        uint16_t codes[TH_LIT_ALPHA];
        huff_codes(lens, TH_LIT_ALPHA, codes);
        for (int s = 0; s < TH_LIT_ALPHA; s++) ctn[s] = codes[s] | (uint32_t)lens[s] << 16;
        ct = ctn;
    }
    uint32_t seg = (n + 3) / 4, cnt3 = n - 3 * seg;
    size_t stride = (size_t)seg * TH_HLOG / 8 + 32;
    if (buf_reserve(out, hb.n + 4 * 5 + 4 * stride + 16)) return -1;
    /* streams are written at fixed strides past the header and sizes, then packed down */
    uint8_t *base = out->p + out->n, *sp[4];
    uint8_t *scratch = base + hb.n + 20; /* streams start here, then move */
    uint64_t sb[4];
    unsigned sn[4];
    uint8_t *so[4];
    for (int k = 0; k < 4; k++) sp[k] = scratch + (size_t)k * stride;
    const uint8_t *src[4] = { lit, lit + seg, lit + 2 * seg, lit + 3 * seg };
    /* five symbols per stream between flushes: 5 x 11 bits plus at most 7 left over fit the 64-bit container */
    uint64_t b0 = 0, b1 = 0, b2 = 0, b3 = 0;
    unsigned n0 = 0, n1 = 0, n2 = 0, n3 = 0;
    uint8_t *o0 = sp[0], *o1 = sp[1], *o2 = sp[2], *o3 = sp[3];
    const uint8_t *s0 = src[0], *s1 = src[1], *s2 = src[2], *s3 = src[3];
    const uint32_t g = cnt3 / 5;
#define E1(b, nb, c) do { const uint32_t e_ = ct[c]; (b) |= (uint64_t)(e_ & 0xFFFF) << (nb); (nb) += e_ >> 16; } while (0)
#define FL(o, b, nb) do { memcpy((o), &(b), 8); (o) += (nb) >> 3; (b) >>= (nb) & ~7u; (nb) &= 7; } while (0)
    for (uint32_t j = 0; j < g; j++) {
        for (int m = 0; m < 5; m++) { E1(b0, n0, s0[m]); E1(b1, n1, s1[m]); E1(b2, n2, s2[m]); E1(b3, n3, s3[m]); }
        FL(o0, b0, n0); FL(o1, b1, n1); FL(o2, b2, n2); FL(o3, b3, n3);
        s0 += 5; s1 += 5; s2 += 5; s3 += 5;
    }
#undef E1
#undef FL
    so[0] = o0; so[1] = o1; so[2] = o2; so[3] = o3;
    sb[0] = b0; sb[1] = b1; sb[2] = b2; sb[3] = b3;
    sn[0] = n0; sn[1] = n1; sn[2] = n2; sn[3] = n3;
    uint32_t cnts[4] = { seg, seg, seg, cnt3 };
    uint32_t sz[4];
    for (int k = 0; k < 4; k++) {
        so[k] = enc_tail(so[k], sb[k], sn[k], src[k] + 5 * g, cnts[k] - 5 * g, ct);
        sz[k] = (uint32_t)(so[k] - sp[k]);
    }
    /* header, sizes, streams (the streams move down: memmove, since the regions can overlap only forward) */
    uint8_t *w = base;
    if (hb.n) { memcpy(w, hb.p, hb.n); w += hb.n; }
    for (int k = 0; k < 4; k++) { uint32_t v = sz[k]; while (v >= 128) { *w++ = (uint8_t)(v | 128); v >>= 7; } *w++ = (uint8_t)v; }
    for (int k = 0; k < 4; k++) { memmove(w, sp[k], sz[k]); w += sz[k]; }
    out->n = (size_t)(w - out->p);
    *mode = reuse ? LM_REUSE : LM_HUFF;
    if (!reuse) {
        g_prev1.valid = 1; memcpy(g_prev1.lens, lens, sizeof lens); memcpy(g_prev1.ct, ctn, sizeof ctn);
    }
    return 0;
}
