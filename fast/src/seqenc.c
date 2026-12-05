/* seqenc.c: sequences section writer. Literal length, match length and offset value codes are coded with three
 * interleaved FSE (tANS) states over one backward bitstream; tables are new, reused from the previous FSE block, or RLE. */
#include <stdlib.h>
#include <math.h>
#include "hf.h"
#include "fse.h"

typedef struct { uint64_t bits; int nb; buf_t *b; size_t nbits; } fw_t;
static inline int fw_put(fw_t *w, uint32_t v, int n) {
    if (!n) return 0;
    w->bits |= (uint64_t)v << w->nb; w->nb += n; w->nbits += (size_t)n;
    if (w->nb >= 32) {
        uint32_t x = (uint32_t)w->bits;
        if (buf_put(w->b, &x, 4)) return -1;
        w->bits >>= 32; w->nb -= 32;
    }
    return 0;
}
static int fw_flush(fw_t *w) {
    while (w->nb > 0) { if (buf_byte(w->b, (unsigned)(w->bits & 255))) return -1; w->bits >>= 8; w->nb -= 8; }
    w->nb = 0; w->bits = 0;
    return 0;
}

typedef struct { int valid, tlog; uint16_t norm[FSE_MAXALPHA]; } tab_t;
static tab_t g_prev[NTAB];
static tab_t g_lcur[NTAB];
static int g_lkind[NTAB], g_lslog[NS], g_lvalid;
void seqs_reset(void) { memset(g_prev, 0, sizeof g_prev); g_lvalid = 0; }
size_t seqs_state_size(void) { return sizeof g_prev; }
void seqs_state_get(void *dst) { memcpy(dst, g_prev, sizeof g_prev); }
void seqs_state_set(const void *src) { memcpy(g_prev, src, sizeof g_prev); }

static const int g_alpha[NS] = { HF_LL_ALPHA, HF_ML_ALPHA, OF_ALPHA, LO_ALPHA };
#define tab_stream fse_stream

/* Truncated binary code of v in [0, range). */
static int put_tb(fw_t *w, uint32_t v, uint32_t range) {
    if (range <= 1) return 0;
    int k = 31 - __builtin_clz(range);
    uint32_t u = (2u << k) - range;
    if (v < u) return fw_put(w, v, k);
    uint32_t x = v + u;
    if (fw_put(w, x >> 1, k)) return -1;
    return fw_put(w, x & 1, 1);
}

/* Counts: bit length class then mantissa, both truncated binary bounded by the remaining total; a zero is
 * followed by a run of further zeros in 2-bit chunks. */
static int write_norm(fw_t *w, const uint16_t *norm, int alpha, int tlog) {
    uint32_t rem = 1u << tlog;
    for (int s = 0; s < alpha && rem; s++) {
        uint32_t v = norm[s], maxe = 32u - (uint32_t)__builtin_clz(rem), e = v ? 32u - (uint32_t)__builtin_clz(v) : 0;
        if (put_tb(w, e, maxe + 1)) return -1;
        if (e >= 2) {
            uint32_t lo = 1u << (e - 1), hi = (1u << e) - 1;
            if (hi > rem) hi = rem;
            if (put_tb(w, v - lo, hi - lo + 1)) return -1;
        }
        if (v == 0) {
            int r = 0;
            while (s + 1 + r < alpha && norm[s + 1 + r] == 0) r++;
            s += r;
            for (; r >= 3; r -= 3) if (fw_put(w, 3, 2)) return -1;
            if (fw_put(w, (uint32_t)r, 2)) return -1;
        }
        rem -= v;
    }
    return 0;
}

static int normalize(const uint32_t *f, int alpha, uint32_t total, int tlog, uint16_t *norm) {
    int64_t L = (int64_t)1 << tlog, sum = 0;
    int used = 0;
    for (int s = 0; s < alpha; s++) {
        if (!f[s]) { norm[s] = 0; continue; }
        int64_t v = (int64_t)((uint64_t)f[s] * (uint64_t)L / total);
        if (v < 1) v = 1;
        norm[s] = (uint16_t)v; sum += v; used++;
    }
    if (used > L) return -1;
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
    return 0;
}

static double data_bits(const uint32_t *f, int alpha, const uint16_t *norm, int tlog) {
    double bits = 0;
    for (int s = 0; s < alpha; s++) if (f[s]) bits += (double)f[s] * (tlog - log2((double)norm[s]));
    return bits;
}

/* Table kinds: 0 new, 1 reuse previous, 2 RLE, 3 unused. */
enum { TK_NEW, TK_REUSE, TK_RLE, TK_NONE };
#define SYMBITS 7

/* Best way to code table t at stream log tl; returns the cost in bits (1e30 if impossible) and fills kind and tab. */
static double table_cost(const uint32_t *f, int alpha, uint32_t n, const tab_t *prev, int tl, int *kind, tab_t *tab) {
    int used = 0, only = 0;
    for (int s = 0; s < alpha; s++) if (f[s]) { used++; only = s; }
    if (!used) { *kind = TK_NONE; return 0; }
    double best = 1e30;
    *kind = TK_NEW;
    if (prev->valid && prev->tlog == tl) {
        int ok = 1;
        for (int s = 0; s < alpha; s++) if (f[s] && !prev->norm[s]) ok = 0;
        if (ok) { best = data_bits(f, alpha, prev->norm, tl); *kind = TK_REUSE; *tab = *prev; }
    }
    if (used == 1) {
        if (SYMBITS < best) { best = SYMBITS; *kind = TK_RLE; memset(tab, 0, sizeof *tab); tab->valid = 1; tab->tlog = tl; tab->norm[only] = (uint16_t)(1u << tl); }
        return best;
    }
    if (tl == 0) return 1e30;
    tab_t t;
    memset(&t, 0, sizeof t);
    if (normalize(f, alpha, n, tl, t.norm)) return best;
    t.valid = 1; t.tlog = tl;
    buf_t tmp = { 0, 0, 0 };
    fw_t w = { 0, 0, &tmp, 0 };
    int rc = write_norm(&w, t.norm, alpha, tl);
    free(tmp.p);
    if (rc) return 1e30;
    double c = (double)w.nbits + data_bits(f, alpha, t.norm, tl);
    if (c < best) { best = c; *kind = TK_NEW; *tab = t; }
    return best;
}

static inline uint32_t enc_state(const fct_t *ct, uint32_t x, uint32_t s, uint32_t *nbo) {
    uint32_t nb = (uint32_t)((int32_t)x + ct->dnb[s]) >> 16;
    *nbo = nb;
    return ct->st[(int32_t)(x >> nb) + ct->dfs[s]];
}

int seqs_encode(buf_t *out, const hf_seq *s, uint32_t n, unsigned *mode) {
    static uint32_t freq[NTAB][FSE_MAXALPHA];
    memset(freq, 0, sizeof freq);
    uint32_t ntot[NTAB] = { 0 };
    uint32_t plb = 0, pmb = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t lc = vcode(s[i].ll), mc = vcode(s[i].ml), lb = vcode_base(lc), mb = vcode_base(mc), low, hi = of_hi(s[i].ofv, &low);
        uint32_t lt = ll_ctx(plb, pmb), mt = T_ML + ml_ctx(lb), oc = T_OF + of_ctx(lb, mb);
        plb = lb; pmb = mb;
        freq[lt][lc]++; freq[mt][mc]++; freq[oc][of_code(hi)]++;
        ntot[lt]++; ntot[mt]++; ntot[oc]++;
        if (hi >= 16) { uint32_t xt = T_LO; freq[xt][low]++; ntot[xt]++; }
    }
    tab_t cur[NTAB];
    int kind[NTAB], slog[NS];
    for (int k = 0; k < NS; k++) {
        int t0 = fse_first(k), t1 = fse_end(k);
        uint32_t tot = 0;
        for (int t = t0; t < t1; t++) tot += ntot[t];
        int c0 = 0;
        while ((2u << c0) <= tot && c0 < 30) c0++; /* floor(log2 tot) */
        c0 = c0 - 1 < FSE_MINLOG ? FSE_MINLOG : c0 - 1 > FSE_MAXLOG ? FSE_MAXLOG : c0 - 1;
        int cand[FSE_MAXLOG + 2], nc = 0;
        cand[nc++] = 0;
        for (int tl = FSE_MINLOG; tl <= FSE_MAXLOG; tl++) cand[nc++] = tl;
        (void)c0;
        double bestc = 1e30;
        slog[k] = -1;
        for (int j = 0; j < nc; j++) {
            int tl = cand[j];
            double c = tl;
            int kd[NTAB];
            tab_t tb[NTAB];
            for (int t = t0; t < t1 && c < 1e29; t++) c += table_cost(freq[t], g_alpha[k], ntot[t], &g_prev[t], tl, &kd[t], &tb[t]);
            if (c < bestc) { bestc = c; slog[k] = tl; for (int t = t0; t < t1; t++) { kind[t] = kd[t]; cur[t] = tb[t]; } }
        }
        if (slog[k] < 0) return -1;
    }
    for (int t = 0; t < NTAB; t++) { g_lkind[t] = kind[t]; g_lcur[t] = cur[t]; }
    for (int k = 0; k < NS; k++) g_lslog[k] = slog[k];
    g_lvalid = 1;
    buf_t hdr = { 0, 0, 0 }, str = { 0, 0, 0 }, raw = { 0, 0, 0 };
    fct_t *ct = (fct_t *)malloc(NTAB * sizeof *ct);
    int rc = ct ? 0 : -1;
    fw_t hw = { 0, 0, &hdr, 0 };
    for (int t = 0; t < NTAB && !rc; t++) rc = fw_put(&hw, (uint32_t)kind[t], 2);
    for (int k = 0; k < NS && !rc; k++) rc = fw_put(&hw, (uint32_t)slog[k], 4);
    for (int t = 0; t < NTAB && !rc; t++) {
        int k = tab_stream(t);
        if (kind[t] == TK_NEW) rc = write_norm(&hw, cur[t].norm, g_alpha[k], slog[k]);
        else if (kind[t] == TK_RLE) { int sym = 0; while (!cur[t].norm[sym]) sym++; rc = fw_put(&hw, (uint32_t)sym, SYMBITS); }
        if (!rc && kind[t] != TK_NONE && slog[k]) fse_build_ct(cur[t].norm, g_alpha[k], slog[k], &ct[t]);
    }
    if (!rc) rc = fw_flush(&hw);
    fw_t w = { 0, 0, &str, 0 };
    uint32_t x[NS] = { 0, 0, 0, 1u << slog[3] };
    for (uint32_t i = n; i-- > 0 && !rc;) {
        uint32_t low, hi = of_hi(s[i].ofv, &low);
        uint32_t cl = vcode(s[i].ll), cm = vcode(s[i].ml), co = of_code(hi), lb = vcode_base(cl), mb = vcode_base(cm);
        const uint32_t c[3] = { cl, cm, co };
        const int tix[3] = { (int)ll_ctx(i ? vcode_base(vcode(s[i - 1].ll)) : 0, i ? vcode_base(vcode(s[i - 1].ml)) : 0), T_ML + (int)ml_ctx(lb), T_OF + (int)of_ctx(lb, mb) };
        /* decoder reads: state transitions ll, ml, of, lo; then extra bits ll, ml, of. Written in reverse. */
        if (!rc) rc = fw_put(&w, hi - of_base(co), (int)of_xbits(co));
        if (!rc) rc = fw_put(&w, s[i].ml - vcode_base(cm), (int)vcode_xbits(cm));
        if (!rc) rc = fw_put(&w, s[i].ll - vcode_base(cl), (int)vcode_xbits(cl));
        if (!rc && hi >= 16 && slog[3]) {
            uint32_t nb, ns = enc_state(&ct[T_LO], x[3], low, &nb);
            rc = fw_put(&w, x[3] & ((1u << nb) - 1), (int)nb);
            x[3] = ns;
        }
        for (int k = 2; k >= 0 && !rc; k--) {
            if (!slog[k]) continue;
            const fct_t *tc = &ct[tix[k]];
            if (i == n - 1) { /* initial state for the last symbol */
                uint32_t nb = (uint32_t)(tc->dnb[c[k]] + (1 << 15)) >> 16;
                uint32_t value = (nb << 16) - (uint32_t)tc->dnb[c[k]];
                x[k] = tc->st[(int32_t)(value >> nb) + tc->dfs[c[k]]];
            } else {
                uint32_t nb, ns = enc_state(tc, x[k], c[k], &nb);
                rc = fw_put(&w, x[k] & ((1u << nb) - 1), (int)nb);
                x[k] = ns;
            }
        }
    }
    for (int k = NS - 1; k >= 0 && !rc; k--) if (slog[k]) rc = fw_put(&w, x[k] - (1u << slog[k]), slog[k]);
    if (!rc) rc = fw_put(&w, 1, 1);
    if (!rc) rc = fw_flush(&w);
    if (rc) { free(hdr.p); free(str.p); free(ct); return -1; }
    size_t hsize = hdr.n + 5 + str.n;
    if (n <= 512) {
        for (uint32_t i = 0; i < n && !rc; i++) {
            rc = buf_varint(&raw, s[i].ll); if (!rc) rc = buf_varint(&raw, s[i].ml); if (!rc) rc = buf_varint(&raw, s[i].ofv);
        }
    }
    if (!rc && raw.n && raw.n <= hsize) { *mode = SM_RAW; rc = buf_put(out, raw.p, raw.n); }
    else if (!rc) {
        *mode = SM_HUFF;
        rc = buf_put(out, hdr.p, hdr.n);
        if (!rc) rc = buf_varint(out, (uint32_t)str.n);
        if (!rc) rc = buf_put(out, str.p, str.n);
        if (!rc) for (int t = 0; t < NTAB; t++) if (kind[t] != TK_NONE) g_prev[t] = cur[t];
    }
    free(hdr.p); free(str.p); free(raw.p); free(ct);
    return rc ? -1 : 0;
}

/* Read-only cost export for the parser: bit cost (times unit, rounded) of every symbol of every table as chosen by
 * the last seqs_encode call, out[t * FSE_MAXALPHA + s] = log2(2^tlog / norm). A symbol a table lacks is priced from
 * the pooled distribution of its stream; a context without a table uses the pooled price. Returns -1 before any call. */
#ifndef PR_NONE
#define PR_NONE 4.0
#endif
#ifndef PR_UNA
#define PR_UNA 4.0
#endif
#ifndef PR_UNB
#define PR_UNB 2.0
#endif
int seqs_export_costs(uint16_t *out, int unit) {
    if (!g_lvalid) return -1;
    for (int k = 0; k < NS; k++) {
        const int alpha = g_alpha[k], slog = g_lslog[k], t0 = fse_first(k), t1 = fse_end(k);
        uint32_t pn[FSE_MAXALPHA] = { 0 };
        int nt = 0;
        for (int t = t0; t < t1; t++) {
            if (g_lkind[t] == TK_NONE) continue;
            nt++;
            for (int s = 0; s < alpha; s++) pn[s] += g_lcur[t].norm[s];
        }
        double pool[FSE_MAXALPHA];
        const double ptot = (double)nt * (double)(1u << slog);
        for (int s = 0; s < alpha; s++) pool[s] = nt ? (pn[s] ? log2(ptot / pn[s]) : log2(ptot) + 3.0) : 4.0;
        for (int t = t0; t < t1; t++) {
            for (int s = 0; s < alpha; s++) {
                double c;
                if (g_lkind[t] == TK_NONE) c = pool[s] + PR_NONE;
                else if (g_lcur[t].norm[s]) c = slog - log2((double)g_lcur[t].norm[s]);
                else { c = pool[s] + PR_UNA; if (c > slog + PR_UNB) c = slog + PR_UNB; }
                int v = (int)(c * unit + 0.5);
                out[t * FSE_MAXALPHA + s] = (uint16_t)(v < 0 ? 0 : v > 30 * unit ? 30 * unit : v);
            }
        }
    }
    return 0;
}
