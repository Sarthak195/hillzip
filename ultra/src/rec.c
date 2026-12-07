/* rec.c: typed record coder, see rec.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "rec.h"
#include "sbe.h"

#define REC_LMAX 4096        /* longest record length looked for */
#define REC_LMIN 9           /* shortest: shorter strides are the element sizes of the generic coder's word filters */
#define REC_MINN 65536u      /* smallest input considered */
#define REC_MINRATE 0.18     /* repeat rate at the record length, at least */
#define REC_MAXPX 0.965      /* the column proxy must be at most this fraction of the order-0 entropy */
#define REC_MAXREGION ((size_t)256 << 20) /* largest region coded */
#define REC_NCAND 12         /* stride candidates (by repeat rate) judged by the column-entropy proxy */
#define CS 20                /* cost entries per column in the plan */
#define REC_DMAX 4096        /* largest value dictionary */
#ifndef REC_FLD_BITS
#define REC_FLD_BITS 40.0    /* planning cost of a field header */
#endif
#ifndef REC_PASSF
#define REC_PASSF 1.10       /* the planner prices a pass-through byte at this multiple of its cheapest typed order-0 cost */
#endif
#define REC_TRIAL_BYTES ((size_t)256 * 1024) /* the generic coder is tried on about this many bytes of records */
#define REC_SAMPLE_BYTES ((size_t)6 << 20) /* the planning looks at up to this many bytes of records, and at most */
#define REC_SAMPLE_RECS 32768 /* this many records (all of a short table) */

enum { OP_PASS = 0, OP_RAW = 1, OP_DELTA = 2, OP_LB = 3, OP_DICT = 4 };

#ifdef HZ_REC_DEBUG
static double tnow(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec; }
#define DBG(...) fprintf(stderr, __VA_ARGS__)
#else
#define DBG(...) ((void)0)
#endif

/* ---- little-endian field access ---- */
static inline uint64_t ldv(const uint8_t *p, int w) {
    switch (w) {
    case 1: return p[0];
    case 2: return (uint64_t)p[0] | (uint64_t)p[1] << 8;
    case 4: return (uint64_t)p[0] | (uint64_t)p[1] << 8 | (uint64_t)p[2] << 16 | (uint64_t)p[3] << 24;
    default: {
        uint64_t v = 0;
        for (int k = 7; k >= 0; k--) v = v << 8 | p[k];
        return v;
    }
    }
}
static inline void stv(uint8_t *p, uint64_t v, int w) {
    switch (w) {
    case 1: p[0] = (uint8_t)v; break;
    case 2: p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); break;
    case 4: p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); break;
    default: for (int k = 0; k < 8; k++) p[k] = (uint8_t)(v >> (8 * k)); break;
    }
}
static inline uint64_t bswapw(uint64_t v, int w) {
    switch (w) { case 2: return __builtin_bswap16((uint16_t)v); case 4: return __builtin_bswap32((uint32_t)v); case 8: return __builtin_bswap64(v); default: return v; }
}
static inline uint64_t wmask(int w) { return w >= 8 ? ~0ull : (1ull << (8 * w)) - 1; }
static inline int64_t sext(uint64_t d, int w) { int sh = 64 - 8 * w; return (int64_t)(d << sh) >> sh; }
static inline unsigned lb_nsym(int w) { return 8 + (8 * (unsigned)w - 3) * 4; }

/* ---- output buffer ---- */
typedef struct { uint8_t *p; size_t n, cap; int err; } obuf;
static void ob_need(obuf *o, size_t k) {
    if (o->err) return;
    if (o->cap - o->n >= k) return;
    size_t nc = o->cap ? o->cap : 4096;
    while (nc - o->n < k) nc *= 2;
    uint8_t *np = (uint8_t *)realloc(o->p, nc);
    if (!np) { o->err = 1; return; }
    o->p = np; o->cap = nc;
}
static void ob_put(obuf *o, const uint8_t *s, size_t k) { ob_need(o, k); if (!o->err) { memcpy(o->p + o->n, s, k); o->n += k; } }
static void ob_varint(obuf *o, uint64_t v) {
    uint8_t t[10]; int k = 0;
    while (v >= 0x80) { t[k++] = (uint8_t)(v | 0x80); v >>= 7; }
    t[k++] = (uint8_t)v;
    ob_put(o, t, (size_t)k);
}
static int get_varint(const uint8_t **pp, const uint8_t *end, uint64_t *v) {
    uint64_t r = 0; int sh = 0;
    while (*pp < end && sh < 64) {
        uint8_t b = *(*pp)++;
        r |= (uint64_t)(b & 0x7F) << sh;
        if (!(b & 0x80)) { *v = r; return 0; }
        sh += 7;
    }
    return -1;
}

/* ---- symbol streams of one field ---- */
typedef struct { uint16_t *a[8]; unsigned nsym[8]; int ns; uint8_t *ex; uint64_t exbits; size_t cap; } fx_t;

static int fx_alloc(fx_t *x, size_t m, int nplanes, int lb) { /* planes 0..nplanes-1, and the extra-bits buffer of the log-bucket op when lb */
    memset(x, 0, sizeof *x);
    x->cap = m;
    for (int k = 0; k < nplanes; k++) { x->a[k] = (uint16_t *)malloc((m + 1) * sizeof(uint16_t)); if (!x->a[k]) return -1; }
    if (!lb) return 0;
    x->ex = (uint8_t *)malloc(m * 8 + 16);
    return x->ex ? 0 : -1;
}
static void fx_free(fx_t *x) { for (int k = 0; k < 8; k++) free(x->a[k]); free(x->ex); }

static inline void ex_put(fx_t *x, uint64_t v, int n) { /* n <= 61 bits, LSB first; ex is zeroed first */
    while (n > 0) {
        size_t byte = (size_t)(x->exbits >> 3); int sh = (int)(x->exbits & 7), take = 8 - sh;
        if (take > n) take = n;
        x->ex[byte] |= (uint8_t)((v & ((1u << take) - 1)) << sh);
        x->exbits += (uint64_t)take; v >>= take; n -= take;
    }
}

/* Streams of the field at column b[0], stride L, over nch chunks of `chunk` consecutive records whose starts are
 * cstride records apart (a full pass is one chunk). The delta chain restarts in every chunk. */
static void fx_make(const uint8_t *b, size_t nch, size_t chunk, size_t cstride, size_t L, int w, int op, int be, fx_t *x) {
    uint64_t mask = wmask(w);
    x->exbits = 0;
    if (op == OP_RAW) {
        x->ns = w;
        for (int k = 0; k < w; k++) {
            x->nsym[k] = 256;
            uint16_t *a = x->a[k]; size_t i = 0;
            for (size_t c = 0; c < nch; c++) {
                const uint8_t *s = b + k + c * cstride * L;
                for (size_t j = 0; j < chunk; j++) a[i++] = s[j * L];
            }
        }
    } else if (op == OP_DELTA) {
        x->ns = w;
        for (int k = 0; k < w; k++) x->nsym[k] = 256;
        size_t i = 0;
        for (size_t c = 0; c < nch; c++) {
            const uint8_t *s = b + c * cstride * L; uint64_t prev = 0;
            for (size_t j = 0; j < chunk; j++, i++) {
                uint64_t v = ldv(s + j * L, w), d;
                if (be) v = bswapw(v, w);
                d = (v - prev) & mask;
                prev = v;
                for (int k = 0; k < w; k++) x->a[k][i] = (uint16_t)((d >> (8 * k)) & 255);
            }
        }
    } else { /* OP_LB */
        memset(x->ex, 0, x->cap * 8 + 16);
        x->ns = 1; x->nsym[0] = lb_nsym(w);
        uint16_t *a = x->a[0]; size_t i = 0;
        for (size_t c = 0; c < nch; c++) {
            const uint8_t *s = b + c * cstride * L; uint64_t prev = 0;
            for (size_t j = 0; j < chunk; j++, i++) {
                uint64_t v = ldv(s + j * L, w), d;
                if (be) v = bswapw(v, w);
                d = (v - prev) & mask;
                prev = v;
                int64_t sd = sext(d, w);
                uint64_t z = ((uint64_t)sd << 1) ^ (uint64_t)(sd >> 63);
                if (z < 8) a[i] = (uint16_t)z;
                else {
                    int nb = 64 - __builtin_clzll(z), ne = nb - 3;
                    a[i] = (uint16_t)(8 + (nb - 4) * 4 + (int)((z >> ne) & 3));
                    ex_put(x, z & ((1ull << ne) - 1), ne);
                }
            }
        }
    }
}

static double fx_cost(const fx_t *x, size_t m, double scale) {
    double bits = 0; uint32_t h[256];
    for (int k = 0; k < x->ns; k++) {
        unsigned ns = x->nsym[k];
        memset(h, 0, ns * sizeof h[0]);
        const uint16_t *a = x->a[k];
        for (size_t i = 0; i < m; i++) h[a[i]]++;
        bits += sbe_cost_bits(h, ns, m, scale);
    }
    return bits + (double)x->exbits * scale;
}

/* ---- value dictionary of a field ---- */
typedef struct { uint64_t *key; uint32_t *cnt, *tag; uint32_t gen; } dict_t;
#define DH_BITS 13
static int dict_init(dict_t *d) {
    d->key = (uint64_t *)malloc((1u << DH_BITS) * sizeof(uint64_t));
    d->cnt = (uint32_t *)malloc((1u << DH_BITS) * sizeof(uint32_t));
    d->tag = (uint32_t *)calloc((size_t)1 << DH_BITS, sizeof(uint32_t));
    d->gen = 0;
    return d->key && d->cnt && d->tag ? 0 : -1;
}
static void dict_free(dict_t *d) { free(d->key); free(d->cnt); free(d->tag); }

typedef struct { uint64_t key; uint32_t cnt; } kc_t;
static int kc_cmp(const void *a, const void *b) {
    uint64_t x = ((const kc_t *)a)->key, y = ((const kc_t *)b)->key;
    return x < y ? -1 : x > y;
}

/* Distinct values of the field over m records, sorted: fills sk (keys) and sc (counts). Returns the count, 0 when it
 * exceeds REC_DMAX. */
static unsigned dict_scan(dict_t *d, const uint8_t *b, size_t nch, size_t chunk, size_t cstride, size_t L, int w, uint64_t *sk, uint32_t *sc) {
    d->gen++;
    unsigned D = 0; const uint32_t msk = (1u << DH_BITS) - 1;
    for (size_t ii = 0; ii < nch * chunk; ii++) {
        uint64_t v = ldv(b + ((ii / chunk) * cstride + ii % chunk) * L, w);
        uint32_t h = (uint32_t)((v * 0x9E3779B97F4A7C15ull) >> (64 - DH_BITS));
        for (;;) {
            if (d->tag[h] != d->gen) {
                if (D >= REC_DMAX) return 0;
                d->tag[h] = d->gen; d->key[h] = v; d->cnt[h] = 1; D++; break;
            }
            if (d->key[h] == v) { d->cnt[h]++; break; }
            h = (h + 1) & msk;
        }
    }
    kc_t *t = (kc_t *)malloc((D ? D : 1) * sizeof *t);
    if (!t) return 0;
    unsigned j = 0;
    for (uint32_t h = 0; h <= msk; h++) if (d->tag[h] == d->gen) { t[j].key = d->key[h]; t[j].cnt = d->cnt[h]; j++; }
    qsort(t, D, sizeof *t, kc_cmp);
    for (unsigned i = 0; i < D; i++) { sk[i] = t[i].key; sc[i] = t[i].cnt; }
    free(t);
    return D;
}

/* Cost in bits of a dictionary field (index stream over m records plus the dictionary itself). */
static double dict_cost(const uint64_t *sk, const uint32_t *sc, unsigned D, size_t m, int w) {
    double bits = sbe_cost_bits(sc, D, m, 1.0);
    uint64_t mask = wmask(w);
    for (int k = 0; k < w; k++) {
        uint32_t h[256]; memset(h, 0, sizeof h);
        uint64_t prev = 0;
        for (unsigned j = 0; j < D; j++) { uint64_t dl = (sk[j] - prev) & mask; prev = sk[j]; h[(dl >> (8 * k)) & 255]++; }
        bits += sbe_cost_bits(h, 256, D, 1.0);
    }
    return bits + 16;
}

/* ---- detection ---- */
static double col_entropy_bits(const uint32_t *h, size_t n) {
    double bits = 0; unsigned nz = 0;
    for (int s = 0; s < 256; s++) if (h[s]) { nz++; bits -= (double)h[s] * log2((double)h[s] / (double)n); }
    return bits + 0.7213 * (double)(nz > 1 ? nz - 1 : 0);
}

/* Bits per byte of the best of {order-0, delta to the previous record} per column, with L as the record length. */
static double stride_proxy(const uint8_t *s, size_t len, unsigned L) {
    size_t m = len / L;
    if (m < 48) return 99;
    double total = 0;
    for (unsigned c = 0; c < L; c++) {
        uint32_t h0[256] = {0}, hd[256] = {0};
        const uint8_t *p = s + c;
        h0[p[0]]++;
        for (size_t i = 1; i < m; i++) { h0[p[i * L]]++; hd[(uint8_t)(p[i * L] - p[(i - 1) * L])]++; }
        double a = col_entropy_bits(h0, m), b = col_entropy_bits(hd, m - 1);
        total += a < b ? a : b;
    }
    return total / (double)(m * L);
}

typedef struct { unsigned L; size_t rb, re; } geom_t;

static int cmp_rate_desc(const void *a, const void *b) {
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b; /* (rate, lag) pairs */
    return x[0] < y[0] ? 1 : x[0] > y[0] ? -1 : (x[1] > y[1]) - (x[1] < y[1]);
}

static int detect(const uint8_t *in, size_t n, geom_t *g) {
    if (n < REC_MINN) return 0;
    size_t lmax = REC_LMAX; if (lmax > n / 16) lmax = n / 16;
    size_t W = 32768, s0 = (n - W - lmax) / 2;
    uint32_t *rate = (uint32_t *)calloc(lmax + 2, sizeof *rate);
    if (!rate) return -1;
    for (size_t L = 2; L <= lmax; L++) {
        const uint8_t *a = in + s0, *b = in + s0 + L; uint32_t c = 0;
        for (size_t i = 0; i < W; i++) c += (a[i] == b[i]);
        rate[L] = c;
    }
    uint32_t (*cand)[2] = (uint32_t (*)[2])malloc((lmax + 1) * sizeof *cand);
    if (!cand) { free(rate); return -1; }
    size_t nc = 0;
    for (size_t L = REC_LMIN; L <= lmax; L++)
        if ((double)rate[L] >= REC_MINRATE * (double)W && rate[L] >= rate[L - 1] && rate[L] >= rate[L + 1]) { cand[nc][0] = rate[L]; cand[nc][1] = (uint32_t)L; nc++; }
    qsort(cand, nc, sizeof *cand, cmp_rate_desc);
    if (nc > REC_NCAND) nc = REC_NCAND;
    /* judge the candidates by the proxy, then take the smallest one within 3% of the best */
    double px[REC_NCAND]; unsigned lag[REC_NCAND]; double best = 1e9;
    for (size_t i = 0; i < nc; i++) {
        unsigned L = cand[i][1]; lag[i] = L;
        size_t len = (size_t)L * 512; if (len < 262144) len = 262144; if (len > n) len = n;
        size_t st = (n - len) / 2;
        px[i] = stride_proxy(in + st, len, L);
        DBG("rec: cand L=%u rate=%.3f proxy=%.3f\n", L, (double)cand[i][0] / (double)W, px[i]);
        if (px[i] < best) best = px[i];
    }
    unsigned L = 0; double rate_c = 0;
    for (size_t i = 0; i < nc; i++)
        if (px[i] <= best * 1.03 + 0.005 && (!L || lag[i] < L)) { L = lag[i]; rate_c = (double)rate[lag[i]] / (double)W; }
    free(cand);
    if (!L || best > 6.0) { free(rate); return 0; }
    { /* the columns must be clearly cheaper than the bytes as a whole, or this is text-like data and not a table */
        size_t len = (size_t)L * 512; if (len < 262144) len = 262144; if (len > n) len = n;
        const uint8_t *w = in + (n - len) / 2; uint32_t h[256] = {0};
        for (size_t i = 0; i < len; i++) h[w[i]]++;
        double h0 = col_entropy_bits(h, len) / (double)len;
        DBG("rec: chosen L=%u rate=%.3f proxy %.3f h0 %.3f\n", L, rate_c, best, h0);
        if (best > REC_MAXPX * h0) { free(rate); return 0; }
    }
    free(rate);
    /* region: the longest run of blocks that repeat at lag L at least half as often as the central window */
    size_t B = (size_t)L * 4; if (B < 4096) B = 4096;
    size_t nb = n / B, bestrun = 0, bs = 0, run = 0, rs = 0;
    double thr = 0.5 * rate_c;
    for (size_t b = 0; b < nb; b++) {
        size_t lo = b * B, hi = lo + B; if (hi + L > n) hi = n - L;
        uint32_t c = 0;
        for (size_t i = lo; i < hi; i++) c += (in[i] == in[i + L]);
        if ((double)c >= thr * (double)B) { if (!run) rs = b; run++; if (run > bestrun) { bestrun = run; bs = rs; } }
        else run = 0;
    }
    if (bestrun * B < REC_MINN / 2 || bestrun * B < n / 4) return 0;
    if (bestrun * B > REC_MAXREGION) bestrun = REC_MAXREGION / B; /* bounds the memory of the planner and the coder */
    g->L = L; g->rb = bs * B; g->re = (bs + bestrun) * B;
    if (g->re + B > n && bs + bestrun == nb) g->re = n; /* the run reached the last full block */
    DBG("rec: L=%u region [%zu, %zu) of %zu\n", L, g->rb, g->re, n);
    return 1;
}

/* ---- planning: per column costs and a DP over the columns, for every rotation of the record start ---- */
typedef struct { uint8_t w, op, be; } fld_t;

typedef struct {
    unsigned L; size_t phase, M; int nf; fld_t *f;
} plan_t;

static int plan_make(const uint8_t *in, const geom_t *g, plan_t *pl, double *bpb) {
    const unsigned L = g->L;
    size_t len = g->re - g->rb, Me = len / L;
    if (Me < 64) return 0;
    size_t ms = REC_SAMPLE_BYTES / L; if (ms > REC_SAMPLE_RECS) ms = REC_SAMPLE_RECS; if (ms < 256) ms = 256; if (ms > Me - 2) ms = Me - 2;
    size_t mfull = Me - 2;
    size_t nch = ms >= 2048 ? 8 : 1, chunk = ms / nch, cstride = nch > 1 ? (mfull - chunk) / (nch - 1) : 0;
    ms = nch * chunk;
    size_t s0 = nch > 1 ? g->rb : g->rb + ((Me - 2 - ms) / 2) * L;
    double scale = (double)mfull / (double)ms;
    fx_t x; dict_t dd;
    if (fx_alloc(&x, ms, 8, 1) < 0 || dict_init(&dd) < 0) return -1;
    uint64_t *sk = (uint64_t *)malloc(REC_DMAX * sizeof *sk); uint32_t *sc = (uint32_t *)malloc(REC_DMAX * sizeof *sc);
    double *cost = (double *)malloc((size_t)L * CS * sizeof(double));
    if (!sk || !sc || !cost) return -1;
    /* cost layout per column: [0] raw byte, [1] delta byte, [2..5] LB w=1,2,4,8, [6..8] delta w=2,4,8, [9..11] dict w=2,4,8, [12] pass,
     * [13..15] LB big-endian w=2,4,8, [16..18] delta big-endian w=2,4,8 */
    const double INF = 1e18;
#define EVAL_COL(c) do {         double *cc = cost + (size_t)(c) * CS;         const uint8_t *b = in + s0 + (c);         fx_make(b, nch, chunk, cstride, L, 1, OP_RAW, 0, &x); cc[0] = fx_cost(&x, ms, scale);         fx_make(b, nch, chunk, cstride, L, 1, OP_DELTA, 0, &x); cc[1] = fx_cost(&x, ms, scale);         cc[12] = (cc[0] < cc[1] ? cc[0] : cc[1]) * REC_PASSF;         for (int wi = 0; wi < 4; wi++) {             int w = 1 << wi;             fx_make(b, nch, chunk, cstride, L, w, OP_LB, 0, &x); cc[2 + wi] = fx_cost(&x, ms, scale);             if (wi == 0) continue;             fx_make(b, nch, chunk, cstride, L, w, OP_DELTA, 0, &x); cc[5 + wi] = fx_cost(&x, ms, scale);             fx_make(b, nch, chunk, cstride, L, w, OP_LB, 1, &x); cc[12 + wi] = fx_cost(&x, ms, scale);             fx_make(b, nch, chunk, cstride, L, w, OP_DELTA, 1, &x); cc[15 + wi] = fx_cost(&x, ms, scale);             cc[8 + wi] = INF;             unsigned D = dict_scan(&dd, b, nch, chunk, cstride, L, w, sk, sc);             size_t nd = ms;             if (D && ms < mfull) { if (D <= ms / 4 + 64) { D = dict_scan(&dd, in + g->rb + (c), 1, mfull, 0, L, w, sk, sc); nd = mfull; } else D = 0; }             if (D) cc[8 + wi] = dict_cost(sk, sc, D, nd, w);         }     } while (0)
    /* a few columns first: when the arithmetic operations (delta, log bucket) win nearly everywhere, the data is an array
     * of numbers (image rows, samples) and not a table of records, which the generic coder's filters handle better */
    { int arith = 0, nprobe = L < 16 ? (int)L : 16;
      for (int i = 0; i < nprobe; i++) {
          unsigned c = (unsigned)((size_t)i * L / (size_t)nprobe);
          EVAL_COL(c);
          const double *cc = cost + (size_t)c * CS;
          double other = cc[0], arm = cc[1];
          if (cc[2] < arm) arm = cc[2];
          for (int wi = 1; wi < 4; wi++) {
              double q = (double)(1 << wi), ar = cc[2 + wi] / q;
              if (cc[5 + wi] / q < ar) ar = cc[5 + wi] / q;
              if (cc[12 + wi] / q < ar) ar = cc[12 + wi] / q;
              if (cc[15 + wi] / q < ar) ar = cc[15 + wi] / q;
              if (ar < arm) arm = ar;
              if (cc[8 + wi] / q < other) other = cc[8 + wi] / q;
          }
          arith += arm < 0.9 * other;
      }
      DBG("rec: probe %d of %d columns arithmetic\n", arith, nprobe);
      if (arith * 100 >= 75 * nprobe) { free(sk); free(sc); free(cost); fx_free(&x); dict_free(&dd); return 0; }
    }
    for (unsigned c = 0; c < L; c++) EVAL_COL(c);
#ifdef HZ_REC_DEBUG
    if (L <= 64) for (unsigned c = 0; c < L; c++) { const double *cc = cost + (size_t)c * CS; DBG("  c%2u raw %7.0f d1 %7.0f lb %7.0f %7.0f %7.0f %7.0f dl %7.0f %7.0f %7.0f dict %7.0f %7.0f %7.0f pass %7.0f\n", c, cc[0] / 8, cc[1] / 8, cc[2] / 8, cc[3] / 8, cc[4] / 8, cc[5] / 8, cc[6] / 8, cc[7] / 8, cc[8] / 8, cc[9] / 8, cc[10] / 8, cc[11] / 8, cc[12] / 8); }
#endif
    /* DP for each rotation q: the record starts at column q */
    size_t qstep = L > 256 ? L / 256 : 1;
    double bestc = INF; unsigned bestq = 0;
    double *dp = (double *)malloc((L + 9) * sizeof *dp);
    uint8_t *ch = (uint8_t *)malloc(L + 9), *bch = (uint8_t *)malloc(L + 9); /* choice: w index << 4 | op, at the field's last column + 1 */
    if (!dp || !ch || !bch) return -1;
    for (unsigned q = 0; q < L; q += (unsigned)qstep) {
        for (unsigned j = 0; j <= L; j++) { dp[j] = INF; ch[j] = 0; }
        dp[0] = 0;
        for (unsigned j = 0; j < L; j++) {
            if (dp[j] >= INF) continue;
            unsigned c0 = (q + j) % L;
            for (int wi = 0; wi < 4; wi++) {
                unsigned w = 1u << wi;
                if (j + w > L) break;
                for (int vr = 0; vr < 7; vr++) { /* PASS, RAW, DELTA, LB, DICT, DELTA big-endian, LB big-endian */
                    double v; const double *cq = cost + (size_t)c0 * CS;
                    if (vr == 0) { if (wi) continue; v = cq[12]; }
                    else if (vr == 1) { v = 0; for (unsigned k = 0; k < w; k++) v += cost[(size_t)((c0 + k) % L) * CS]; }
                    else if (vr == 2) v = wi == 0 ? cq[1] : cq[5 + wi];
                    else if (vr == 3) v = cq[2 + wi];
                    else if (vr == 4) { if (!wi) continue; v = cq[8 + wi]; }
                    else if (vr == 5) { if (!wi) continue; v = cq[15 + wi]; }
                    else { if (!wi) continue; v = cq[12 + wi]; }
                    v += dp[j] + (vr == 0 ? 0.0 : REC_FLD_BITS);
                    if (v < dp[j + w]) { dp[j + w] = v; ch[j + w] = (uint8_t)(wi << 4 | vr); }
                }
            }
        }
        if (dp[L] < bestc) { bestc = dp[L]; bestq = q; memcpy(bch, ch, L + 1); }
    }
    /* trace back */
    fld_t *fl = (fld_t *)malloc((size_t)L * sizeof *fl); int nf = 0;
    if (!fl) return -1;
    for (unsigned j = L; j > 0;) {
        unsigned wi = bch[j] >> 4, vr = bch[j] & 15, w = 1u << wi;
        static const uint8_t vop[7] = { OP_PASS, OP_RAW, OP_DELTA, OP_LB, OP_DICT, OP_DELTA, OP_LB };
        fl[nf].w = (uint8_t)w; fl[nf].op = vop[vr]; fl[nf].be = vr >= 5; nf++;
        j -= w;
    }
    for (int i = 0; i < nf / 2; i++) { fld_t t = fl[i]; fl[i] = fl[nf - 1 - i]; fl[nf - 1 - i] = t; }
    free(sk); free(sc); free(cost); free(dp); free(ch); free(bch); fx_free(&x); dict_free(&dd);
    size_t typed = 0;
    for (int i = 0; i < nf; i++) if (fl[i].op != OP_PASS) typed += fl[i].w;
#ifdef HZ_REC_DEBUG
    { unsigned c = 0; for (int i = 0; i < nf; i++) { if (fl[i].op != OP_PASS || i == 0 || fl[i - 1].op != OP_PASS) DBG("  col %u w%u op %u be %u\n", (bestq + c) % L, fl[i].w, fl[i].op, fl[i].be); c += fl[i].w; } }
#endif
#ifdef HZ_REC_DEBUG
    { size_t hist[4][5][2] = {{{0}}}; for (int i = 0; i < nf; i++) hist[__builtin_ctz(fl[i].w)][fl[i].op][fl[i].be] += fl[i].w;
      for (int a = 0; a < 4; a++) for (int o = 0; o < 5; o++) for (int e = 0; e < 2; e++) if (hist[a][o][e]) DBG("  mix w%d op%d be%d: %zu bytes\n", 1 << a, o, e, hist[a][o][e]); }
#endif
    DBG("rec: plan q=%u cost=%.0f bytes typed=%zu of %u\n", bestq, bestc / 8, typed, L);
    if (typed * 4 < L) { free(fl); return 0; }
    *bpb = bestc / (double)(Me * L);
    pl->L = L; pl->phase = g->rb + bestq; pl->M = (g->re - pl->phase) / L; pl->nf = nf; pl->f = fl;
    return 1;
}

/* ---- payload ---- */
static int put_stream(obuf *o, const uint16_t *a, size_t m, unsigned nsym) {
    size_t cap = sbe_bound(m), got;
    ob_need(o, cap);
    if (o->err) return -1;
    if (sbe_encode(a, m, nsym, o->p + o->n, cap, &got) < 0) return -1;
    o->n += got;
    return 0;
}

struct rec_plan { plan_t pl; double bpb; size_t soff, slen; };

void rec_plan_free(rec_plan *rp) { if (rp) { free(rp->pl.f); free(rp); } }

int rec_plan_make(const uint8_t *in, size_t n, rec_plan **out) {
    geom_t g; plan_t pl; double bpb = 0;
#ifdef HZ_REC_DEBUG
    double t0 = tnow();
#endif
    int r = detect(in, n, &g);
#ifdef HZ_REC_DEBUG
    double t1 = tnow(); fprintf(stderr, "rec: detect %.3f s\n", t1 - t0);
#endif
    if (r <= 0) return r;
    r = plan_make(in, &g, &pl, &bpb);
#ifdef HZ_REC_DEBUG
    fprintf(stderr, "rec: plan %.3f s, %.3f bits per byte\n", tnow() - t1, bpb);
#endif
    if (r <= 0) return r;
    rec_plan *rp = (rec_plan *)malloc(sizeof *rp);
    if (!rp) { return -1; }
    rp->pl = pl; rp->bpb = bpb;
    size_t nrec = REC_TRIAL_BYTES / pl.L; if (nrec < 16) nrec = 16; if (nrec > pl.M) nrec = pl.M;
    rp->slen = nrec * pl.L; rp->soff = pl.phase + ((pl.M - nrec) / 2) * pl.L;
    *out = rp;
    return 1;
}

double rec_plan_bpb(const rec_plan *rp) { return rp->bpb; }
void rec_plan_trial(const rec_plan *rp, size_t *off, size_t *len) { *off = rp->soff; *len = rp->slen; }

int rec_plan_encode(const rec_plan *rp, const uint8_t *in, size_t n, uint8_t **pay, size_t *payn, uint8_t **rest, size_t *restn) {
    plan_t pl = rp->pl;
    const unsigned L = pl.L; const size_t M = pl.M, phase = pl.phase, tail = n - phase - M * L;
    fx_t x; dict_t dd; int bad = 0, np = 1, anylb = 0;
    for (int i = 0; i < pl.nf; i++) {
        if (pl.f[i].op == OP_LB) anylb = 1;
        else if (pl.f[i].op != OP_PASS && pl.f[i].w > np) np = pl.f[i].w; /* a dictionary that overflows falls back to the delta op */
    }
    if (fx_alloc(&x, M, np, anylb) < 0 || dict_init(&dd) < 0) { return -1; }
    uint64_t *sk = (uint64_t *)malloc(REC_DMAX * sizeof *sk); uint32_t *sc = (uint32_t *)malloc(REC_DMAX * sizeof *sc);
    uint16_t *idx = (uint16_t *)malloc((M + 1) * sizeof *idx);
    if (!sk || !sc || !idx) { return -1; }
    /* pass-through bytes */
    size_t P = 0;
    for (int i = 0; i < pl.nf; i++) if (pl.f[i].op == OP_PASS) P += pl.f[i].w;
    size_t rn = phase + tail + M * P;
    uint8_t *rb = (uint8_t *)malloc(rn ? rn : 1);
    if (!rb) { return -1; }
    memcpy(rb, in, phase); memcpy(rb + phase, in + phase + M * L, tail);
    /* merge pass-through runs in the header, and write the typed fields' streams after the header */
    uint8_t *hdrf = NULL; size_t hn = 0; obuf body = {0};
    hdrf = (uint8_t *)malloc((size_t)pl.nf * 12 + 16);
    if (!hdrf) { free(rb); return -1; }
    unsigned col = 0, poff = 0;
    for (int i = 0; i < pl.nf && !bad; ) {
        fld_t f = pl.f[i];
        if (f.op == OP_PASS) {
            unsigned run = 0; int j = i;
            while (j < pl.nf && pl.f[j].op == OP_PASS) { run += pl.f[j].w; j++; }
            hdrf[hn++] = 0;
            { uint64_t v = run; while (v >= 0x80) { hdrf[hn++] = (uint8_t)(v | 0x80); v >>= 7; } hdrf[hn++] = (uint8_t)v; }
            for (size_t k = 0; k < M; k++) memcpy(rb + phase + tail + k * P + poff, in + phase + k * L + col, run);
            col += run; poff += run; i = j; continue;
        }
        const uint8_t *b = in + phase + col; int w = f.w, op = f.op, be = f.be;
        size_t bn0 = body.n; (void)bn0;
        unsigned lw = (unsigned)__builtin_ctz((unsigned)w);
        if (op == OP_DICT) {
            unsigned D = dict_scan(&dd, b, 1, M, 0, L, w, sk, sc);
            if (!D) { op = OP_DELTA; be = 0; }
            else {
                hdrf[hn++] = (uint8_t)(OP_DICT | lw << 4);
                ob_varint(&body, D);
                uint64_t mask = wmask(w), prev = 0;
                for (int k = 0; k < w; k++) {
                    prev = 0;
                    for (unsigned j = 0; j < D; j++) { x.a[0][j] = (uint16_t)((((sk[j] - prev) & mask) >> (8 * k)) & 255); prev = sk[j]; }
                    if (put_stream(&body, x.a[0], D, 256) < 0) bad = 1;
                }
                for (size_t k = 0; k < M; k++) {
                    uint64_t v = ldv(b + k * L, w); unsigned lo = 0, hi = D; /* first key >= v */
                    while (lo < hi) { unsigned mid = (lo + hi) / 2; if (sk[mid] < v) lo = mid + 1; else hi = mid; }
                    idx[k] = (uint16_t)lo;
                }
                if (put_stream(&body, idx, M, D) < 0) bad = 1;
            }
        }
        if (op != OP_DICT) {
            hdrf[hn++] = (uint8_t)(op | lw << 4 | (unsigned)be << 6);
            fx_make(b, 1, M, 0, L, w, op, be, &x);
            for (int k = 0; k < x.ns; k++) if (put_stream(&body, x.a[k], M, x.nsym[k]) < 0) bad = 1;
            if (op == OP_LB) { size_t eb = (size_t)((x.exbits + 7) >> 3); ob_varint(&body, eb); ob_put(&body, x.ex, eb); }
        }
        DBG("  enc col %u w%d op %d: %zu bytes\n", col, w, op, body.n - bn0);
        col += (unsigned)w; i++;
    }
    /* header: hdrf holds one entry per field group; the count of entries differs from pl.nf after merging, so rewrite it */
    obuf out = {0};
    size_t ngroups = 0;
    for (size_t k = 0; k < hn;) { uint8_t t = hdrf[k++]; ngroups++; if ((t & 15) == 0) { while (hdrf[k] & 0x80) k++; k++; } }
    ob_varint(&out, L); ob_varint(&out, phase); ob_varint(&out, M); ob_varint(&out, ngroups);
    ob_put(&out, hdrf, hn); ob_put(&out, body.p, body.n);
    free(hdrf); free(body.p); free(sk); free(sc); free(idx); fx_free(&x); dict_free(&dd);
    if (bad || out.err) { free(out.p); free(rb); return -1; }
    *pay = out.p; *payn = out.n; *rest = rb; *restn = rn;
    return 1;
}

/* ---- decode ---- */
typedef struct { const uint8_t *p; size_t nbits, pos; int err; } bitrd;
static inline uint64_t brd(bitrd *b, int n) {
    if (b->pos + (size_t)n > b->nbits) { b->err = 1; return 0; }
    size_t st = b->pos >> 3; int sh = (int)(b->pos & 7);
    uint64_t v = 0, sz = (b->nbits + 7) >> 3;
    for (int j = 0; j < 5; j++) if (st + (size_t)j < sz) v |= (uint64_t)b->p[st + (size_t)j] << (8 * j);
    b->pos += (size_t)n;
    return (v >> sh) & ((1ull << n) - 1);
}
static inline uint64_t brd_long(bitrd *b, int n) { /* n <= 61 */
    if (n <= 32) return n ? brd(b, n) : 0;
    uint64_t lo = brd(b, 32), hi = brd(b, n - 32);
    return lo | hi << 32;
}

typedef struct { unsigned L, ng; size_t phase, M; const uint8_t *fp; size_t fn; } hdr_t;

/* Parses the header; computes P (pass-through bytes per record) and validates the field list. */
static int parse_hdr(const uint8_t *pay, size_t payn, size_t n, hdr_t *h, size_t *P, const uint8_t **after) {
    const uint8_t *p = pay, *end = pay + payn; uint64_t L, phase, M, ng;
    if (get_varint(&p, end, &L) || get_varint(&p, end, &phase) || get_varint(&p, end, &M) || get_varint(&p, end, &ng)) return -1;
    if (L < 2 || L > 65536 || M < 1 || phase > n || M > (n - phase) / L || ng < 1 || ng > L) return -1;
    h->L = (unsigned)L; h->phase = (size_t)phase; h->M = (size_t)M; h->ng = (unsigned)ng; h->fp = p;
    unsigned col = 0; size_t pp = 0;
    for (uint64_t i = 0; i < ng; i++) {
        if (p >= end) return -1;
        unsigned t = *p++, op = t & 15, lw = (t >> 4) & 3, be = t >> 6;
        if (t >> 7 || (be && ((op != OP_DELTA && op != OP_LB) || !lw))) return -1;
        if (op == OP_PASS) {
            uint64_t run;
            if (t >> 4 || get_varint(&p, end, &run) || run < 1 || run > L - col) return -1;
            col += (unsigned)run; pp += (size_t)run;
        } else {
            if (op > OP_DICT || (op == OP_DICT && lw == 0) || (1u << lw) > L - col) return -1;
            col += 1u << lw;
        }
    }
    if (col != L) return -1;
    h->fn = (size_t)(p - h->fp); *P = pp; *after = p;
    return 0;
}

size_t rec_rest_size(const uint8_t *pay, size_t payn, size_t n) {
    hdr_t h; size_t P; const uint8_t *after;
    if (parse_hdr(pay, payn, n, &h, &P, &after) < 0) return (size_t)-1;
    return n - h.M * (h.L - P);
}

int rec_decode(const uint8_t *pay, size_t payn, const uint8_t *rest, size_t restn, uint8_t *out, size_t n) {
    hdr_t h; size_t P; const uint8_t *p;
    if (parse_hdr(pay, payn, n, &h, &P, &p) < 0) return -1;
    const unsigned L = h.L; const size_t M = h.M, phase = h.phase, tail = n - phase - M * L;
    if (restn != n - M * (L - P)) return -1;
    const uint8_t *end = pay + payn, *fp = h.fp, *prest = rest + phase + tail;
    memcpy(out, rest, phase); memcpy(out + phase + M * L, rest + phase, tail);
    uint16_t *a[8] = {0}; int rc = -1;
    uint64_t *keys = (uint64_t *)malloc(2 * REC_DMAX * sizeof *keys), *dl = keys ? keys + REC_DMAX : NULL;
    if (!keys) return -1;
    for (int k = 0; k < 8; k++) {
        int need = 0; /* the widest field decides how many planes are needed */
        const uint8_t *q = h.fp;
        for (unsigned gi = 0; gi < h.ng && !need; gi++) {
            unsigned t = *q++, op = t & 15, lw = (t >> 4) & 3;
            if (op == OP_PASS) { while (*q++ & 0x80) {} continue; }
            if (op != OP_LB && op != OP_DICT && k < (1 << lw)) need = 1;
        }
        if (k == 0) need = 1;
        if (need) { a[k] = (uint16_t *)malloc((M + REC_DMAX + 1) * sizeof(uint16_t)); if (!a[k]) goto done; }
    }
    unsigned col = 0, poff = 0;
    for (unsigned gi = 0; gi < h.ng; gi++) {
        unsigned t = *fp++, op = t & 15, lw = (t >> 4) & 3, be = t >> 6;
        if (op == OP_PASS) {
            uint64_t run = 0; if (get_varint(&fp, pay + payn, &run)) goto fail;
            uint8_t *d = out + phase + col; const uint8_t *s = prest + poff;
            for (size_t i = 0; i < M; i++) memcpy(d + i * L, s + i * P, (size_t)run);
            col += (unsigned)run; poff += (unsigned)run; continue;
        }
        const int w = 1 << lw; const uint64_t mask = wmask(w);
        uint8_t *d = out + phase + col; size_t used;
        if (op == OP_RAW) {
            for (int k = 0; k < w; k++) {
                if (sbe_decode(p, (size_t)(end - p), a[0], M, 256, &used) < 0) goto fail;
                p += used;
                for (size_t i = 0; i < M; i++) d[i * L + (unsigned)k] = (uint8_t)a[0][i];
            }
        } else if (op == OP_DELTA) {
            for (int k = 0; k < w; k++) { if (sbe_decode(p, (size_t)(end - p), a[k], M, 256, &used) < 0) goto fail; p += used; }
            uint64_t prev = 0;
            for (size_t i = 0; i < M; i++) {
                uint64_t dv = 0;
                for (int k = 0; k < w; k++) dv |= (uint64_t)a[k][i] << (8 * k);
                prev = (prev + dv) & mask;
                stv(d + i * L, be ? bswapw(prev, w) : prev, w);
            }
        } else if (op == OP_LB) {
            if (sbe_decode(p, (size_t)(end - p), a[0], M, lb_nsym(w), &used) < 0) goto fail;
            p += used;
            uint64_t eb;
            if (get_varint(&p, end, &eb) || eb > (uint64_t)(end - p)) goto fail;
            bitrd br = { p, (size_t)eb * 8, 0, 0 };
            p += eb;
            uint64_t prev = 0;
            for (size_t i = 0; i < M; i++) {
                unsigned s = a[0][i]; uint64_t z;
                if (s < 8) z = s;
                else {
                    unsigned tt = s - 8, nb = 4 + (tt >> 2), ne = nb - 3;
                    z = (1ull << (nb - 1)) | ((uint64_t)(tt & 3) << ne) | brd_long(&br, (int)ne);
                }
                uint64_t dz = (z >> 1) ^ (0 - (z & 1));
                prev = (prev + dz) & mask;
                stv(d + i * L, be ? bswapw(prev, w) : prev, w);
            }
            if (br.err) goto fail;
        } else { /* OP_DICT */
            uint64_t D;
            if (get_varint(&p, end, &D) || D < 1 || D > REC_DMAX) goto fail;
            uint64_t prev = 0;
            memset(dl, 0, D * sizeof dl[0]);
            for (int k = 0; k < w; k++) {
                if (sbe_decode(p, (size_t)(end - p), a[0], D, 256, &used) < 0) goto fail;
                p += used;
                for (uint64_t j = 0; j < D; j++) dl[j] |= (uint64_t)a[0][j] << (8 * k);
            }
            for (uint64_t j = 0; j < D; j++) { prev = (prev + dl[j]) & mask; keys[j] = prev; }
            if (sbe_decode(p, (size_t)(end - p), a[0], M, (unsigned)D, &used) < 0) goto fail;
            p += used;
            for (size_t i = 0; i < M; i++) stv(d + i * L, keys[a[0][i]], w);
        }
        col += (unsigned)w;
    }
    rc = p == end ? 0 : -1;
    goto done;
fail:
    rc = -1;
done:
    for (int k = 0; k < 8; k++) free(a[k]);
    free(keys);
    return rc;
}
