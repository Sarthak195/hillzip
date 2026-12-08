/* seq.c: sequences section. Literal length, match length and offset value codes are coded with three interleaved FSE (tANS)
 * states over one backward bitstream; tables are new, reused from the previous FSE block, or RLE. */
#include <stdlib.h>
#include <math.h>
#include "th.h"

/* ---- shared: forward header bit reader (decoder) / writer (encoder) ---- */
typedef struct { uint64_t bits; int nb; uint8_t *op; } fw_t;
static inline void fw_put(fw_t *w, uint32_t v, int n) {
    w->bits |= (uint64_t)v << w->nb; w->nb += n;
    if (w->nb >= 32) { memcpy(w->op, &w->bits, 4); w->op += 4; w->bits >>= 32; w->nb -= 32; }
}
static inline void fw_flush(fw_t *w) {
    while (w->nb > 0) { *w->op++ = (uint8_t)w->bits; w->bits >>= 8; w->nb -= 8; }
    w->nb = 0; w->bits = 0;
}

/* ---- decoder side: table header ---- */
static inline uint32_t hb_get(br_t *b, unsigned n) {
    br_refill(b);
    uint32_t v = (uint32_t)(b->bits & ((1u << n) - 1));
    b->bits >>= n; b->nb -= (int)n;
    return v;
}
static inline uint32_t hb_get_nr(br_t *b, unsigned n) {
    uint32_t v = (uint32_t)(b->bits & ((1u << n) - 1));
    b->bits >>= n; b->nb -= (int)n;
    return v;
}
static inline uint32_t get_tb_nr(br_t *b, uint32_t range) { /* truncated binary in [0, range), range <= 2^16 */
    if (range <= 1) return 0;
    int k = 31 - __builtin_clz(range);
    uint32_t u = (2u << k) - range, v = hb_get_nr(b, (unsigned)k);
    if (v >= u) v = ((v << 1) | hb_get_nr(b, 1)) - u;
    return v;
}
static int read_norm(br_t *b, uint16_t *norm, int alpha, int tlog) {
    uint32_t rem = 1u << tlog;
    memset(norm, 0, FSE_MAXALPHA * sizeof *norm);
    for (int s = 0; s < alpha && rem; s++) {
        br_refill(b); /* one refill covers the two fields below (at most 2 x 10 bits) */
        uint32_t maxe = 32u - (uint32_t)__builtin_clz(rem), e = get_tb_nr(b, maxe + 1), v = 0;
        if (e > maxe) return -1;
        if (e == 1) v = 1;
        else if (e >= 2) {
            uint32_t lo = 1u << (e - 1), hi = (1u << e) - 1;
            if (hi > rem) hi = rem;
            if (lo > hi) return -1;
            v = lo + get_tb_nr(b, hi - lo + 1);
            if (v > hi) return -1;
        }
        norm[s] = (uint16_t)v; rem -= v;
        if (v == 0) {
            uint32_t r = 0, c;
            do { c = hb_get(b, 2); r += c; } while (c == 3 && r < 64);
            if ((int)(s + 1 + r) > alpha) return -1;
            s += (int)r;
        }
    }
    return rem ? -1 : 0;
}

int seqs_read_tables(const uint8_t **pp, const uint8_t *end, dtab_t *tabs, int slog[NS]) {
    const uint8_t *p = *pp;
    br_t hb;
    br_init(&hb, p, (size_t)(end - p));
    unsigned kind[NS];
    for (int k = 0; k < NS; k++) kind[k] = hb_get(&hb, 2);
    for (int k = 0; k < NS; k++) {
        slog[k] = (int)hb_get(&hb, 4);
        if (slog[k] > FSE_MAXLOG || (slog[k] && slog[k] < FSE_MINLOG)) return -1;
    }
    for (int k = 0; k < NS; k++) {
        uint16_t norm[FSE_MAXALPHA];
        if (kind[k] == 0) {
            if (!slog[k] || read_norm(&hb, norm, fse_alpha(k), slog[k])) return -1;
            fse_build_dt(norm, fse_alpha(k), slog[k], k, tabs->dt[k]);
            tabs->tlog[k] = slog[k]; tabs->valid[k] = 1;
        } else if (kind[k] == 2) {
            unsigned sym = hb_get(&hb, 7);
            if ((int)sym >= fse_alpha(k) || !slog[k]) return -1;
            memset(norm, 0, sizeof norm); norm[sym] = (uint16_t)(1u << slog[k]);
            fse_build_dt(norm, fse_alpha(k), slog[k], k, tabs->dt[k]);
            tabs->tlog[k] = slog[k]; tabs->valid[k] = 1;
        } else if (kind[k] == 1 && (!tabs->valid[k] || tabs->tlog[k] != slog[k])) return -1;
    }
    if (br_overrun(&hb)) return -1;
    p += (((size_t)(hb.p - hb.start) * 8 + (size_t)hb.fake - (size_t)hb.nb) + 7) / 8;
    *pp = p;
    return 0;
}

/* ---- encoder ---- */
typedef struct { int valid, tlog; uint16_t norm[FSE_MAXALPHA]; } tab_t;
static tab_t g_prev[NS];
void seqs_reset(void) { memset(g_prev, 0, sizeof g_prev); }
size_t seqs_state_size(void) { return sizeof g_prev; }
void seqs_state_get(void *dst) { memcpy(dst, g_prev, sizeof g_prev); }
void seqs_state_set(const void *src) { memcpy(g_prev, src, sizeof g_prev); }

/* Truncated binary code of v in [0, range). */
static void put_tb(fw_t *w, uint32_t v, uint32_t range) {
    if (range <= 1) return;
    int k = 31 - __builtin_clz(range);
    uint32_t u = (2u << k) - range;
    if (v < u) { fw_put(w, v, k); return; }
    uint32_t x = v + u;
    fw_put(w, x >> 1, k);
    fw_put(w, x & 1, 1);
}

static void write_norm(fw_t *w, const uint16_t *norm, int alpha, int tlog) {
    uint32_t rem = 1u << tlog;
    for (int s = 0; s < alpha && rem; s++) {
        uint32_t v = norm[s], maxe = 32u - (uint32_t)__builtin_clz(rem), e = v ? 32u - (uint32_t)__builtin_clz(v) : 0;
        put_tb(w, e, maxe + 1);
        if (e >= 2) {
            uint32_t lo = 1u << (e - 1), hi = (1u << e) - 1;
            if (hi > rem) hi = rem;
            put_tb(w, v - lo, hi - lo + 1);
        }
        if (v == 0) {
            int r = 0;
            while (s + 1 + r < alpha && norm[s + 1 + r] == 0) r++;
            s += r;
            for (; r >= 3; r -= 3) fw_put(w, 3, 2);
            fw_put(w, (uint32_t)r, 2);
        }
        rem -= v;
    }
}

static float g_log2[257]; /* log2 of a normalized count */
static void log2_init(void) { if (g_log2[2] == 0.f) for (int i = 1; i <= 256; i++) g_log2[i] = (float)log2((double)i); }

/* Counts f[] (sum total) scaled to sum 1 << tlog, every used symbol at least 1. Rounded proportional shares; the rounding
 * error goes to the largest symbol when that is small against it, else one by one to the symbols that gain the most. */
static void normalize(const uint32_t *f, int alpha, uint32_t total, int tlog, uint16_t *norm) {
    const int64_t L = (int64_t)1 << tlog;
    int64_t sum = 0;
    int big = 0;
    for (int s = 0; s < alpha; s++) {
        if (!f[s]) { norm[s] = 0; continue; }
        int64_t v = (int64_t)(((uint64_t)f[s] * (uint64_t)L + total / 2) / total);
        if (v < 1) v = 1;
        norm[s] = (uint16_t)v; sum += v;
        if (f[s] > f[big]) big = s;
    }
    int64_t diff = L - sum;
    if (diff == 0) return;
    if ((diff < 0 ? -diff : diff) <= ((int64_t)norm[big] >> 3)) { norm[big] = (uint16_t)((int64_t)norm[big] + diff); return; }
    while (sum != L) {
        int best = -1;
        double bv = 0;
        for (int s = 0; s < alpha; s++) {
            if (!f[s]) continue;
            double v;
            if (sum > L) { if (norm[s] < 2) continue; v = -(double)f[s] / (norm[s] - 0.5); }
            else v = (double)f[s] / (norm[s] + 0.5);
            if (best < 0 || v > bv) { best = s; bv = v; }
        }
        if (sum > L) { norm[best]--; sum--; } else { norm[best]++; sum++; }
    }
}

static double data_bits(const uint32_t *f, int alpha, const uint16_t *norm, int tlog) {
    double bits = 0;
    for (int s = 0; s < alpha; s++) if (f[s]) bits += (double)f[s] * ((double)tlog - (double)g_log2[norm[s]]);
    return bits;
}

enum { TK_NEW, TK_REUSE, TK_RLE, TK_NONE };
#define SYMBITS 7

static inline uint32_t enc_state(const fct_t *ct, uint32_t x, uint32_t s, uint32_t *nbo) {
    const fcd_t d = ct->d[s];
    uint32_t nb = (uint32_t)((int32_t)x + d.nb) >> 16;
    *nbo = nb;
    return ct->st[(int32_t)(x >> nb) + d.fs];
}

#ifndef SQ_MAXLOG
#define SQ_MAXLOG FSE_MAXLOG
#endif

int seqs_encode(buf_t *out, const th_seq *s, uint32_t n, unsigned *mode) {
    log2_init();
    uint32_t freq[NS][FSE_MAXALPHA], fq1[NS][FSE_MAXALPHA];
    memset(freq, 0, sizeof freq); memset(fq1, 0, sizeof fq1);
    static uint8_t qcl[TH_BLOCK / 3 + 16], qcm[TH_BLOCK / 3 + 16], qco[TH_BLOCK / 3 + 16];
    if (n > TH_BLOCK / 3 + 16) return -1;
    { /* two interleaved histogram sets: a repeated symbol does not wait on the previous increment's store */
        uint32_t i = 0;
        for (; i + 2 <= n; i += 2) {
            const uint32_t lc = vcode(s[i].ll), mc = vcode(s[i].ml), oc = of_code(s[i].ofv);
            const uint32_t ld = vcode(s[i + 1].ll), md = vcode(s[i + 1].ml), od = of_code(s[i + 1].ofv);
            qcl[i] = (uint8_t)lc; qcm[i] = (uint8_t)mc; qco[i] = (uint8_t)oc;
            qcl[i + 1] = (uint8_t)ld; qcm[i + 1] = (uint8_t)md; qco[i + 1] = (uint8_t)od;
            freq[0][lc]++; freq[1][mc]++; freq[2][oc]++;
            fq1[0][ld]++; fq1[1][md]++; fq1[2][od]++;
        }
        if (i < n) {
            const uint32_t lc = vcode(s[i].ll), mc = vcode(s[i].ml), oc = of_code(s[i].ofv);
            qcl[i] = (uint8_t)lc; qcm[i] = (uint8_t)mc; qco[i] = (uint8_t)oc;
            freq[0][lc]++; freq[1][mc]++; freq[2][oc]++;
        }
        for (int k = 0; k < NS; k++) for (int a = 0; a < FSE_MAXALPHA; a++) freq[k][a] += fq1[k][a];
    }
    tab_t cur[NS];
    int kind[NS], slog[NS];
    uint8_t hdr[1024];
    fw_t hw = { 0, 0, hdr };
    for (int k = 0; k < NS; k++) {
        const int alpha = fse_alpha(k);
        int nu = 0, only = 0;
        for (int a = 0; a < alpha; a++) if (freq[k][a]) { nu++; only = a; }
        int tl = 31 - __builtin_clz(n | 1);
        if (tl < FSE_MINLOG) tl = FSE_MINLOG;
        if (tl > SQ_MAXLOG) tl = SQ_MAXLOG;
        while ((1 << tl) < nu) tl++;
        const tab_t *prev = &g_prev[k];
        kind[k] = TK_NEW; slog[k] = tl;
        double best = 1e30;
        if (prev->valid) {
            int ok = 1;
            for (int a = 0; a < alpha; a++) if (freq[k][a] && !prev->norm[a]) ok = 0;
            if (ok) { best = data_bits(freq[k], alpha, prev->norm, prev->tlog); kind[k] = TK_REUSE; slog[k] = prev->tlog; cur[k] = *prev; }
        }
        if (nu == 1) {
            if (SYMBITS + 4 < best) {
                kind[k] = TK_RLE; slog[k] = tl;
                memset(&cur[k], 0, sizeof cur[k]); cur[k].valid = 1; cur[k].tlog = tl; cur[k].norm[only] = (uint16_t)(1u << tl);
            }
            continue;
        }
        tab_t t;
        memset(&t, 0, sizeof t);
        normalize(freq[k], alpha, n, tl, t.norm);
        t.valid = 1; t.tlog = tl;
        uint8_t scratch[512];
        fw_t sw = { 0, 0, scratch };
        write_norm(&sw, t.norm, alpha, tl);
        double c = (double)((size_t)(sw.op - scratch) * 8 + (size_t)sw.nb) + data_bits(freq[k], alpha, t.norm, tl);
        if (c < best) { kind[k] = TK_NEW; slog[k] = tl; cur[k] = t; }
    }
    for (int k = 0; k < NS; k++) fw_put(&hw, (uint32_t)kind[k], 2);
    for (int k = 0; k < NS; k++) fw_put(&hw, (uint32_t)slog[k], 4);
    static fct_t ct[NS];
    static tab_t ct_src[NS]; /* the table each ct was built from: an unchanged table (a reused one, or the same RLE symbol) is not rebuilt */
    for (int k = 0; k < NS; k++) {
        if (kind[k] == TK_NEW) write_norm(&hw, cur[k].norm, fse_alpha(k), slog[k]);
        else if (kind[k] == TK_RLE) { int sym = 0; while (!cur[k].norm[sym]) sym++; fw_put(&hw, (uint32_t)sym, SYMBITS); }
        if (!ct_src[k].valid || ct_src[k].tlog != slog[k] || memcmp(ct_src[k].norm, cur[k].norm, sizeof cur[k].norm)) {
            fse_build_ct(cur[k].norm, fse_alpha(k), slog[k], &ct[k]);
            ct_src[k] = cur[k];
        }
    }
    fw_flush(&hw);
    size_t hn = (size_t)(hw.op - hdr);
    /* stream */
    size_t cap = (size_t)n * 12 + 64;
    if (buf_reserve(out, hn + 5 + cap + 8)) return -1;
    uint8_t *sbuf = out->p + out->n + hn + 5; /* room for the varint size (<= 5 bytes), then the stream; moved down below */
    uint8_t *op = sbuf;
    uint64_t bits = 0; unsigned nb = 0;
    uint32_t x[NS] = { 0, 0, 0 };
    static uint8_t vxb[TH_ML_ALPHA], oxb[OF_ALPHA];
    static uint32_t vbs[TH_ML_ALPHA], obs[OF_ALPHA];
    if (!vxb[29]) { /* tables for the value codes (built once) */
        for (uint32_t c = 0; c < TH_ML_ALPHA; c++) { vxb[c] = (uint8_t)vcode_xbits(c); vbs[c] = vcode_base(c); }
        for (uint32_t c = 0; c < OF_ALPHA; c++) { oxb[c] = (uint8_t)of_xbits(c); obs[c] = of_base(c); }
    }
#define PUT(v, nbits) do { bits |= (uint64_t)(v) << nb; nb += (nbits); } while (0)
#define FLUSH() do { memcpy(op, &bits, 8); op += nb >> 3; bits >>= (nb & ~7u); nb &= 7; } while (0)
    const fct_t *const t0 = &ct[0], *const t1 = &ct[1], *const t2 = &ct[2];
    {   /* the last sequence: only its extra bits and the initial states are written */
        const uint32_t i = n - 1, cl = qcl[i], cm = qcm[i], co = qco[i];
        PUT(s[i].ofv - obs[co], oxb[co]); PUT(s[i].ml - vbs[cm], vxb[cm]); FLUSH();
        PUT(s[i].ll - vbs[cl], vxb[cl]); FLUSH();
        { uint32_t nb2 = (uint32_t)(t0->d[cl].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t0->d[cl].nb; x[0] = t0->st[(int32_t)(value >> nb2) + t0->d[cl].fs]; }
        { uint32_t nb2 = (uint32_t)(t1->d[cm].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t1->d[cm].nb; x[1] = t1->st[(int32_t)(value >> nb2) + t1->d[cm].fs]; }
        { uint32_t nb2 = (uint32_t)(t2->d[co].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t2->d[co].nb; x[2] = t2->st[(int32_t)(value >> nb2) + t2->d[co].fs]; }
    }
    uint32_t x0 = x[0], x1 = x[1], x2 = x[2];
    for (uint32_t i = n - 1; i-- > 0;) {
        const uint32_t cl = qcl[i], cm = qcm[i], co = qco[i];
        /* extra bits of the offset and match length, then the literal length's and the three state transitions: two puts of one value each */
        const uint64_t a1 = (uint64_t)(s[i].ofv - obs[co]) | (uint64_t)(s[i].ml - vbs[cm]) << oxb[co];
        const unsigned na1 = oxb[co] + vxb[cm];
        uint32_t nbo, nbm, nbl;
        const uint32_t so = enc_state(t2, x2, co, &nbo), sm = enc_state(t1, x1, cm, &nbm), sl = enc_state(t0, x0, cl, &nbl);
        const uint64_t b0 = (uint64_t)(x2 & ((1u << nbo) - 1)) | (uint64_t)(x1 & ((1u << nbm) - 1)) << nbo;
        const uint64_t b1 = (uint64_t)(s[i].ll - vbs[cl]) | b0 << vxb[cl];
        const unsigned nbb = vxb[cl] + nbo + nbm;
        const uint64_t b2 = b1 | (uint64_t)(x0 & ((1u << nbl) - 1)) << nbb;
        if (LIKELY(na1 + nbb + nbl <= 56)) { PUT(a1 | b2 << na1, na1 + nbb + nbl); FLUSH(); } /* nb < 8 here: all of it fits one 64-bit put */
        else { PUT(a1, na1); FLUSH(); PUT(b2, nbb + nbl); FLUSH(); }
        x0 = sl; x1 = sm; x2 = so;
    }
    x[0] = x0; x[1] = x1; x[2] = x2;
    for (int k = NS - 1; k >= 0; k--) { PUT(x[k] - (1u << slog[k]), (unsigned)slog[k]); }
    PUT(1, 1);
    FLUSH();
    if (nb) *op++ = (uint8_t)bits;
#undef PUT
#undef FLUSH
    size_t sn = (size_t)(op - sbuf);
    size_t hsize = hn + 5 + sn;
    uint8_t *dst = out->p + out->n;
    if (n <= 512) { /* raw varints when they are not larger */
        size_t rawn = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t v3[3] = { s[i].ll, s[i].ml, s[i].ofv };
            for (int j = 0; j < 3; j++) { uint32_t v = v3[j]; rawn++; while (v >= 128) { rawn++; v >>= 7; } }
        }
        if (rawn <= hsize) {
            uint8_t *w = dst; /* the stream area is no longer needed: write the varints over it */
            for (uint32_t i = 0; i < n; i++) {
                uint32_t v3[3] = { s[i].ll, s[i].ml, s[i].ofv };
                for (int j = 0; j < 3; j++) { uint32_t v = v3[j]; while (v >= 128) { *w++ = (uint8_t)(v | 128); v >>= 7; } *w++ = (uint8_t)v; }
            }
            out->n += rawn;
            *mode = 0;
            return 0;
        }
    }
    *mode = 1;
    memcpy(dst, hdr, hn);
    uint8_t vb[5]; int vn = 0;
    { uint32_t v = (uint32_t)sn; while (v >= 128) { vb[vn++] = (uint8_t)(v | 128); v >>= 7; } vb[vn++] = (uint8_t)v; }
    memcpy(dst + hn, vb, (size_t)vn);
    memmove(dst + hn + vn, sbuf, sn);
    out->n += hn + (size_t)vn + sn;
    for (int k = 0; k < NS; k++) if (kind[k] != TK_NONE) g_prev[k] = cur[k];
    return 0;
}

/* ---- level 1 encoder (enc1.c): the parser hands over the value codes and their counts; a reused table close to the entropy skips the
 * look at a new one, and encoder tables are kept with the counts they were built from ---- */
#ifndef S_REUSE
#define S_REUSE 10 /* the previous table is kept without a look at a new one while it codes within 1/2^S_REUSE of the entropy */
#endif

int seqs_encode1(buf_t *out, const th_seq1 *s, uint32_t n, const uint32_t freq[NS][FSE_MAXALPHA], unsigned *mode) {
    log2_init();
    if (n > TH_BLOCK / 3 + 16) return -1;
    tab_t cur[NS];
    int kind[NS], slog[NS];
    uint8_t hdr[1024];
    fw_t hw = { 0, 0, hdr };
    for (int k = 0; k < NS; k++) {
        const int alpha = fse_alpha(k);
        int nu = 0, only = 0;
        for (int a = 0; a < alpha; a++) if (freq[k][a]) { nu++; only = a; }
        int tl = 31 - __builtin_clz(n | 1);
        if (tl < FSE_MINLOG) tl = FSE_MINLOG;
        if (tl > SQ_MAXLOG) tl = SQ_MAXLOG;
        while ((1 << tl) < nu) tl++;
        const tab_t *prev = &g_prev[k];
        kind[k] = TK_NEW; slog[k] = tl;
        double best = 1e30;
        if (prev->valid) {
            int ok = 1;
            for (int a = 0; a < alpha; a++) if (freq[k][a] && !prev->norm[a]) ok = 0;
            if (ok) { best = data_bits(freq[k], alpha, prev->norm, prev->tlog); kind[k] = TK_REUSE; slog[k] = prev->tlog; cur[k] = *prev; }
        }
        if (kind[k] == TK_REUSE && best <= th_ent_bits(freq[k], alpha, n) * (1.0 + 1.0 / (1 << S_REUSE)) + 8) continue; /* close to the entropy: no new table */
        if (nu == 1) {
            if (SYMBITS + 4 < best) {
                kind[k] = TK_RLE; slog[k] = tl;
                memset(&cur[k], 0, sizeof cur[k]); cur[k].valid = 1; cur[k].tlog = tl; cur[k].norm[only] = (uint16_t)(1u << tl);
            }
            continue;
        }
        tab_t t;
        memset(&t, 0, sizeof t);
        normalize(freq[k], alpha, n, tl, t.norm);
        t.valid = 1; t.tlog = tl;
        uint8_t scratch[512];
        fw_t sw = { 0, 0, scratch };
        write_norm(&sw, t.norm, alpha, tl);
        double c = (double)((size_t)(sw.op - scratch) * 8 + (size_t)sw.nb) + data_bits(freq[k], alpha, t.norm, tl);
        if (c < best) { kind[k] = TK_NEW; slog[k] = tl; cur[k] = t; }
    }
    for (int k = 0; k < NS; k++) fw_put(&hw, (uint32_t)kind[k], 2);
    for (int k = 0; k < NS; k++) fw_put(&hw, (uint32_t)slog[k], 4);
    /* encoder tables, kept with the counts they were built from: a table used again is not rebuilt */
    static fct_t ct[NS];
    static uint16_t ctn[NS][FSE_MAXALPHA];
    static int ctl[NS];
    for (int k = 0; k < NS; k++) {
        if (kind[k] == TK_NEW) write_norm(&hw, cur[k].norm, fse_alpha(k), slog[k]);
        else if (kind[k] == TK_RLE) { int sym = 0; while (!cur[k].norm[sym]) sym++; fw_put(&hw, (uint32_t)sym, SYMBITS); }
        if (ctl[k] != slog[k] || memcmp(ctn[k], cur[k].norm, sizeof ctn[k])) {
            fse_build_ct(cur[k].norm, fse_alpha(k), slog[k], &ct[k]);
            memcpy(ctn[k], cur[k].norm, sizeof ctn[k]); ctl[k] = slog[k];
        }
    }
    fw_flush(&hw);
    size_t hn = (size_t)(hw.op - hdr);
    /* stream */
    size_t cap = (size_t)n * 12 + 64;
    if (buf_reserve(out, hn + 5 + cap + 8)) return -1;
    uint8_t *sbuf = out->p + out->n + hn + 5; /* room for the varint size (<= 5 bytes), then the stream; moved down below */
    uint8_t *op = sbuf;
    uint64_t bits = 0; unsigned nb = 0;
    uint32_t x[NS] = { 0, 0, 0 };
    static uint64_t vtb[TH_ML_ALPHA], otb[OF_ALPHA]; /* per value code: base | extra bit count << 32 (built once) */
    if (!vtb[29]) {
        for (uint32_t c = 0; c < TH_ML_ALPHA; c++) vtb[c] = vcode_base(c) | (uint64_t)vcode_xbits(c) << 32;
        for (uint32_t c = 0; c < OF_ALPHA; c++) otb[c] = of_base(c) | (uint64_t)of_xbits(c) << 32;
    }
#define VB(t) ((uint32_t)(t))
#define XB(t) ((unsigned)((t) >> 32))
#define PUT(v, nbits) do { bits |= (uint64_t)(v) << nb; nb += (nbits); } while (0)
#define FLUSH() do { memcpy(op, &bits, 8); op += nb >> 3; bits >>= (nb & ~7u); nb &= 7; } while (0)
    const fct_t *const t0 = &ct[0], *const t1 = &ct[1], *const t2 = &ct[2];
    {   /* the last sequence: only its extra bits and the initial states are written */
        const uint32_t i = n - 1, cl = s[i].cl, cm = s[i].cm, co = s[i].co;
        PUT(s[i].ofv - VB(otb[co]), XB(otb[co])); PUT(s[i].ml - VB(vtb[cm]), XB(vtb[cm])); FLUSH();
        PUT(s[i].ll - VB(vtb[cl]), XB(vtb[cl])); FLUSH();
        { uint32_t nb2 = (uint32_t)(t0->d[cl].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t0->d[cl].nb; x[0] = t0->st[(int32_t)(value >> nb2) + t0->d[cl].fs]; }
        { uint32_t nb2 = (uint32_t)(t1->d[cm].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t1->d[cm].nb; x[1] = t1->st[(int32_t)(value >> nb2) + t1->d[cm].fs]; }
        { uint32_t nb2 = (uint32_t)(t2->d[co].nb + (1 << 15)) >> 16, value = (nb2 << 16) - (uint32_t)t2->d[co].nb; x[2] = t2->st[(int32_t)(value >> nb2) + t2->d[co].fs]; }
    }
    uint32_t x0 = x[0], x1 = x[1], x2 = x[2];
    /* each stream's two tables through its own pointer: one-instruction indexed loads in the loop */
    const fcd_t *y0 = t0->d, *y1 = t1->d, *y2 = t2->d;
    const uint16_t *s0 = t0->st, *s1 = t1->st, *s2 = t2->st;
    const uint64_t *vt = vtb, *ot = otb;
    __asm__("" : "+r"(y0), "+r"(y1), "+r"(y2), "+r"(s0), "+r"(s1), "+r"(s2), "+r"(vt), "+r"(ot));
#define ENCS(y, st, x, c, nbv) ({ const fcd_t y_ = (y)[c]; (nbv) = (uint32_t)((int32_t)(x) + y_.nb) >> 16; (uint32_t)(st)[(int32_t)((x) >> (nbv)) + y_.fs]; })
    for (uint32_t i = n - 1; i-- > 0;) {
        const uint32_t cl = s[i].cl, cm = s[i].cm, co = s[i].co;
        /* extra bits of the offset and match length, then the literal length's and the three state transitions: two puts of one value each */
        const uint64_t to = ot[co], tm = vt[cm], tl = vt[cl];
        const uint64_t a1 = (uint64_t)(s[i].ofv - VB(to)) | (uint64_t)(s[i].ml - VB(tm)) << XB(to);
        const unsigned na1 = XB(to) + XB(tm);
        uint32_t nbo, nbm, nbl;
        const uint32_t so = ENCS(y2, s2, x2, co, nbo), sm = ENCS(y1, s1, x1, cm, nbm), sl = ENCS(y0, s0, x0, cl, nbl);
        const uint64_t b0 = (uint64_t)(x2 & ((1u << nbo) - 1)) | (uint64_t)(x1 & ((1u << nbm) - 1)) << nbo;
        const uint64_t b1 = (uint64_t)(s[i].ll - VB(tl)) | b0 << XB(tl);
        const unsigned nbb = XB(tl) + nbo + nbm;
        const uint64_t b2 = b1 | (uint64_t)(x0 & ((1u << nbl) - 1)) << nbb;
        if (LIKELY(na1 + nbb + nbl <= 56)) { PUT(a1 | b2 << na1, na1 + nbb + nbl); FLUSH(); } /* one flush when it all fits */
        else { PUT(a1, na1); FLUSH(); PUT(b2, nbb + nbl); FLUSH(); }
        x0 = sl; x1 = sm; x2 = so;
    }
    x[0] = x0; x[1] = x1; x[2] = x2;
    for (int k = NS - 1; k >= 0; k--) { PUT(x[k] - (1u << slog[k]), (unsigned)slog[k]); }
    PUT(1, 1);
    FLUSH();
    if (nb) *op++ = (uint8_t)bits;
#undef PUT
#undef FLUSH
#undef VB
#undef XB
#undef ENCS
    size_t sn = (size_t)(op - sbuf);
    size_t hsize = hn + 5 + sn;
    uint8_t *dst = out->p + out->n;
    if (n <= 512) { /* raw varints when they are not larger */
        size_t rawn = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t v3[3] = { s[i].ll, s[i].ml, s[i].ofv };
            for (int j = 0; j < 3; j++) { uint32_t v = v3[j]; rawn++; while (v >= 128) { rawn++; v >>= 7; } }
        }
        if (rawn <= hsize) {
            uint8_t *w = dst; /* the stream area is no longer needed: write the varints over it */
            for (uint32_t i = 0; i < n; i++) {
                uint32_t v3[3] = { s[i].ll, s[i].ml, s[i].ofv };
                for (int j = 0; j < 3; j++) { uint32_t v = v3[j]; while (v >= 128) { *w++ = (uint8_t)(v | 128); v >>= 7; } *w++ = (uint8_t)v; }
            }
            out->n += rawn;
            *mode = 0;
            return 0;
        }
    }
    *mode = 1;
    memcpy(dst, hdr, hn);
    uint8_t vb[5]; int vn = 0;
    { uint32_t v = (uint32_t)sn; while (v >= 128) { vb[vn++] = (uint8_t)(v | 128); v >>= 7; } vb[vn++] = (uint8_t)v; }
    memcpy(dst + hn, vb, (size_t)vn);
    memmove(dst + hn + vn, sbuf, sn);
    out->n += hn + (size_t)vn + sn;
    for (int k = 0; k < NS; k++) if (kind[k] != TK_NONE) g_prev[k] = cur[k];
    return 0;
}
