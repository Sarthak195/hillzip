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
static tab_t g_prev[3];
void seqs_reset(void) { memset(g_prev, 0, sizeof g_prev); }

static const int g_alpha[3] = { HF_LL_ALPHA, HF_ML_ALPHA, HF_OF_ALPHA };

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

/* Counts: truncated binary over the remaining total; a zero is followed by a run of further zeros in 2-bit chunks. */
static int write_norm(fw_t *w, const uint16_t *norm, int alpha, int tlog) {
    uint32_t rem = 1u << tlog;
    for (int s = 0; s < alpha && rem; s++) {
        if (put_tb(w, norm[s], rem + 1)) return -1;
        if (norm[s] == 0) {
            int r = 0;
            while (s + 1 + r < alpha && norm[s + 1 + r] == 0) r++;
            s += r;
            for (; r >= 3; r -= 3) if (fw_put(w, 3, 2)) return -1;
            if (fw_put(w, (uint32_t)r, 2)) return -1;
        }
        rem -= norm[s];
    }
    return 0;
}

static int normalize(const uint32_t *f, int alpha, uint32_t total, int tlog, uint16_t *norm) {
    int64_t L = 1 << tlog, sum = 0;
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
            double n = norm[s], v;
            if (sum > L) { if (norm[s] < 2) continue; v = -(double)f[s] * log2(n / (n - 1)); }
            else v = (double)f[s] * log2((n + 1) / n);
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

/* Table kinds: 0 new, 1 reuse previous, 2 RLE. Fills cur and returns the kind (or -1 on allocation failure). */
static int choose_table(const uint32_t *f, int alpha, uint32_t n, const tab_t *prev, tab_t *cur) {
    int used = 0, only = 0;
    for (int s = 0; s < alpha; s++) if (f[s]) { used++; only = s; }
    if (used == 1) {
        if (prev->valid && !prev->tlog && prev->norm[only]) { *cur = *prev; return 1; }
        memset(cur, 0, sizeof *cur); cur->valid = 1; cur->tlog = 0; cur->norm[only] = 1;
        return 2;
    }
    double best = 1e30;
    int kind = 0;
    if (prev->valid) {
        int ok = 1;
        for (int s = 0; s < alpha; s++) if (f[s] && !prev->norm[s]) ok = 0;
        if (ok) { best = data_bits(f, alpha, prev->norm, prev->tlog); kind = 1; *cur = *prev; }
    }
    for (int tl = FSE_MINLOG; tl <= FSE_MAXLOG; tl++) {
        tab_t t;
        memset(&t, 0, sizeof t);
        if (normalize(f, alpha, n, tl, t.norm)) continue;
        t.valid = 1; t.tlog = tl;
        buf_t tmp = { 0, 0, 0 };
        fw_t w = { 0, 0, &tmp, 0 };
        int rc = fw_put(&w, (uint32_t)(tl - FSE_MINLOG), 3) || write_norm(&w, t.norm, alpha, tl);
        free(tmp.p);
        if (rc) return -1;
        double c = (double)w.nbits + data_bits(f, alpha, t.norm, tl);
        if (c < best) { best = c; kind = 0; *cur = t; }
    }
    return kind;
}

static inline uint32_t enc_state(const fct_t *ct, uint32_t x, uint32_t s, uint32_t *nbo) {
    uint32_t nb = (uint32_t)((int32_t)x + ct->dnb[s]) >> 16;
    *nbo = nb;
    return ct->st[(int32_t)(x >> nb) + ct->dfs[s]];
}

int seqs_encode(buf_t *out, const hf_seq *s, uint32_t n, unsigned *mode) {
    uint32_t freq[3][FSE_MAXALPHA] = { { 0 } };
    for (uint32_t i = 0; i < n; i++) { freq[0][vcode(s[i].ll)]++; freq[1][vcode(s[i].ml)]++; freq[2][vcode(s[i].ofv)]++; }
    tab_t cur[3];
    int kind[3];
    for (int k = 0; k < 3; k++) {
        kind[k] = choose_table(freq[k], g_alpha[k], n, &g_prev[k], &cur[k]);
        if (kind[k] < 0) return -1;
    }
    buf_t hdr = { 0, 0, 0 }, str = { 0, 0, 0 }, raw = { 0, 0, 0 };
    fct_t *ct = (fct_t *)malloc(3 * sizeof *ct);
    int rc = ct ? 0 : -1;
    fw_t hw = { 0, 0, &hdr, 0 };
    for (int k = 0; k < 3 && !rc; k++) rc = fw_put(&hw, (uint32_t)kind[k], 2);
    for (int k = 0; k < 3 && !rc; k++) {
        if (kind[k] == 0) rc = fw_put(&hw, (uint32_t)(cur[k].tlog - FSE_MINLOG), 3) || write_norm(&hw, cur[k].norm, g_alpha[k], cur[k].tlog);
        else if (kind[k] == 2) { int sym = 0; while (!cur[k].norm[sym]) sym++; rc = fw_put(&hw, (uint32_t)sym, 6); }
        if (!rc && cur[k].tlog) fse_build_ct(cur[k].norm, g_alpha[k], cur[k].tlog, &ct[k]);
    }
    if (!rc) rc = fw_flush(&hw);
    fw_t w = { 0, 0, &str, 0 };
    uint32_t x[3] = { 0, 0, 0 };
    for (uint32_t i = n; i-- > 0 && !rc;) {
        const uint32_t f[3] = { s[i].ll, s[i].ml, s[i].ofv };
        uint32_t c[3] = { vcode(f[0]), vcode(f[1]), vcode(f[2]) };
        for (int k = 2; k >= 0 && !rc; k--) {
            if (!cur[k].tlog) continue;
            if (i == n - 1) { /* initial state for the last symbol */
                uint32_t nb = (uint32_t)(ct[k].dnb[c[k]] + (1 << 15)) >> 16;
                uint32_t value = (nb << 16) - (uint32_t)ct[k].dnb[c[k]];
                x[k] = ct[k].st[(int32_t)(value >> nb) + ct[k].dfs[c[k]]];
            } else {
                uint32_t nb, ns = enc_state(&ct[k], x[k], c[k], &nb);
                rc = fw_put(&w, x[k] & ((1u << nb) - 1), (int)nb);
                x[k] = ns;
            }
        }
        for (int k = 0; k < 3 && !rc; k++) rc = fw_put(&w, f[k] - vcode_base(c[k]), (int)vcode_xbits(c[k]));
    }
    for (int k = 2; k >= 0 && !rc; k--) if (cur[k].tlog) rc = fw_put(&w, x[k] - (1u << cur[k].tlog), cur[k].tlog);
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
        if (!rc) for (int k = 0; k < 3; k++) g_prev[k] = cur[k];
    }
    free(hdr.p); free(str.p); free(raw.p); free(ct);
    return rc ? -1 : 0;
}
