/* num.c: numeric array coder, see num.h.
 *
 * Image payload (kind 1): byte 1, varint region offset, varint samples m, varint row width w, flags byte (bit 0 big-endian,
 * bit 1 signed, bits 2-3 context coarsening cs, bits 4-5 predictor mode), byte shift, varint low bits, varint length of the
 * rANS stream, the rANS stream (sbe_mc: the residual buckets, one table per context), then the raw bits of the residuals
 * (LSB first, to the end of the payload).
 *
 * A sample is read in the stated byte order, flipped to a signed order when signed, and shifted right by `shift` (the
 * low bits are the same constant `low` in every sample). It is predicted from the samples before it (rows of w):
 *   mode 0: the median edge detector;
 *   mode 1, 2: a normalised-LMS predictor with 10 or 14 taps over the neighbours in this and the two rows above, on the
 *              difference to the mean of the left and upper neighbours (integer arithmetic, so the decoder follows the
 *              encoder exactly).
 * The residual is zigzagged, z < 4 is its own symbol, and larger z is a bucket symbol (position of the leading bit and the
 * next two bits) plus the remaining bits raw. The context of a symbol is the log-class of a weighted sum of the magnitudes
 * of the residuals of the neighbours (left, above, above-left, above-right, two left, two above). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "num.h"
#include "sbe.h"

#define IMG_NSYM 64
#define IMG_NCTX 40
#define IMG_MINSAMP 32768u   /* smallest region coded */
#define IMG_WIN 256u         /* samples per window of the region search */
#define IMG_WMAX 8192u       /* widest row considered */
#define IMG_SAMPLE_W 32768u  /* samples the width search looks at */
#define IMG_COARSE 8192u
#define IMG_NCAND 8
#define IMG_TRIAL ((size_t)1 << 16)  /* samples of the caller's trial slice */
#define IMG_MODESAMP ((size_t)1 << 19) /* the predictor mode is judged on at most this many samples */
#define IMG_DICTMAX 8192 /* largest value dictionary */
#define NTAP 14

typedef struct { unsigned w, be, sg, shift, low, mode, cs; } ip_t;

struct num_plan { int kind; size_t off, m, n; ip_t ip; };

static const int8_t TDY[NTAP] = { 0, 1, 1, 1, 0, 2, 1, 1, 2, 2, 0, 1, 2, 0 };
static const int8_t TDX[NTAP] = { -1, 0, -1, 1, -2, 0, 2, -2, -1, 1, -3, 3, -2, -4 };
#define NLMS_K 167772 /* step size 0.01 in units of 2^-24 */
static const int MODE_TAPS[4] = { 0, 10, 14, 0 };

/* ---- varints ---- */
static void put_vi(uint8_t **p, uint64_t v) { while (v >= 128) { *(*p)++ = (uint8_t)(v | 128); v >>= 7; } *(*p)++ = (uint8_t)v; }
static int get_vi(const uint8_t **p, const uint8_t *end, uint64_t *v) {
    uint64_t r = 0; int sh = 0;
    while (*p < end && sh <= 56) { uint8_t b = *(*p)++; r |= (uint64_t)(b & 127) << sh; if (!(b & 128)) { *v = r; return 0; } sh += 7; }
    return -1;
}

/* ---- sample access ---- */
static inline unsigned rdx(const uint8_t *p, unsigned be) { return be ? (unsigned)p[0] << 8 | p[1] : (unsigned)p[0] | (unsigned)p[1] << 8; }

/* ---- detection ---- */
static inline unsigned abs16(unsigned a, unsigned b) { int d = (int16_t)(uint16_t)(a - b); return (unsigned)(d < 0 ? -d : d); }

/* mean |difference of neighbouring samples| (16-bit wraparound) of cnt samples at p in the given byte order */
static double l1_mean(const uint8_t *p, size_t cnt, unsigned be) {
    if (cnt < 2) return 1e9;
    uint64_t s = 0; unsigned prev = rdx(p, be);
    for (size_t i = 1; i < cnt; i++) { unsigned x = rdx(p + 2 * i, be); s += abs16(x, prev); prev = x; }
    return (double)s / (double)(cnt - 1);
}

static uint64_t lag_sad(const int32_t *x, size_t lo, size_t hi, size_t w) {
    uint64_t s = 0;
    for (size_t i = lo; i < hi; i++) { int d = x[i] - x[i - w]; s += (uint64_t)(d < 0 ? -d : d); }
    return s;
}
static double lag_mean(const int32_t *x, size_t cnt, size_t w) { return (double)lag_sad(x, w, cnt, w) / (double)(cnt - w); }

/* the row width (in samples) that makes vertical neighbours closest, 0 when none is convincing; same two-pass search as the
 * filters' (every width on a short stretch, the best few on the whole sample) */
static unsigned find_width(const int32_t *x, size_t cnt) {
    if (cnt < 4 * 64) return 0;
    double m1 = lag_mean(x, cnt, 1), bm = 1e30;
    unsigned wmax = (unsigned)(cnt / 4 < IMG_WMAX ? cnt / 4 : IMG_WMAX), bw = 0;
    size_t clo = wmax, chi = cnt < wmax + IMG_COARSE ? cnt : wmax + IMG_COARSE;
    uint64_t cs[IMG_NCAND]; unsigned cw[IMG_NCAND], nc = 0;
    for (unsigned w = 8; w <= wmax; w++) {
        uint64_t s = lag_sad(x, clo, chi, w);
        if (nc == IMG_NCAND && s >= cs[nc - 1]) continue;
        unsigned k = nc < IMG_NCAND ? nc++ : nc - 1;
        while (k > 0 && cs[k - 1] > s) { cs[k] = cs[k - 1]; cw[k] = cw[k - 1]; k--; }
        cs[k] = s; cw[k] = w;
    }
    for (unsigned k = 0; k < nc; k++) {
        double mw = lag_mean(x, cnt, cw[k]);
        if (mw < bm || (mw == bm && cw[k] < bw)) { bm = mw; bw = cw[k]; }
    }
    return bm < 1.5 * m1 ? bw : 0;
}

static unsigned distinct_count(const uint8_t *p, size_t cnt, unsigned be) {
    uint8_t *seen = (uint8_t *)calloc(65536, 1);
    unsigned d = 0;
    if (!seen) return 65536;
    for (size_t i = 0; i < cnt; i++) { unsigned v = rdx(p + 2 * i, be); d += !seen[v]; seen[v] = 1; }
    free(seen);
    return d;
}

/* Is in[0..n) (or a region of it) an array of 16-bit image samples? Fills the plan (not the mode and cs). */
static int img_detect(const uint8_t *in, size_t n, struct num_plan *P) {
    if (n < 2 * (size_t)IMG_MINSAMP) return 0;
    /* byte order and phase: the interpretation whose neighbouring samples are closest, on a stretch from the middle */
    size_t mid = (n / 2) & ~(size_t)1, cnt = 65536;
    if (mid < 2 * cnt + 4) cnt = (mid - 4) / 2;
    if (cnt < 4096) return 0;
    cnt &= ~(size_t)1;
    double l1[4]; unsigned bi = 0;
    for (unsigned k = 0; k < 4; k++) { l1[k] = l1_mean(in + mid - cnt + (k >> 1), cnt, k & 1); if (l1[k] < l1[bi]) bi = k; }
    /* a nearly as smooth interpretation that uses far fewer distinct values (a scaled image) is the right one */
    unsigned best_d = 0;
    for (unsigned k = 0; k < 4; k++) {
        if (k == bi || l1[k] > 1.1 * l1[bi]) continue;
        if (!best_d) best_d = distinct_count(in + mid - cnt + (bi >> 1), cnt, bi & 1);
        unsigned d = distinct_count(in + mid - cnt + (k >> 1), cnt, k & 1);
        if (d * 2 < best_d) { bi = k; best_d = d; }
    }
    double best = l1[bi]; unsigned bph = bi >> 1, bbe = bi & 1;
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: detect ph=%u be=%u l1=%.1f\n", bph, bbe, best);
    /* image-like: neighbours are much closer than distant samples */
    const uint8_t *bp = in + mid - cnt + bph;
    size_t K = cnt > 3 * 4099 ? 4099 : cnt / 3; uint64_t fs = 0;
    for (size_t i = 0; i + K < cnt; i++) fs += abs16(rdx(bp + 2 * i, bbe), rdx(bp + 2 * (i + K), bbe));
    double far = (double)fs / (double)(cnt - K);
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: detect far=%.1f\n", far);
    if (!(best < 0.35 * far)) return 0;
    /* the region: the longest run of windows (gaps of up to two windows allowed) whose samples are close to each other */
    size_t total = (n - bph) / 2, nwin = total / IMG_WIN;
    double T = 8.0 * best + 64.0; if (T > 0.6 * far) T = 0.6 * far;
    size_t bs = 0, be_ = 0, bl = 0; /* best run: first window, last window (inclusive), length */
    size_t rs = 0, last = 0; int inrun = 0; unsigned gap = 0;
    for (size_t k = 0; k <= nwin; k++) {
        int good = 0;
        if (k < nwin) good = l1_mean(in + bph + 2 * k * IMG_WIN, IMG_WIN, bbe) <= T;
        if (good) { if (!inrun) { rs = k; inrun = 1; } last = k; gap = 0; }
        else if (inrun && (++gap > 2 || k == nwin)) {
            if (last - rs + 1 > bl) { bl = last - rs + 1; bs = rs; be_ = last; }
            inrun = 0; gap = 0;
        }
    }
    if (!bl) return 0;
    size_t m = (be_ + 1 - bs) * IMG_WIN;
    if (be_ + 1 == nwin) m = total - bs * IMG_WIN;
    if (m < IMG_MINSAMP) return 0;
    P->off = bph + 2 * bs * IMG_WIN; P->m = m; P->n = n;
    const uint8_t *s = in + P->off;
    /* signed order: the samples straddle zero when they sit on both sides of the 16-bit wrap */
    size_t chi = 0, clo = 0, cn = 0;
    for (size_t i = 0; i < m; i += 7) { unsigned v = rdx(s + 2 * i, bbe); chi += v >= 0xC000u; clo += v < 0x4000u; cn++; }
    unsigned sg = chi * 100 > cn && clo * 100 > cn;
    /* constant low bits */
    unsigned v0 = rdx(s, bbe), orx = 0;
    for (size_t i = 1; i < m; i++) orx |= rdx(s + 2 * i, bbe) ^ v0;
    unsigned shift = orx ? (unsigned)__builtin_ctz(orx) : 0;
    if (shift > 12) shift = 12;
    P->ip.be = bbe; P->ip.sg = sg; P->ip.shift = shift;
    P->ip.low = (sg ? v0 ^ 0x8000u : v0) & ((1u << shift) - 1);
    /* the row width, from the middle of the region */
    size_t wc = m < IMG_SAMPLE_W ? m : IMG_SAMPLE_W, ws = (m - wc) / 2;
    int32_t *x = (int32_t *)malloc(wc * sizeof *x);
    if (!x) return -1;
    for (size_t i = 0; i < wc; i++) { unsigned v = rdx(s + 2 * (ws + i), bbe); x[i] = (int32_t)(sg ? v ^ 0x8000u : v); }
    unsigned w = find_width(x, wc);
    free(x);
    if (!w) return 0;
    P->ip.w = w; P->kind = 1;
    return 1;
}

/* ---- the sample loop, shared by the encoder and the decoder ---- */
static inline unsigned ctxclass(unsigned s3) {
    unsigned v = s3 + 1, lg = 31u - (unsigned)__builtin_clz(v);
    return lg ? 2 * lg - 1 + ((v >> (lg - 1)) & 1) : 0;
}

typedef struct { const uint8_t *p; size_t n, pos; uint64_t acc; unsigned nb; int err; } rbits;
static inline uint32_t rb_get(rbits *b, unsigned n) { /* n <= 16 */
    if (b->nb < n) {
        if (b->n - b->pos >= 8) {
            const uint8_t *q = b->p + b->pos;
            uint64_t v = (uint64_t)q[0] | (uint64_t)q[1] << 8 | (uint64_t)q[2] << 16 | (uint64_t)q[3] << 24 | (uint64_t)q[4] << 32 | (uint64_t)q[5] << 40 | (uint64_t)q[6] << 48 | (uint64_t)q[7] << 56;
            b->acc |= v << b->nb; b->pos += (63 - b->nb) >> 3; b->nb |= 56;
        } else {
            while (b->nb <= 56 && b->pos < b->n) { b->acc |= (uint64_t)b->p[b->pos++] << b->nb; b->nb += 8; }
            if (b->nb < n) { b->err = 1; b->nb = n; }
        }
    }
    uint32_t r = (uint32_t)(b->acc & ((1u << n) - 1));
    b->acc >>= n; b->nb -= n;
    return r;
}

/* X and R are offset so that X[-k], R[-k] (k up to 2 * w + 8) exist and are zero. Encoder: X holds the samples, sym/cx
 * receive the buckets and context classes, rawp the raw bits (written LSB first, *rawn bytes). Decoder: X is filled in,
 * symbols come from mc and raw bits from rb. */
static inline __attribute__((always_inline)) void img_loop(int dec, int mode, unsigned w, unsigned maxv, uint16_t *X, uint16_t *R, size_t m,
                                                           uint16_t *sym, uint8_t *cx, uint8_t *rawp, size_t *rawn, sbe_mc *mc, rbits *rb, unsigned cs) {
    const int nt = MODE_TAPS[mode];
    ptrdiff_t toff[NTAP];
    for (int j = 0; j < NTAP; j++) toff[j] = -(ptrdiff_t)TDY[j] * (ptrdiff_t)w + TDX[j];
    uint64_t wt[NTAP]; /* weights, Q24; unsigned so that no input can overflow */
    for (int j = 0; j < NTAP; j++) wt[j] = 0;
    wt[0] = wt[1] = 1u << 23;
    uint64_t wacc = 0; unsigned wnb = 0; size_t wpos = 0;
    for (size_t i = 0; i < m; i++) {
        unsigned a = X[i - 1], b = X[i - w];
        int p, ref = 0, u[NTAP]; int64_t pr = 0; uint64_t acc = 0;
        if (mode == 0) {
            unsigned c = X[i - w - 1], mx = a > b ? a : b, mn = a < b ? a : b;
            p = (int)(c >= mx ? mn : c <= mn ? mx : a + b - c);
        } else {
            ref = (int)((a + b) >> 1);
            for (int j = 0; j < nt; j++) { u[j] = (int)X[i + toff[j]] - ref; acc += wt[j] * (uint64_t)(int64_t)u[j]; }
            pr = (int64_t)acc >> 24;
            int64_t pp = ref + (((int64_t)acc + (1 << 23)) >> 24);
            p = (int)(pp < 0 ? 0 : pp > (int64_t)maxv ? (int64_t)maxv : pp);
        }
        unsigned s3 = 3u * R[i - 1] + 3u * R[i - w] + 2u * R[i - w - 1] + 2u * R[i - w + 1] + R[i - 2] + R[i - 2 * w];
        unsigned c = ctxclass(s3);
        unsigned v; int r;
        if (!dec) {
            v = X[i];
            r = (int16_t)(uint16_t)(v - (unsigned)p);
            unsigned z = (uint16_t)((r << 1) ^ (r >> 15));
            unsigned sy, e = 0, rv = 0;
            if (z < 4) sy = z;
            else { unsigned lg = 31u - (unsigned)__builtin_clz(z); e = lg - 2; sy = ((e + 1) << 2) + ((z >> e) & 3); rv = z & ((1u << e) - 1); }
            sym[i] = (uint16_t)sy; cx[i] = (uint8_t)c;
            if (e) {
                wacc |= (uint64_t)rv << wnb; wnb += e;
                while (wnb >= 8) { rawp[wpos++] = (uint8_t)wacc; wacc >>= 8; wnb -= 8; }
            }
        } else {
            unsigned sy = sbe_mc_get(mc, c >> cs), z;
            if (sy < 4) z = sy;
            else { unsigned e = (sy >> 2) - 1; z = (((sy & 3) | 4) << e) | rb_get(rb, e); }
            r = (int16_t)(uint16_t)((z >> 1) ^ (0u - (z & 1)));
            v = ((unsigned)p + (unsigned)r) & 0xFFFFu;
            X[i] = (uint16_t)v;
        }
        R[i] = (uint16_t)(r < 0 ? -r : r);
        if (mode != 0) {
            int64_t e2 = (int64_t)v - ref - pr;
            e2 = e2 < -(1 << 16) ? -(1 << 16) : e2 > (1 << 16) ? (1 << 16) : e2;
            if (e2) {
                int64_t nn = 16;
                for (int j = 0; j < nt; j++) nn += (int64_t)u[j] * u[j];
                int64_t q = (e2 * NLMS_K * 4096) / nn; /* Q12 */
                for (int j = 0; j < nt; j++) wt[j] += (uint64_t)((q * u[j]) >> 12);
            }
        }
    }
    if (!dec) { if (wnb) rawp[wpos++] = (uint8_t)wacc; *rawn = wpos; }
}

typedef struct { uint16_t *x, *r; uint16_t *xb, *rb; size_t pad; } imgbuf;
static int imgbuf_new(imgbuf *B, size_t m, unsigned w) {
    B->pad = 2 * (size_t)w + 8;
    B->xb = (uint16_t *)calloc(m + 2 * B->pad, sizeof(uint16_t));
    B->rb = (uint16_t *)calloc(m + 2 * B->pad, sizeof(uint16_t));
    if (!B->xb || !B->rb) { free(B->xb); free(B->rb); return -1; }
    B->x = B->xb + B->pad; B->r = B->rb + B->pad;
    return 0;
}
static void imgbuf_free(imgbuf *B) { free(B->xb); free(B->rb); }

static void img_run(int dec, unsigned mode, unsigned w, unsigned maxv, uint16_t *X, uint16_t *R, size_t m, uint16_t *sym, uint8_t *cx, uint8_t *rawp, size_t *rawn, sbe_mc *mc, rbits *rb, unsigned cs) {
    switch (mode) {
    case 0: if (dec) img_loop(1, 0, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); else img_loop(0, 0, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); break;
    case 1: if (dec) img_loop(1, 1, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); else img_loop(0, 1, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); break;
    default: if (dec) img_loop(1, 2, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); else img_loop(0, 2, w, maxv, X, R, m, sym, cx, rawp, rawn, mc, rb, cs); break;
    }
}

/* estimated coded size in bits of a symbol histogram h[IMG_NCTX][IMG_NSYM] with context classes merged by cs, plus raw bits */
static double est_bits(const uint32_t *h, double rawbits, unsigned cs) {
    double bits = rawbits;
    unsigned nc = ((IMG_NCTX - 1) >> cs) + 1;
    for (unsigned c = 0; c < nc; c++) {
        uint32_t t[IMG_NSYM]; memset(t, 0, sizeof t);
        for (unsigned k = 0; k < (1u << cs); k++) { unsigned cc = (c << cs) + k; if (cc < IMG_NCTX) for (unsigned s = 0; s < IMG_NSYM; s++) t[s] += h[cc * IMG_NSYM + s]; }
        double tot = 0; unsigned nz = 0;
        for (unsigned s = 0; s < IMG_NSYM; s++) tot += t[s];
        if (tot == 0) { bits += 1; continue; }
        for (unsigned s = 0; s < IMG_NSYM; s++) if (t[s]) { bits -= t[s] * log2(t[s] / tot); nz++; }
        bits += 6.0 * nz + 8;
    }
    return bits;
}

/* Reads the samples s[0..m) into X (values after the order flip and the shift). Returns -1 when a sample's low bits differ from low. */
static int img_read(const uint8_t *s, size_t m, const ip_t *P, uint16_t *X) {
    unsigned lowmask = (1u << P->shift) - 1, flip = P->sg ? 0x8000u : 0;
    for (size_t i = 0; i < m; i++) {
        unsigned v = rdx(s + 2 * i, P->be) ^ flip;
        if ((v & lowmask) != P->low) return -1;
        X[i] = (uint16_t)(v >> P->shift);
    }
    return 0;
}

/* histogram and raw bit count of a pass */
static void hist_of(const uint16_t *sym, const uint8_t *cx, size_t m, uint32_t *h, double *rawbits) {
    memset(h, 0, sizeof(uint32_t) * IMG_NCTX * IMG_NSYM);
    uint64_t rb = 0;
    for (size_t i = 0; i < m; i++) { h[cx[i] * IMG_NSYM + sym[i]]++; rb += sym[i] >= 4 ? (sym[i] >> 2) - 1 : 0; }
    *rawbits = (double)rb;
}

/* the predictor mode and context coarsening with the smallest estimated size for the samples in B (rows of w, the
 * values at most maxv); the modes are judged on the whole of them, or on a stretch of the middle (rows aligned) */
static int eval_modes(imgbuf *B, size_t m, unsigned w, unsigned maxv, uint16_t *sym, uint8_t *cx, uint8_t *rawp, uint32_t *h, unsigned *bmode, unsigned *bcs, double *bbits) {
    size_t tm = m, to = 0, rawn = 0;
    if (m > IMG_MODESAMP) { tm = IMG_MODESAMP / w * w; to = (m - tm) / 2 / w * w; }
    *bbits = 1e300;
    for (unsigned mode = 0; mode < 3; mode++) {
        if (tm == m) { memset(B->r - B->pad, 0, (m + 2 * B->pad) * sizeof(uint16_t)); img_run(0, mode, w, maxv, B->x, B->r, m, sym, cx, rawp, &rawn, NULL, NULL, 0); }
        else {
            imgbuf T; if (imgbuf_new(&T, tm, w) < 0) return -1;
            memcpy(T.x, B->x + to, tm * sizeof(uint16_t));
            img_run(0, mode, w, maxv, T.x, T.r, tm, sym, cx, rawp, &rawn, NULL, NULL, 0);
            imgbuf_free(&T);
        }
        double rawbits; hist_of(sym, cx, tm, h, &rawbits);
        for (unsigned cs = 0; cs < 3; cs++) { double b = est_bits(h, rawbits, cs); if (b < *bbits) { *bbits = b; *bmode = mode; *bcs = cs; } }
    }
    if (tm != m) *bbits *= (double)m / (double)tm;
    return 0;
}

/* Codes samples s[0..m); chooses the value dictionary, mode and cs (P->mode, P->cs are outputs).
 * *out: [varint dictionary size D (0: none)][D values: the first, then the gaps minus one, varints][varint rANS length][rANS][raw bits]. */
static int img_encode(const uint8_t *s, size_t m, ip_t *P, uint8_t **out, size_t *outn) {
    imgbuf B, Bd; int hasbd = 0;
    if (imgbuf_new(&B, m, P->w) < 0) return -1;
    if (img_read(s, m, P, B.x) < 0) { imgbuf_free(&B); return -1; }
    uint16_t *sym = (uint16_t *)malloc(m * sizeof *sym);
    uint8_t *cx = (uint8_t *)malloc(m), *rawp = (uint8_t *)malloc(2 * m + 16);
    uint32_t *h = (uint32_t *)malloc(sizeof(uint32_t) * IMG_NCTX * IMG_NSYM), *vc = (uint32_t *)calloc(65536, sizeof *vc);
    uint16_t *rank = (uint16_t *)malloc(65536 * sizeof *rank);
    int rc = -1;
    if (!sym || !cx || !rawp || !h || !vc || !rank) goto done;
    imgbuf *cur = &B; unsigned maxv = 0xFFFFu >> P->shift, bmode = 0, bcs = 0; double bbits;
    if (eval_modes(&B, m, P->w, maxv, sym, cx, rawp, h, &bmode, &bcs, &bbits) < 0) goto done;
    /* a sparse value set (a scaled or companded image) is better coded as ranks in the sorted list of the values present */
    unsigned nd = 0, lo = 65535, hi = 0;
    for (size_t i = 0; i < m; i++) vc[B.x[i]]++;
    for (unsigned v = 0; v < 65536; v++) if (vc[v]) { nd++; if (v < lo) lo = v; hi = v; }
    unsigned usedict = 0;
    if (nd >= 2 && nd <= IMG_DICTMAX && (hi - lo + 1) >= 2 * nd && nd <= m / 8) {
        unsigned k = 0; size_t hb = 0, prev = 0;
        for (unsigned v = 0; v < 65536; v++) if (vc[v]) { rank[v] = (uint16_t)k++; hb += 1 + ((v - prev) >> 7 ? 1 : 0); prev = v + 1; }
        if (imgbuf_new(&Bd, m, P->w) < 0) goto done;
        hasbd = 1;
        for (size_t i = 0; i < m; i++) Bd.x[i] = rank[B.x[i]];
        unsigned dm, dcs; double dbits;
        if (eval_modes(&Bd, m, P->w, nd - 1, sym, cx, rawp, h, &dm, &dcs, &dbits) < 0) goto done;
        if (dbits + 8.0 * (double)hb < bbits) { usedict = 1; cur = &Bd; bmode = dm; bcs = dcs; bbits = dbits + 8.0 * (double)hb; maxv = nd - 1; }
    }
    size_t rawn = 0;
    memset(cur->r - cur->pad, 0, (m + 2 * cur->pad) * sizeof(uint16_t));
    img_run(0, bmode, P->w, maxv, cur->x, cur->r, m, sym, cx, rawp, &rawn, NULL, NULL, 0);
    P->mode = bmode; P->cs = bcs;
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: image m=%zu w=%u be=%u sg=%u shift=%u dict=%u mode=%u cs=%u est=%.0f bytes\n", m, P->w, P->be, P->sg, P->shift, usedict ? nd : 0, bmode, bcs, bbits / 8);
    for (size_t i = 0; i < m; i++) cx[i] >>= bcs;
    unsigned nctx = ((IMG_NCTX - 1) >> bcs) + 1;
    size_t cap = sbe_mc_bound(m, IMG_NSYM, nctx), rn = 0;
    uint8_t *rs = (uint8_t *)malloc(cap);
    if (!rs) goto done;
    if (sbe_mc_encode(sym, cx, m, IMG_NSYM, nctx, rs, cap, &rn) < 0) { free(rs); goto done; }
    uint8_t *o = (uint8_t *)malloc(rn + rawn + 3 * (usedict ? nd : 0) + 32);
    if (!o) { free(rs); goto done; }
    uint8_t *q = o;
    if (usedict) {
        put_vi(&q, nd);
        size_t prev = 0;
        for (unsigned v = 0; v < 65536; v++) if (vc[v]) { put_vi(&q, v - prev); prev = (size_t)v + 1; }
    } else put_vi(&q, 0);
    put_vi(&q, rn);
    memcpy(q, rs, rn); q += rn; memcpy(q, rawp, rawn); q += rawn;
    free(rs);
    *out = o; *outn = (size_t)(q - o);
    rc = 0;
done:
    free(sym); free(cx); free(rawp); free(h); free(vc); free(rank); imgbuf_free(&B);
    if (hasbd) imgbuf_free(&Bd);
    return rc;
}

static int img_decode(const uint8_t *body, size_t bn, size_t m, const ip_t *P, uint8_t *dst) {
    const uint8_t *q = body, *end = body + bn; uint64_t rl, nd;
    if (get_vi(&q, end, &nd) < 0 || nd > IMG_DICTMAX) return -1;
    uint16_t *dv = NULL; /* rank to value; zero beyond the dictionary, so that no decoded rank can index out of it */
    if (nd) {
        dv = (uint16_t *)calloc(65536, sizeof *dv);
        if (!dv) return -1;
        uint64_t prev = 0;
        for (uint64_t k = 0; k < nd; k++) {
            uint64_t g;
            if (get_vi(&q, end, &g) < 0 || g > 65535 || prev + g > 65535) { free(dv); return -1; }
            dv[k] = (uint16_t)(prev + g); prev += g + 1;
        }
    }
    if (get_vi(&q, end, &rl) < 0 || rl > (uint64_t)(end - q)) { free(dv); return -1; }
    imgbuf B;
    if (imgbuf_new(&B, m, P->w) < 0) { free(dv); return -1; }
    sbe_mc mc; unsigned nctx = ((IMG_NCTX - 1) >> P->cs) + 1;
    if (sbe_mc_open(&mc, q, (size_t)rl, IMG_NSYM, nctx) < 0) { imgbuf_free(&B); free(dv); return -1; }
    rbits rb = { q + rl, (size_t)(end - q) - (size_t)rl, 0, 0, 0, 0 };
    img_run(1, P->mode, P->w, nd ? (unsigned)nd - 1 : 0xFFFFu >> P->shift, B.x, B.r, m, NULL, NULL, NULL, NULL, &mc, &rb, P->cs);
    size_t used; int ok = sbe_mc_finish(&mc, q, &used) == 0 && !rb.err && used == rl;
    sbe_mc_close(&mc);
    if (ok) {
        unsigned flip = P->sg ? 0x8000u : 0;
        for (size_t i = 0; i < m; i++) {
            unsigned x = dv ? dv[B.x[i]] : B.x[i];
            unsigned v = (((x << P->shift) | P->low) ^ flip) & 0xFFFFu;
            if (P->be) { dst[2 * i] = (uint8_t)(v >> 8); dst[2 * i + 1] = (uint8_t)v; } else { dst[2 * i] = (uint8_t)v; dst[2 * i + 1] = (uint8_t)(v >> 8); }
        }
    }
    imgbuf_free(&B); free(dv);
    return ok ? 0 : -1;
}

/* ---- plan and container ---- */
int num_plan_make(const uint8_t *in, size_t n, num_plan **out) {
    struct num_plan P; memset(&P, 0, sizeof P);
    int r = img_detect(in, n, &P);
    if (r <= 0) return r;
    num_plan *p = (num_plan *)malloc(sizeof *p);
    if (!p) return -1;
    *p = P; *out = p;
    return 1;
}
void num_plan_free(num_plan *p) { free(p); }

void num_plan_trial(const num_plan *p, size_t *off, size_t *len) {
    size_t w = p->ip.w, s = p->m < IMG_TRIAL ? p->m : IMG_TRIAL / w * w, so = (p->m - s) / 2 / w * w;
    *off = p->off + 2 * so; *len = 2 * s;
}

size_t num_plan_slice_bytes(const num_plan *p, const uint8_t *in) {
    size_t off, len; num_plan_trial(p, &off, &len);
    ip_t ip = p->ip; uint8_t *o = NULL; size_t on = 0;
    if (img_encode(in + off, len / 2, &ip, &o, &on) < 0) return 0;
    free(o);
    return on + 16;
}

int num_plan_encode(const num_plan *p, const uint8_t *in, size_t n, uint8_t **pay, size_t *payn, uint8_t **rest, size_t *restn) {
    ip_t ip = p->ip; uint8_t *body = NULL; size_t bn = 0;
    if (img_encode(in + p->off, p->m, &ip, &body, &bn) < 0) return -1;
    uint8_t *o = (uint8_t *)malloc(bn + 64), *q = o;
    if (!o) { free(body); return -1; }
    *q++ = 1; put_vi(&q, p->off); put_vi(&q, p->m); put_vi(&q, ip.w);
    *q++ = (uint8_t)(ip.be | ip.sg << 1 | ip.cs << 2 | ip.mode << 4);
    *q++ = (uint8_t)ip.shift; put_vi(&q, ip.low);
    memcpy(q, body, bn); q += bn; free(body);
    size_t rn = n - 2 * p->m;
    uint8_t *r = (uint8_t *)malloc(rn ? rn : 1);
    if (!r) { free(o); return -1; }
    memcpy(r, in, p->off); memcpy(r + p->off, in + p->off + 2 * p->m, n - p->off - 2 * p->m);
    *pay = o; *payn = (size_t)(q - o); *rest = r; *restn = rn;
    return 0;
}

/* header of an image payload */
static int hdr_parse(const uint8_t *pay, size_t payn, size_t n, size_t *off, size_t *m, ip_t *ip, const uint8_t **body) {
    const uint8_t *q = pay, *end = pay + payn; uint64_t v;
    if (payn < 2 || *q++ != 1) return -1;
    if (get_vi(&q, end, &v) < 0) return -1;
    *off = (size_t)v;
    if (get_vi(&q, end, &v) < 0) return -1;
    *m = (size_t)v;
    if (get_vi(&q, end, &v) < 0 || v < 8 || v > 65535) return -1;
    ip->w = (unsigned)v;
    if (end - q < 2) return -1;
    unsigned fl = *q++; ip->be = fl & 1; ip->sg = fl >> 1 & 1; ip->cs = fl >> 2 & 3; ip->mode = fl >> 4 & 3; ip->shift = *q++;
    if (ip->cs > 2 || ip->mode > 2 || ip->shift > 12) return -1;
    if (get_vi(&q, end, &v) < 0 || v >= (1ull << ip->shift)) return -1;
    ip->low = (unsigned)v;
    if (*m < 1 || *m > n / 2 || *off > n - 2 * *m) return -1;
    *body = q;
    return 0;
}

size_t num_rest_size(const uint8_t *pay, size_t payn, size_t n) {
    size_t off, m; ip_t ip; const uint8_t *body;
    if (hdr_parse(pay, payn, n, &off, &m, &ip, &body) < 0) return (size_t)-1;
    return n - 2 * m;
}

int num_decode(const uint8_t *pay, size_t payn, const uint8_t *rest, size_t restn, uint8_t *out, size_t n) {
    size_t off, m; ip_t ip; const uint8_t *body;
    if (hdr_parse(pay, payn, n, &off, &m, &ip, &body) < 0 || restn != n - 2 * m) return -1;
    if (img_decode(body, (size_t)(pay + payn - body), m, &ip, out + off) < 0) return -1;
    memcpy(out, rest, off); memcpy(out + off + 2 * m, rest + off, n - off - 2 * m);
    return 0;
}
