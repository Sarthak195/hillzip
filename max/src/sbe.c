/* sbe.c: static planar back end, see sbe.h. rANS with 64-bit states and 32-bit renormalisation words, two states
 * interleaved (symbol i uses state i & 1). The encoder codes the symbols in reverse and pushes words backwards, so the
 * decoder reads the words forward. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sbe.h"

#define RL (1ull << 31)
#ifndef RMIN
#define RMIN 9  /* the encoder picks the table precision from RMIN to RMAX bits per stream */
#endif
#define RMAX 15

size_t sbe_bound(size_t n) { return 3 * n + 4 * (size_t)SBE_MAXSYM + 64; }

/* ---- bit packing of the frequency table (LSB first) ---- */
typedef struct { uint8_t *p; size_t cap, pos; uint64_t acc; int nb, err; } bw_t;
static void bw_put(bw_t *b, uint32_t v, int n) {
    b->acc |= (uint64_t)v << b->nb; b->nb += n;
    while (b->nb >= 8) {
        if (b->pos >= b->cap) { b->err = 1; return; }
        b->p[b->pos++] = (uint8_t)b->acc; b->acc >>= 8; b->nb -= 8;
    }
}
static void bw_flush(bw_t *b) {
    if (b->nb > 0) { if (b->pos >= b->cap) { b->err = 1; return; } b->p[b->pos++] = (uint8_t)b->acc; b->acc = 0; b->nb = 0; }
}
static int ilog2u(uint32_t u) { return 31 - __builtin_clz(u); }
static void put_eg(bw_t *b, uint32_t v, int k) { /* Elias-gamma of (v >> k) + 1, then the low k bits */
    uint32_t u = (v >> k) + 1; int nb = ilog2u(u);
    bw_put(b, 1u << nb, nb + 1);
    if (nb) bw_put(b, u & ((1u << nb) - 1), nb);
    if (k) bw_put(b, v & ((1u << k) - 1), k);
}
static int eg_bits(uint32_t v, int k) { return 2 * ilog2u((v >> k) + 1) + 1 + k; }

typedef struct { const uint8_t *p; size_t n, pos; uint64_t acc; int nb, err; } br_t;
static uint32_t br_get(br_t *b, int n) {
    while (b->nb < n) {
        if (b->pos >= b->n) { b->err = 1; return 0; }
        b->acc |= (uint64_t)b->p[b->pos++] << b->nb; b->nb += 8;
    }
    uint32_t v = (uint32_t)(b->acc & ((1ull << n) - 1));
    b->acc >>= n; b->nb -= n;
    return v;
}
static uint32_t get_eg(br_t *b, int k) {
    int nb = 0;
    while (!br_get(b, 1)) { if (b->err || ++nb > 18) { b->err = 1; return 0; } }
    uint32_t u = 1u << nb;
    if (nb) u |= br_get(b, nb);
    uint32_t v = (u - 1) << k;
    if (k) v |= br_get(b, k);
    return v;
}

/* ---- frequency normalisation: counts -> frequencies summing to TOT, each used symbol >= 1 ---- */
static unsigned norm_freq(const uint32_t *cnt, unsigned nsym, size_t n, uint16_t *f, uint32_t TOT) {
    unsigned nz = 0; int64_t sum = 0;
    for (unsigned s = 0; s < nsym; s++) {
        if (!cnt[s]) { f[s] = 0; continue; }
        nz++;
        uint64_t v = ((uint64_t)cnt[s] * TOT + n / 2) / n;
        if (v < 1) v = 1;
        if (v > TOT - 1) v = TOT - 1;
        f[s] = (uint16_t)v; sum += (int64_t)v;
    }
    int64_t diff = (int64_t)TOT - sum;
    while (diff != 0) {
        int best = -1; double bv = 0;
        for (unsigned s = 0; s < nsym; s++) {
            if (!f[s]) continue;
            double v;
            if (diff > 0) v = (double)cnt[s] / ((double)f[s] + 0.5);          /* gain of one more */
            else { if (f[s] <= 1) continue; v = -(double)cnt[s] / ((double)f[s] - 0.5); } /* (negated) loss of one less */
            if (best < 0 || v > bv) { best = (int)s; bv = v; }
        }
        if (best < 0) break;
        if (diff > 0) { f[best]++; diff--; } else { f[best]--; diff++; }
    }
    return diff == 0 ? nz : 0;
}

static int table_k(const uint16_t *f, unsigned nsym, int *kbits) {
    int bestk = 0; int best = 1 << 30;
    for (int k = 0; k <= 15; k++) {
        int bits = 0; unsigned prev = 0;
        for (unsigned s = 0; s < nsym; s++) if (f[s]) { bits += eg_bits(s - prev, 0) + eg_bits((uint32_t)f[s] - 1, k); prev = s + 1; }
        if (bits < best) { best = bits; bestk = k; }
    }
    *kbits = bestk;
    return best;
}

double sbe_cost_bits(const uint32_t *h, unsigned nsym, size_t n, double scale) {
    unsigned nz = 0; double bits = 0;
    for (unsigned s = 0; s < nsym; s++) if (h[s]) { nz++; bits -= (double)h[s] * log2((double)h[s] / (double)n); }
    if (nz <= 1) return 24;
    bits *= scale;
    if (scale > 1.001) bits += 0.7213 * (double)(nz - 1) * scale; /* a sample's entropy is biased low */
    double tb = nz * (3.0 + (nz < 4096 ? log2(4096.0 / nz) : 0.0)) + 4;
    double r = bits + tb + 128 + 8;
    if (nsym <= 256 && (double)n * scale * 8 + 8 < r) return (double)n * scale * 8 + 8;
    return r;
}

static void put_le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t ld_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int sbe_encode(const uint16_t *sym, size_t n, unsigned nsym, uint8_t *out, size_t cap, size_t *outn) {
    if (nsym < 1 || nsym > SBE_MAXSYM || cap < sbe_bound(n)) return -1;
    uint32_t *cnt = (uint32_t *)calloc(nsym, sizeof *cnt);
    uint16_t *f = (uint16_t *)malloc(nsym * sizeof *f);
    if (!cnt || !f) { free(cnt); free(f); return -1; }
    for (size_t i = 0; i < n; i++) {
        if (sym[i] >= nsym) { free(cnt); free(f); return -1; }
        cnt[sym[i]]++;
    }
    unsigned nz = 0, first = 0;
    for (unsigned s = 0; s < nsym; s++) if (cnt[s]) { if (!nz) first = s; nz++; }
    if (n == 0 || nz <= 1) {
        out[0] = 0; out[1] = (uint8_t)first; out[2] = (uint8_t)(first >> 8); *outn = 3;
        free(cnt); free(f); return 0;
    }
    /* the table precision (probability bits) that gives the smallest table plus payload */
    int r = RMAX; double bestbits = 1e300;
    for (int rr = RMIN; rr <= RMAX; rr++) {
        if (nz > (1u << rr) || norm_freq(cnt, nsym, n, f, 1u << rr) != nz) continue;
        int kk; double bits = table_k(f, nsym, &kk);
        for (unsigned s = 0; s < nsym; s++) if (cnt[s]) bits += (double)cnt[s] * ((double)rr - log2((double)f[s]));
        if (bits < bestbits) { bestbits = bits; r = rr; }
    }
    const uint32_t TOT = 1u << r;
    if (norm_freq(cnt, nsym, n, f, TOT) != nz) { free(cnt); free(f); return -1; }
    free(cnt);
    int k; table_k(f, nsym, &k);
    uint8_t *tb = (uint8_t *)malloc(4 * (size_t)nsym + 16);
    uint32_t *words = (uint32_t *)malloc((n + 8) * sizeof *words);
    uint32_t *cum = (uint32_t *)malloc((nsym + 1) * sizeof *cum);
    if (!tb || !words || !cum) { free(tb); free(words); free(cum); free(f); return -1; }
    bw_t bw = { tb, 4 * (size_t)nsym + 16, 0, 0, 0, 0 };
    bw_put(&bw, (uint32_t)k, 4);
    unsigned prev = 0;
    for (unsigned s = 0; s < nsym; s++) if (f[s]) { put_eg(&bw, s - prev, 0); put_eg(&bw, (uint32_t)f[s] - 1, k); prev = s + 1; }
    bw_flush(&bw);
    cum[0] = 0;
    for (unsigned s = 0; s < nsym; s++) cum[s + 1] = cum[s] + f[s];
    uint64_t x0 = RL, x1 = RL;
    uint32_t *wp = words + n + 8;
    for (size_t i = n; i-- > 0;) {
        unsigned s = sym[i]; uint64_t fs = f[s], *X = (i & 1) ? &x1 : &x0;
        uint64_t xmax = ((RL >> r) << 32) * fs;
        if (*X >= xmax) { *--wp = (uint32_t)*X; *X >>= 32; }
        *X = ((*X / fs) << r) + (*X % fs) + cum[s];
    }
    *--wp = (uint32_t)(x1 >> 32); *--wp = (uint32_t)x1;
    *--wp = (uint32_t)(x0 >> 32); *--wp = (uint32_t)x0;
    size_t nw = (size_t)(words + n + 8 - wp), total = 1 + bw.pos + 4 * nw;
    int ok = !bw.err;
    if (ok && nsym <= 256 && 1 + n <= total) { /* stored: the table does not pay */
        out[0] = 1;
        for (size_t i = 0; i < n; i++) out[1 + i] = (uint8_t)sym[i];
        *outn = 1 + n;
    } else if (ok) {
        out[0] = (uint8_t)(2 | (r - 9) << 2); memcpy(out + 1, tb, bw.pos);
        uint8_t *o = out + 1 + bw.pos;
        for (size_t i = 0; i < nw; i++) put_le32(o + 4 * i, wp[i]);
        *outn = total;
    }
    free(tb); free(words); free(cum); free(f);
    return ok ? 0 : -1;
}

typedef struct { uint16_t sym, f, bias, pad; } de_t;

int sbe_decode(const uint8_t *in, size_t in_n, uint16_t *sym, size_t n, unsigned nsym, size_t *used) {
    if (nsym < 1 || nsym > SBE_MAXSYM || in_n < 1) return -1;
    unsigned mode = in[0] & 3, r = 9 + (in[0] >> 2), TOT = r <= RMAX ? 1u << r : 0;
    if ((mode == 0 || mode == 1) && in[0] >> 2) return -1;
    if (mode == 0) {
        if (in_n < 3) return -1;
        unsigned v = in[1] | (unsigned)in[2] << 8;
        if (v >= nsym) return -1;
        for (size_t i = 0; i < n; i++) sym[i] = (uint16_t)v;
        *used = 3; return 0;
    }
    if (mode == 1) {
        if (nsym > 256 || in_n - 1 < n) return -1;
        for (size_t i = 0; i < n; i++) {
            if (in[1 + i] >= nsym) return -1;
            sym[i] = in[1 + i];
        }
        *used = 1 + n; return 0;
    }
    if (mode != 2) return -1;
    br_t br = { in + 1, in_n - 1, 0, 0, 0, 0 };
    int k = (int)br_get(&br, 4);
    if (r < RMIN || r > RMAX) { return -1; }
    de_t *de = (de_t *)malloc(TOT * sizeof *de);
    if (!de) return -1;
    unsigned s = 0, sum = 0;
    while (sum < TOT && !br.err) {
        s += get_eg(&br, 0);
        if (br.err || s >= nsym) { br.err = 1; break; }
        unsigned fs = get_eg(&br, k) + 1;
        if (br.err || fs > TOT - sum) { br.err = 1; break; }
        for (unsigned j = 0; j < fs; j++) { de[sum + j].sym = (uint16_t)s; de[sum + j].f = (uint16_t)fs; de[sum + j].bias = (uint16_t)j; de[sum + j].pad = 0; }
        sum += fs; s++;
    }
    if (br.err || sum != TOT) { free(de); return -1; }
    const uint8_t *p = in + 1 + br.pos, *end = in + in_n;
    if (end - p < 16) { free(de); return -1; }
    uint64_t x0 = (uint64_t)ld_le32(p) | (uint64_t)ld_le32(p + 4) << 32;
    uint64_t x1 = (uint64_t)ld_le32(p + 8) | (uint64_t)ld_le32(p + 12) << 32;
    p += 16;
    size_t i = 0;
    for (; i + 1 < n; i += 2) {
        de_t e = de[x0 & (TOT - 1)];
        sym[i] = e.sym; x0 = (uint64_t)e.f * (x0 >> r) + e.bias;
        if (x0 < RL) { if (end - p < 4) { free(de); return -1; } x0 = x0 << 32 | ld_le32(p); p += 4; }
        e = de[x1 & (TOT - 1)];
        sym[i + 1] = e.sym; x1 = (uint64_t)e.f * (x1 >> r) + e.bias;
        if (x1 < RL) { if (end - p < 4) { free(de); return -1; } x1 = x1 << 32 | ld_le32(p); p += 4; }
    }
    if (i < n) {
        de_t e = de[x0 & (TOT - 1)];
        sym[i] = e.sym; x0 = (uint64_t)e.f * (x0 >> r) + e.bias;
        if (x0 < RL) { if (end - p < 4) { free(de); return -1; } x0 = x0 << 32 | ld_le32(p); p += 4; }
    }
    free(de);
    if (x0 != RL || x1 != RL) return -1;
    *used = (size_t)(p - in);
    return 0;
}

/* ---- context-coded stream ---- */
#define MC_RMIN 10
#define MC_RMAX 12

size_t sbe_mc_bound(size_t n, unsigned nsym, unsigned nctx) { return 5 * n + 4 * (size_t)nsym * nctx + 64; }

int sbe_mc_encode(const uint16_t *sym, const uint8_t *ctx, size_t n, unsigned nsym, unsigned nctx, uint8_t *out, size_t cap, size_t *outn) {
    if (nsym < 1 || nsym > 8192 || nctx < 1 || nctx > SBE_MC_MAXCTX || cap < sbe_mc_bound(n, nsym, nctx)) return -1;
    size_t ncnt = (size_t)nctx * nsym;
    uint32_t *cnt = (uint32_t *)calloc(ncnt, sizeof *cnt);
    uint16_t *f = (uint16_t *)calloc(ncnt, sizeof *f);
    size_t *tot = (size_t *)calloc(nctx, sizeof *tot);
    uint32_t *words = (uint32_t *)malloc((n + 8) * sizeof *words);
    uint8_t *tb = (uint8_t *)malloc(4 * ncnt + 64);
    if (!cnt || !f || !tot || !words || !tb) { free(cnt); free(f); free(tot); free(words); free(tb); return -1; }
    int rc = -1;
    for (size_t i = 0; i < n; i++) {
        if (sym[i] >= nsym || ctx[i] >= nctx) goto done;
        cnt[(size_t)ctx[i] * nsym + sym[i]]++; tot[ctx[i]]++;
    }
    int r = MC_RMAX; double bestbits = 1e300;
    for (int rr = MC_RMIN; rr <= MC_RMAX; rr++) {
        double bits = 0; int okr = 1;
        for (unsigned c = 0; c < nctx && okr; c++) {
            if (!tot[c]) continue;
            unsigned nz = 0; for (unsigned s = 0; s < nsym; s++) nz += cnt[(size_t)c * nsym + s] != 0;
            if (nz > (1u << rr) || norm_freq(cnt + (size_t)c * nsym, nsym, tot[c], f + (size_t)c * nsym, 1u << rr) != nz) { okr = 0; break; }
            int kk; bits += table_k(f + (size_t)c * nsym, nsym, &kk) + 5;
            for (unsigned s = 0; s < nsym; s++) { uint32_t q = cnt[(size_t)c * nsym + s]; if (q) bits += (double)q * ((double)rr - log2((double)f[(size_t)c * nsym + s])); }
        }
        if (okr && bits < bestbits) { bestbits = bits; r = rr; }
    }
    if (bestbits >= 1e300) goto done;
    const uint32_t TOT = 1u << r;
    bw_t bw = { tb, 4 * ncnt + 64, 0, 0, 0, 0 };
    bw_put(&bw, (uint32_t)(r - MC_RMIN), 2);
    for (unsigned c = 0; c < nctx; c++) {
        uint16_t *fc = f + (size_t)c * nsym;
        if (!tot[c]) { bw_put(&bw, 0, 1); continue; }
        if (norm_freq(cnt + (size_t)c * nsym, nsym, tot[c], fc, TOT) == 0) goto done;
        bw_put(&bw, 1, 1);
        int k; table_k(fc, nsym, &k);
        bw_put(&bw, (uint32_t)k, 4);
        unsigned prev = 0;
        for (unsigned s = 0; s < nsym; s++) if (fc[s]) { put_eg(&bw, s - prev, 0); put_eg(&bw, (uint32_t)fc[s] - 1, k); prev = s + 1; }
    }
    bw_flush(&bw);
    if (bw.err) goto done;
    /* cumulative tables, one per context */
    uint32_t *cm = (uint32_t *)malloc(ncnt * sizeof *cm);
    if (!cm) goto done;
    for (unsigned c = 0; c < nctx; c++) { uint32_t a = 0; for (unsigned s = 0; s < nsym; s++) { cm[(size_t)c * nsym + s] = a; a += f[(size_t)c * nsym + s]; } }
    uint64_t x = RL;
    uint32_t *wp = words + n + 8;
    for (size_t i = n; i-- > 0;) {
        size_t ix = (size_t)ctx[i] * nsym + sym[i];
        uint64_t fs = f[ix];
        uint64_t xmax = ((RL >> r) << 32) * fs;
        if (x >= xmax) { *--wp = (uint32_t)x; x >>= 32; }
        x = ((x / fs) << r) + (x % fs) + cm[ix];
    }
    free(cm);
    *--wp = (uint32_t)(x >> 32); *--wp = (uint32_t)x;
    size_t nw = (size_t)(words + n + 8 - wp);
    memcpy(out, tb, bw.pos);
    uint8_t *o = out + bw.pos;
    for (size_t i = 0; i < nw; i++) put_le32(o + 4 * i, wp[i]);
    *outn = bw.pos + 4 * nw;
    rc = 0;
done:
    free(cnt); free(f); free(tot); free(words); free(tb);
    return rc;
}

int sbe_mc_open(sbe_mc *d, const uint8_t *in, size_t in_n, unsigned nsym, unsigned nctx) {
    memset(d, 0, sizeof *d);
    if (nsym < 1 || nsym > 8192 || nctx < 1 || nctx > SBE_MC_MAXCTX) return -1;
    br_t br = { in, in_n, 0, 0, 0, 0 };
    unsigned r = MC_RMIN + br_get(&br, 2);
    if (br.err || r > MC_RMAX) return -1;
    const unsigned TOT = 1u << r;
    const unsigned pk = nsym <= 64;
    void *de = malloc((size_t)nctx * TOT * (pk ? sizeof(uint32_t) : sizeof(sbe_de)));
    if (!de) return -1;
    for (unsigned c = 0; c < nctx; c++) {
        sbe_de *dc = (sbe_de *)de + ((size_t)c << r);
        uint32_t *dp = (uint32_t *)de + ((size_t)c << r);
        if (!br_get(&br, 1)) { /* an unused context: any symbol, never selected by a valid stream */
            for (unsigned j = 0; j < TOT; j++) {
                if (pk) dp[j] = (TOT << 13) | j;
                else { dc[j].sym = 0; dc[j].f = (uint16_t)TOT; dc[j].bias = (uint16_t)j; dc[j].pad = 0; }
            }
            continue;
        }
        int k = (int)br_get(&br, 4);
        unsigned s = 0, sum = 0;
        while (sum < TOT && !br.err) {
            s += get_eg(&br, 0);
            if (br.err || s >= nsym) { br.err = 1; break; }
            unsigned fs = get_eg(&br, k) + 1;
            if (br.err || fs > TOT - sum) { br.err = 1; break; }
            if (pk) for (unsigned j = 0; j < fs; j++) dp[sum + j] = (s << 26) | (fs << 13) | j;
            else for (unsigned j = 0; j < fs; j++) { dc[sum + j].sym = (uint16_t)s; dc[sum + j].f = (uint16_t)fs; dc[sum + j].bias = (uint16_t)j; dc[sum + j].pad = 0; }
            sum += fs; s++;
        }
        if (br.err || sum != TOT) { free(de); return -1; }
    }
    if (br.err) { free(de); return -1; }
    const uint8_t *p = in + br.pos, *end = in + in_n;
    if (end - p < 8) { free(de); return -1; }
    d->x = (uint64_t)ld_le32(p) | (uint64_t)ld_le32(p + 4) << 32;
    d->p = p + 8; d->end = end; d->de = de; d->r = r; d->pk = pk;
    return 0;
}

void sbe_mc_close(sbe_mc *d) { free(d->de); d->de = NULL; }

int sbe_mc_finish(const sbe_mc *d, const uint8_t *in, size_t *used) {
    if (d->err || d->x != RL) return -1;
    *used = (size_t)(d->p - in);
    return 0;
}
