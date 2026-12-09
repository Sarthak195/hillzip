/* num.c: numeric array coder, see num.h.
 *
 * Image payload (kind 1): byte 1, varint region offset, varint samples m, varint row width w, flags byte (bit 0 big-endian,
 * bit 1 signed, bits 2-3 context coarsening cs, bits 4-6 predictor mode, bit 7 intensity contexts), byte shift, varint low
 * bits, with intensity contexts the varint thresholds t0 and t1, then the body: the value dictionaries (varint kind dk: 0 none,
 * 1 one for the image, 2 one per chunk of rows; the layouts are given at img_encode), varint length of the rANS stream, the
 * rANS stream (sbe_mc: the residual buckets, one table per context), then the raw bits of the residuals (LSB first, to the end
 * of the payload).
 *
 * A sample is read in the stated byte order, flipped to a signed order when signed, and shifted right by `shift` (the
 * low bits are the same constant `low` in every sample); with a dictionary it is then replaced by its rank among the values
 * present (a scaled or companded image has few distinct values). It is predicted from the samples before it (rows of w):
 *   mode 0: the median edge detector;
 *   mode 1, 2: a normalised-LMS predictor with 10 or 14 taps over the neighbours in this and the two rows above, on the
 *              difference to the mean of the left and upper neighbours (integer arithmetic, so the decoder follows the
 *              encoder exactly; the weights learn with a delay of one sample);
 *   mode 3, 4: mode 2 plus a second LMS stage with 8 or 16 taps that predicts the error of the first from the errors of the
 *              neighbours.
 * The residual is zigzagged, z < 4 is its own symbol, and larger z is a bucket symbol (position of the leading bit and the
 * next two bits) plus the remaining bits raw. The context of a symbol is the log-class of a weighted sum of the magnitudes
 * of the residuals of the neighbours (left, above, above-left, above-right, two left, two above), coarsened by cs, and with
 * intensity contexts also which third of the sample values the prediction falls in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "num.h"
#include "sbe.h"

#define IMG_MAXSAMP ((size_t)1 << 26) /* largest region coded: the coders hold up to 21 bytes per sample */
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
#define IMG_GAP 4            /* windows that may separate good ones in a region */
#define IMG_DICTMAX 8192 /* largest value dictionary */
#define NTAP 14
#define CK_PEN_BITS 1.0 /* bits per row of a chunk, in the search for the chunk boundaries */
#define CK_DW 0.6       /* weight of the dictionary bytes there (the later chunks code theirs as a delta) */

typedef struct { unsigned w, be, sg, shift, low, mode, cs, ic, t0, t1; } ip_t;
/* intensity context: the predicted value's class (above the thresholds t0, t1) multiplies the contexts by icm (3), else icm is 1 */
typedef struct {
    int t0, t1; unsigned icm;
    /* per-chunk value dictionaries (cbd not NULL): the chunk boundaries (chunk c is samples cbd[c]..cbd[c+1]), the largest rank and
     * the intensity thresholds of each chunk, and the chunks' dictionaries (cdv, chunk c is cdv[cdo[c]..cdo[c+1])) */
    const size_t *cbd; const unsigned *cmx; const int *ct0, *ct1; const uint16_t *cdv; const size_t *cdo;
} icp_t;

typedef struct { unsigned hyp, tz; size_t blk; } fp_t;
struct num_plan { int kind; size_t off, m, n; unsigned esz; ip_t ip; fp_t fp; };

static const int8_t TDY[NTAP] = { 0, 1, 1, 1, 0, 2, 1, 1, 2, 2, 0, 1, 2, 0 };
static const int8_t TDX[NTAP] = { -1, 0, -1, 1, -2, 0, 2, -2, -1, 1, -3, 3, -2, -4 };
#define NLMS_K 167772 /* step size 0.01 in units of 2^-24 */
static const int MODE_TAPS[5] = { 0, 10, 14, 14, 14 }, MODE_TAPS2[5] = { 0, 0, 0, 8, 16 };
#define NLMS_K2 20972 /* step size of the second stage, 0.02 in units of 2^-20 */
static const int8_t RDY[16] = { 0, 1, 1, 1, 0, 2, 1, 1, 2, 2, 0, 1, 1, 3, 2, 2 };
static const int8_t RDX[16] = { -1, 0, -1, 1, -2, 0, 2, -2, -1, 1, -3, 3, -3, 0, -2, 2 };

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
        if (d * 8 < best_d) { bi = k; best_d = d; }
    }
    double best = l1[bi]; unsigned bph = bi >> 1, bbe = bi & 1;
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: detect ph=%u be=%u l1=%.1f\n", bph, bbe, best);
    /* image-like: neighbours are much closer than distant samples */
    const uint8_t *bp = in + mid - cnt + bph;
    size_t K = cnt / 2; uint64_t fs = 0;
    for (size_t i = 0; i + K < cnt; i++) fs += abs16(rdx(bp + 2 * i, bbe), rdx(bp + 2 * (i + K), bbe));
    double far = (double)fs / (double)(cnt - K);
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: detect far=%.1f\n", far);
    if (!(best < 0.35 * far)) return 0;
    /* the region: the longest run of windows (gaps of up to two windows allowed) whose samples are close to each other */
    size_t total = (n - bph) / 2, nwin = total / IMG_WIN;
    double T = 8.0 * best + 64.0; if (T < 0.6 * far) T = 0.6 * far;
    size_t bs = 0, be_ = 0, bl = 0; /* best run: first window, last window (inclusive), length */
    size_t rs = 0, last = 0; int inrun = 0; unsigned gap = 0;
    for (size_t k = 0; k <= nwin; k++) {
        int good = 0;
        if (k < nwin) good = l1_mean(in + bph + 2 * k * IMG_WIN, IMG_WIN, bbe) <= T;
        if (good) { if (!inrun) { rs = k; inrun = 1; } last = k; gap = 0; }
        else if (inrun && (++gap > IMG_GAP || k == nwin)) {
            if (last - rs + 1 > bl) { bl = last - rs + 1; bs = rs; be_ = last; }
            inrun = 0; gap = 0;
        }
    }
    if (!bl) return 0;
    size_t m = (be_ + 1 - bs) * IMG_WIN;
    if (be_ + 1 == nwin) m = total - bs * IMG_WIN;
    if (m > IMG_MAXSAMP) m = IMG_MAXSAMP;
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

/* When the chunks of the image have their own dictionaries, the neighbours of the first rows of a chunk (ranks in the previous
 * chunk's dictionary) are replaced by the nearest ranks of the new one, in the working array X (the samples themselves stay in O). */
static __attribute__((noinline)) void chunk_switch(uint16_t *X, size_t i, unsigned w, const icp_t *ic, size_t ci) {
    const uint16_t *od = ic->cdv + ic->cdo[ci - 1], *nw = ic->cdv + ic->cdo[ci];
    size_t on = ic->cdo[ci] - ic->cdo[ci - 1], nn = ic->cdo[ci + 1] - ic->cdo[ci];
    size_t span = 3 * (size_t)w + 8, lo = i > span ? i - span : 0;
    if (!nn) return;
    for (size_t k = lo; k < i; k++) {
        unsigned r = X[k], v = r < on ? od[r] : 0;
        size_t a = 0, b = nn;
        while (a < b) { size_t md = (a + b) >> 1; if (nw[md] < v) a = md + 1; else b = md; }
        if (a == nn) a = nn - 1; else if (a > 0 && v - nw[a - 1] <= nw[a] - v) a--;
        X[k] = (uint16_t)a;
    }
}

/* X (the working array) and R are offset so that X[-k], R[-k] (k up to 2 * w + 8) exist and are zero. O holds the samples
 * (the encoder reads them from it, the decoder writes them to it); O is X unless the chunks have dictionaries. Encoder: sym/cx
 * receive the buckets and context classes, rawp the raw bits (written LSB first, *rawn bytes). Decoder: symbols come from mc and
 * raw bits from rb. */
static inline __attribute__((always_inline)) void img_loop(int dec, int mode, unsigned w, unsigned maxv, uint16_t *X, uint16_t *O, uint16_t *R, size_t m,
                                                           uint16_t *sym, uint8_t *cx, uint8_t *rawp, size_t *rawn, sbe_mc *mc, rbits *rb, unsigned cs, int32_t *E, const icp_t *ic) {
    int t0 = ic->t0, t1 = ic->t1; const unsigned icm = ic->icm;
    size_t nb = ic->cbd ? ic->cbd[1] : (size_t)-1, ci = 0;
    if (ic->cbd) { maxv = ic->cmx[0]; t0 = ic->ct0[0]; t1 = ic->ct1[0]; }
    const int nt = MODE_TAPS[mode], n2 = MODE_TAPS2[mode];
    ptrdiff_t t2off[16]; uint64_t w2[16];
    for (int j = 0; j < 16; j++) { t2off[j] = -(ptrdiff_t)RDY[j] * (ptrdiff_t)w + RDX[j]; w2[j] = 0; }
    ptrdiff_t toff[NTAP];
    for (int j = 0; j < NTAP; j++) toff[j] = -(ptrdiff_t)TDY[j] * (ptrdiff_t)w + TDX[j];
    uint64_t wt[NTAP]; /* weights, Q24; unsigned so that no input can overflow */
    for (int j = 0; j < NTAP; j++) wt[j] = 0;
    wt[0] = wt[1] = 1u << 23;
    uint64_t wacc = 0; unsigned wnb = 0; size_t wpos = 0;
    int32_t pu[NTAP], pu2[16]; int64_t pq = 0, pq2 = 0;
    for (int j = 0; j < NTAP; j++) pu[j] = 0;
    for (int j = 0; j < 16; j++) pu2[j] = 0;
    for (size_t i = 0; i < m; i++) {
        if (i == nb) { ci++; nb = ic->cbd[ci + 1]; maxv = ic->cmx[ci]; t0 = ic->ct0[ci]; t1 = ic->ct1[ci]; chunk_switch(X, i, w, ic, ci); }
        unsigned a = X[i - 1], b = X[i - w];
        int p, ref = 0, u[NTAP]; int64_t pr = 0, c2 = 0; uint64_t acc = 0; int32_t u2[16];
        if (mode == 0) {
            unsigned c = X[i - w - 1], mx = a > b ? a : b, mn = a < b ? a : b;
            p = (int)(c >= mx ? mn : c <= mn ? mx : a + b - c);
        } else {
            ref = (int)((a + b) >> 1);
            for (int j = 0; j < nt; j++) { u[j] = (int)X[i + toff[j]] - ref; acc += wt[j] * (uint64_t)(int64_t)u[j]; }
            pr = (int64_t)acc >> 24;
            if (n2) { /* second stage: a prediction of this stage-one error from the errors of the neighbours */
                uint64_t a2 = 0;
                for (int j = 0; j < n2; j++) { u2[j] = E[i + t2off[j]]; a2 += w2[j] * (uint64_t)(int64_t)u2[j]; }
                c2 = (int64_t)a2;
            }
            int64_t pp = (int64_t)(((uint64_t)ref << 24) + acc + (uint64_t)(c2 >> 4) + (1u << 23)) >> 24;
            p = (int)(pp < 0 ? 0 : pp > (int64_t)maxv ? (int64_t)maxv : pp);
        }
        unsigned s3 = 3u * R[i - 1] + 3u * R[i - w] + 2u * R[i - w - 1] + 2u * R[i - w + 1] + R[i - 2] + R[i - 2 * w];
        unsigned c = ctxclass(s3), cl = (unsigned)(p > t0) + (unsigned)(p > t1);
        unsigned v; int r;
        if (!dec) {
            v = O[i]; X[i] = (uint16_t)v;
            r = (int16_t)(uint16_t)(v - (unsigned)p);
            unsigned z = (uint16_t)(((unsigned)r << 1) ^ (unsigned)(r >> 15));
            unsigned sy, e = 0, rv = 0;
            if (z < 4) sy = z;
            else { unsigned lg = 31u - (unsigned)__builtin_clz(z); e = lg - 2; sy = ((e + 1) << 2) + ((z >> e) & 3); rv = z & ((1u << e) - 1); }
            sym[i] = (uint16_t)sy; cx[i] = (uint8_t)(c | cl << 6);
            if (e) {
                wacc |= (uint64_t)rv << wnb; wnb += e;
                while (wnb >= 8) { rawp[wpos++] = (uint8_t)wacc; wacc >>= 8; wnb -= 8; }
            }
        } else {
            unsigned sy = sbe_mc_get(mc, (c >> cs) * icm + cl), z;
            if (sy < 4) z = sy;
            else { unsigned e = (sy >> 2) - 1; z = (((sy & 3) | 4) << e) | rb_get(rb, e); }
            r = (int16_t)(uint16_t)((z >> 1) ^ (0u - (z & 1)));
            v = ((unsigned)p + (unsigned)r) & 0xFFFFu;
            X[i] = O[i] = (uint16_t)v;
        }
        R[i] = (uint16_t)(r < 0 ? -r : r);
        if (mode != 0) {
            /* the weights learn with a delay of one sample: this sample's update is applied after the next sample's
             * prediction, so that its division does not wait on the critical path */
            for (int j = 0; j < nt; j++) wt[j] += (uint64_t)((pq * pu[j]) >> 12);
            int64_t e2 = (int64_t)v - ref - pr;
            e2 = e2 < -(1 << 16) ? -(1 << 16) : e2 > (1 << 16) ? (1 << 16) : e2;
            pq = 0;
            if (e2) {
                int64_t nn = 16;
                for (int j = 0; j < nt; j++) { nn += (int64_t)u[j] * u[j]; pu[j] = u[j]; }
                pq = (e2 * NLMS_K * 4096) / nn; /* Q12 */
            }
            if (n2) {
                for (int j = 0; j < n2; j++) w2[j] += (uint64_t)((pq2 * pu2[j]) >> 12);
                int64_t e1 = (int64_t)((uint64_t)(((int64_t)v - ref) * 16777216) - acc) >> 16; /* Q8 */
                e1 = e1 < -(1 << 22) ? -(1 << 22) : e1 > (1 << 22) ? (1 << 22) : e1;
                E[i] = (int32_t)e1;
                int64_t e2s = e1 - (c2 >> 20);
                e2s = e2s < -(1 << 24) ? -(1 << 24) : e2s > (1 << 24) ? (1 << 24) : e2s;
                int64_t nn2 = 65536;
                for (int j = 0; j < n2; j++) nn2 += (int64_t)u2[j] * u2[j];
                pq2 = (e2s * NLMS_K2 * 4096) / nn2;
                for (int j = 0; j < n2; j++) pu2[j] = u2[j];
            }
        }
    }
    if (!dec) { if (wnb) rawp[wpos++] = (uint8_t)wacc; *rawn = wpos; }
}

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define IMG_NEON 1
/* The same sample loop for modes 1 to 4 with the dot products, norms and weight updates in NEON vectors; it gives the same
 * numbers as img_loop (all of the predictor's sums are taken modulo 2^64 or are exact, so their order does not matter).
 * The taps other than the newest, (0, -1), are regrouped into vectors of four lanes. Lanes (dy, dx):
 *   stage one, 14 taps: (1,-2..1) | (1,2..5) | (2,-2..1) | (0,-5..-2); 10 taps: (1,-2..1) | (2,-1..2) | (1,2) (0,-2) - -
 *   stage two, 16 taps: (1,-3..0) | (1,1..4) | (2,-2..1) | (2,2) (3,0) (0,-3) (0,-2); 8 taps: (1,-2..1) | (1,2) (2,0) (0,-2) -
 * A lane that is not among the mode's taps keeps a zero weight and a zero input (it is masked; live1 and live2 give the
 * live lanes, bit k for lane k). The newest taps, and everything on the path from one decoded sample to the next
 * prediction, are scalar. A weight w (uint64) times an input x is L * x + 2^32 * (H * x mod 2^32) modulo 2^64, with L and H
 * its low and high halves. Stage one uses sum wt * (X - ref) = sum wt * X - ref * sum wt, so that its products need no sign. */
static inline unsigned live1(int nt) { return nt == 14 ? 0xEF3Fu : 0x37Fu; }
static inline unsigned live2(int n2) { return n2 == 16 ? 0xFF7Fu : 0x7Fu; }
#define LMASK(b, k) ((uint32x4_t){ 0u - ((b) >> (4 * (k)) & 1u), 0u - ((b) >> (4 * (k) + 1) & 1u), 0u - ((b) >> (4 * (k) + 2) & 1u), 0u - ((b) >> (4 * (k) + 3) & 1u) })
/* lo += L * x (64-bit lanes), hi += H * x (32-bit lanes), for the weights w01, w23 of four lanes and unsigned inputs x */
#define VDOT(w01, w23, x) do { \
        uint32x4_t L_ = vuzp1q_u32(vreinterpretq_u32_u64(w01), vreinterpretq_u32_u64(w23)), H_ = vuzp2q_u32(vreinterpretq_u32_u64(w01), vreinterpretq_u32_u64(w23)); \
        lo = vmlal_u32(lo, vget_low_u32(L_), vget_low_u32(x)); lo2 = vmlal_high_u32(lo2, L_, x); hi = vmlaq_u32(hi, H_, x); \
    } while (0)
/* the same for signed inputs: x is read as x + 2^32 when negative, which adds L * 2^32, taken off hi */
#define VDOTS(w01, w23, xs) do { \
        uint32x4_t x_ = vreinterpretq_u32_s32(xs); \
        uint32x4_t L_ = vuzp1q_u32(vreinterpretq_u32_u64(w01), vreinterpretq_u32_u64(w23)), H_ = vuzp2q_u32(vreinterpretq_u32_u64(w01), vreinterpretq_u32_u64(w23)); \
        lo = vmlal_u32(lo, vget_low_u32(L_), vget_low_u32(x_)); lo2 = vmlal_high_u32(lo2, L_, x_); \
        hi = vsubq_u32(vmlaq_u32(hi, H_, x_), vandq_u32(L_, vreinterpretq_u32_s32(vshrq_n_s32(xs, 31)))); \
    } while (0)
/* w += (pq * pu) >> 12 per lane, exactly (pq * pu fits 63 bits; pq fits 52), for nv vectors of four lanes */
static inline __attribute__((always_inline)) void vupd(uint64x2_t *wv, const int32x4_t *pu, int64_t pq, int nv) {
    if (pq == (int64_t)(int32_t)pq) {
        int32x4_t q = vdupq_n_s32((int32_t)pq);
        for (int k = 0; k < nv; k++) {
            wv[2 * k] = vaddq_u64(wv[2 * k], vreinterpretq_u64_s64(vshrq_n_s64(vmull_s32(vget_low_s32(pu[k]), vget_low_s32(q)), 12)));
            wv[2 * k + 1] = vaddq_u64(wv[2 * k + 1], vreinterpretq_u64_s64(vshrq_n_s64(vmull_high_s32(pu[k], q), 12)));
        }
    } else {
        int32x4_t qh = vdupq_n_s32((int32_t)(pq >> 21)), ql = vdupq_n_s32((int32_t)(pq & 0x1FFFFF));
        for (int k = 0; k < nv; k++) {
            int64x2_t a0 = vaddq_s64(vshlq_n_s64(vmull_s32(vget_low_s32(pu[k]), vget_low_s32(qh)), 21), vmull_s32(vget_low_s32(pu[k]), vget_low_s32(ql)));
            int64x2_t a1 = vaddq_s64(vshlq_n_s64(vmull_high_s32(pu[k], qh), 21), vmull_high_s32(pu[k], ql));
            wv[2 * k] = vaddq_u64(wv[2 * k], vreinterpretq_u64_s64(vshrq_n_s64(a0, 12)));
            wv[2 * k + 1] = vaddq_u64(wv[2 * k + 1], vreinterpretq_u64_s64(vshrq_n_s64(a1, 12)));
        }
    }
}
static inline __attribute__((always_inline)) void img_loop_v(int dec, int mode, unsigned w, unsigned maxv, uint16_t *X, uint16_t *O, uint16_t *R, size_t m,
                                                             uint16_t *sym, uint8_t *cx, uint8_t *rawp, size_t *rawn, sbe_mc *mc, rbits *rb, unsigned cs, int32_t *E, const icp_t *ic) {
    int t0 = ic->t0, t1 = ic->t1; const unsigned icm = ic->icm;
    size_t nb = ic->cbd ? ic->cbd[1] : (size_t)-1, ci = 0;
    if (ic->cbd) { maxv = ic->cmx[0]; t0 = ic->ct0[0]; t1 = ic->ct1[0]; }
    const int nt = MODE_TAPS[mode], n2 = MODE_TAPS2[mode], nv1 = nt == 14 ? 4 : 3, nv2 = n2 == 16 ? 4 : 2;
    const ptrdiff_t W = (ptrdiff_t)w;
    const unsigned lv1 = live1(nt), lv2 = live2(n2);
    const uint32x4_t mk1[4] = { LMASK(lv1, 0), LMASK(lv1, 1), LMASK(lv1, 2), LMASK(lv1, 3) }, mk2[4] = { LMASK(lv2, 0), LMASK(lv2, 1), LMASK(lv2, 2), LMASK(lv2, 3) };
    uint64x2_t w1[8], w2[8];
    for (int k = 0; k < 8; k++) w1[k] = w2[k] = vdupq_n_u64(0);
    w1[1] = vsetq_lane_u64(1u << 23, w1[1], 0); /* tap (1, 0), lane 2 */
    uint64_t w10 = 1u << 23, w20 = 0;          /* the newest taps */
    int32x4_t pu[4], pu2[4]; int32_t pu0 = 0, pu20 = 0; int64_t pq = 0, pq2 = 0;
    for (int k = 0; k < 4; k++) pu[k] = pu2[k] = vdupq_n_s32(0);
    uint64_t wacc = 0; unsigned wnb = 0; size_t wpos = 0;
    /* carried in registers: X[i - 1], X[i - 2], X[i - 5 .. i - 2], R[i - 1], R[i - 2], E[i - 1 .. i - 3] */
    unsigned xa = X[-1], xb = X[-2], r_1 = R[-1], r_2 = R[-2];
    uint32x4_t xd = vmovl_u16(vld1_u16(X - 5));
    int32_t e_1 = E[-1], e_2 = E[-2], e_3 = E[-3];
    for (size_t i = 0; i < m; i++) {
        if (i == nb) {
            ci++; nb = ic->cbd[ci + 1]; maxv = ic->cmx[ci]; t0 = ic->ct0[ci]; t1 = ic->ct1[ci]; chunk_switch(X, i, w, ic, ci);
            xa = X[i - 1]; xb = X[i - 2]; xd = vmovl_u16(vld1_u16(X + i - 5));
        }
        unsigned a = xa, b = X[i - W];
        int p, ref = (int)((a + b) >> 1);
        uint32x4_t xv[4];
        if (nt == 14) {
            uint16x8_t xr1 = vld1q_u16(X + i - W - 2);
            xv[0] = vmovl_u16(vget_low_u16(xr1)); xv[1] = vmovl_high_u16(xr1); xv[2] = vmovl_u16(vld1_u16(X + i - 2 * W - 2)); xv[3] = xd;
        } else {
            xv[0] = vmovl_u16(vld1_u16(X + i - W - 2)); xv[1] = vmovl_u16(vld1_u16(X + i - 2 * W - 1));
            xv[2] = vsetq_lane_u32(X[i - W + 2], vdupq_n_u32(xb), 0);
        }
        uint64x2_t lo = vdupq_n_u64(0), lo2 = vdupq_n_u64(0), ws = vaddq_u64(w1[0], w1[1]); uint32x4_t hi = vdupq_n_u32(0);
        for (int k = 0; k < nv1; k++) VDOT(w1[2 * k], w1[2 * k + 1], xv[k]);
        for (int k = 2; k < 2 * nv1; k += 2) ws = vaddq_u64(ws, vaddq_u64(w1[k], w1[k + 1]));
        uint64_t S = vaddvq_u64(vaddq_u64(lo, lo2)) + ((uint64_t)vaddvq_u32(hi) << 32), Wsum = w10 + vaddvq_u64(ws);
        uint64_t acc = S + w10 * a - (uint64_t)ref * Wsum;
        int64_t pr = (int64_t)acc >> 24, c2 = 0;
        int32x4_t ev[4];
        if (n2) {
            if (n2 == 16) {
                ev[0] = vld1q_s32(E + i - W - 3);
                ev[1] = vandq_s32(vld1q_s32(E + i - W + 1), vreinterpretq_s32_u32(mk2[1]));
                ev[2] = vld1q_s32(E + i - 2 * W - 2);
                int32x4_t t = vdupq_n_s32(E[i - 2 * W + 2]);
                t = vsetq_lane_s32(E[i - 3 * W], t, 1); t = vsetq_lane_s32(e_3, t, 2); ev[3] = vsetq_lane_s32(e_2, t, 3);
            } else {
                ev[0] = vld1q_s32(E + i - W - 2);
                int32x4_t t = vdupq_n_s32(0);
                t = vsetq_lane_s32(E[i - W + 2], t, 0); t = vsetq_lane_s32(E[i - 2 * W], t, 1); ev[1] = vsetq_lane_s32(e_2, t, 2);
            }
            lo = vdupq_n_u64(0); lo2 = vdupq_n_u64(0); hi = vdupq_n_u32(0);
            for (int k = 0; k < nv2; k++) VDOTS(w2[2 * k], w2[2 * k + 1], ev[k]);
            uint64_t a2 = vaddvq_u64(vaddq_u64(lo, lo2)) + ((uint64_t)vaddvq_u32(hi) << 32);
            c2 = (int64_t)(a2 + w20 * (uint64_t)(int64_t)e_1);
        }
        int64_t pp = (int64_t)(((uint64_t)ref << 24) + acc + (uint64_t)(c2 >> 4) + (1u << 23)) >> 24;
        p = (int)(pp < 0 ? 0 : pp > (int64_t)maxv ? (int64_t)maxv : pp);
        unsigned s3 = 3u * r_1 + 3u * R[i - W] + 2u * R[i - W - 1] + 2u * R[i - W + 1] + r_2 + R[i - 2 * W];
        unsigned c = ctxclass(s3), cl = (unsigned)(p > t0) + (unsigned)(p > t1);
        unsigned v; int r;
        if (!dec) {
            v = O[i]; X[i] = (uint16_t)v;
            r = (int16_t)(uint16_t)(v - (unsigned)p);
            unsigned z = (uint16_t)(((unsigned)r << 1) ^ (unsigned)(r >> 15));
            unsigned sy, e = 0, rv = 0;
            if (z < 4) sy = z;
            else { unsigned lg = 31u - (unsigned)__builtin_clz(z); e = lg - 2; sy = ((e + 1) << 2) + ((z >> e) & 3); rv = z & ((1u << e) - 1); }
            sym[i] = (uint16_t)sy; cx[i] = (uint8_t)(c | cl << 6);
            if (e) {
                wacc |= (uint64_t)rv << wnb; wnb += e;
                while (wnb >= 8) { rawp[wpos++] = (uint8_t)wacc; wacc >>= 8; wnb -= 8; }
            }
        } else {
            unsigned sy = sbe_mc_get(mc, (c >> cs) * icm + cl), z;
            if (sy < 4) z = sy;
            else { unsigned e = (sy >> 2) - 1; z = (((sy & 3) | 4) << e) | rb_get(rb, e); }
            r = (int16_t)(uint16_t)((z >> 1) ^ (0u - (z & 1)));
            v = ((unsigned)p + (unsigned)r) & 0xFFFFu;
            X[i] = O[i] = (uint16_t)v;
        }
        unsigned ra = (unsigned)(r < 0 ? -r : r);
        R[i] = (uint16_t)ra; r_2 = r_1; r_1 = ra;
        xd = vextq_u32(xd, vdupq_n_u32(a), 1); xb = a; xa = v; /* X[i - 1] joins the lanes of row 0 */
        /* the weights learn with a delay of one sample (see img_loop) */
        vupd(w1, pu, pq, nv1); w10 += (uint64_t)((pq * pu0) >> 12);
        int64_t e2 = (int64_t)v - ref - pr;
        e2 = e2 < -(1 << 16) ? -(1 << 16) : e2 > (1 << 16) ? (1 << 16) : e2;
        int32x4_t rq = vdupq_n_s32(ref);
        for (int k = 0; k < nv1; k++) pu[k] = vandq_s32(vsubq_s32(vreinterpretq_s32_u32(xv[k]), rq), vreinterpretq_s32_u32(mk1[k]));
        pu0 = (int32_t)a - ref;
        pq = 0;
        if (e2) {
            uint64x2_t sq = vdupq_n_u64(0);
            for (int k = 0; k < nv1; k++) { uint32x4_t uu = vreinterpretq_u32_s32(pu[k]); sq = vpadalq_u32(sq, vmulq_u32(uu, uu)); }
            int64_t nn = 16 + (int64_t)pu0 * pu0 + (int64_t)vaddvq_u64(sq);
            pq = (e2 * NLMS_K * 4096) / nn; /* Q12 */
        }
        if (n2) {
            vupd(w2, pu2, pq2, nv2); w20 += (uint64_t)((pq2 * pu20) >> 12);
            int64_t e1 = (int64_t)((uint64_t)(((int64_t)v - ref) * 16777216) - acc) >> 16; /* Q8 */
            e1 = e1 < -(1 << 22) ? -(1 << 22) : e1 > (1 << 22) ? (1 << 22) : e1;
            E[i] = (int32_t)e1;
            int64_t e2s = e1 - (c2 >> 20);
            e2s = e2s < -(1 << 24) ? -(1 << 24) : e2s > (1 << 24) ? (1 << 24) : e2s;
            int64x2_t sq = vmull_s32(vget_low_s32(ev[0]), vget_low_s32(ev[0]));
            sq = vmlal_high_s32(sq, ev[0], ev[0]);
            for (int k = 1; k < nv2; k++) { sq = vmlal_s32(sq, vget_low_s32(ev[k]), vget_low_s32(ev[k])); sq = vmlal_high_s32(sq, ev[k], ev[k]); }
            int64_t nn2 = 65536 + (int64_t)e_1 * e_1 + vaddvq_s64(sq);
            pq2 = (e2s * NLMS_K2 * 4096) / nn2;
            for (int k = 0; k < nv2; k++) pu2[k] = ev[k];
            pu20 = e_1;
            e_3 = e_2; e_2 = e_1; e_1 = (int32_t)e1;
        }
    }
    if (!dec) { if (wnb) rawp[wpos++] = (uint8_t)wacc; *rawn = wpos; }
}
#undef VDOT
#undef VDOTS
#undef LMASK
#endif

/* The samples x (padded with zeros on both sides), and for a run the scratch arrays r (residual magnitudes), e (second-stage
 * errors) and, when the chunks have their own dictionaries, xw (the working copy of the samples the predictors see). */
typedef struct { uint16_t *x, *r, *xw; int32_t *e; uint16_t *xb, *rb, *wb; int32_t *eb; size_t pad; } imgbuf;
static void imgbuf_unprep(imgbuf *B) { free(B->rb); free(B->eb); free(B->wb); B->rb = B->wb = NULL; B->eb = NULL; B->r = B->xw = NULL; B->e = NULL; }
static void imgbuf_free(imgbuf *B) { imgbuf_unprep(B); free(B->xb); B->xb = NULL; B->x = NULL; }
static int imgbuf_new(imgbuf *B, size_t m, unsigned w) {
    memset(B, 0, sizeof *B);
    B->pad = 3 * (size_t)w + 8;
    B->xb = (uint16_t *)calloc(m + 2 * B->pad, sizeof(uint16_t));
    if (!B->xb) return -1;
    B->x = B->xb + B->pad;
    return 0;
}
/* allocates (first time) and zeroes the scratch arrays for a run of m samples */
static int imgbuf_prep(imgbuf *B, size_t m, int chunked) {
    size_t tot = m + 2 * B->pad;
    if (!B->rb) {
        B->rb = (uint16_t *)calloc(tot, sizeof(uint16_t));
        B->eb = (int32_t *)calloc(tot, sizeof(int32_t));
        if (chunked) B->wb = (uint16_t *)calloc(tot, sizeof(uint16_t));
        if (!B->rb || !B->eb || (chunked && !B->wb)) { imgbuf_unprep(B); return -1; }
        B->r = B->rb + B->pad; B->e = B->eb + B->pad; B->xw = chunked ? B->wb + B->pad : NULL;
    } else {
        memset(B->rb, 0, tot * sizeof(uint16_t)); memset(B->eb, 0, tot * sizeof(int32_t));
        if (B->wb) memset(B->wb, 0, tot * sizeof(uint16_t));
    }
    return 0;
}

static void img_run(int dec, unsigned mode, unsigned w, unsigned maxv, imgbuf *B, size_t m, uint16_t *sym, uint8_t *cx, uint8_t *rawp, size_t *rawn, sbe_mc *mc, rbits *rb, unsigned cs, const icp_t *ic) {
    uint16_t *O = B->x, *X = B->xw ? B->xw : B->x, *R = B->r; int32_t *E = B->e;
#ifdef IMG_NEON
#define RUN(MODE) if (dec) img_loop_v(1, MODE, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic); else img_loop_v(0, MODE, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic)
#else
#define RUN(MODE) if (dec) img_loop(1, MODE, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic); else img_loop(0, MODE, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic)
#endif
#define RUN0 if (dec) img_loop(1, 0, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic); else img_loop(0, 0, w, maxv, X, O, R, m, sym, cx, rawp, rawn, mc, rb, cs, E, ic)
    switch (mode) {
    case 0: RUN0; break;
    case 1: RUN(1); break;
    case 2: RUN(2); break;
    case 3: RUN(3); break;
    default: RUN(4); break;
    }
#undef RUN
#undef RUN0
}

/* estimated coded size in bits of a symbol histogram h[3][IMG_NCTX][IMG_NSYM] (by intensity class, context class, symbol) with
 * context classes merged by cs and the intensity classes merged unless ic, plus raw bits */
static double est_bits(const uint32_t *h, double rawbits, unsigned cs, unsigned ic) {
    double bits = rawbits;
    unsigned nc = ((IMG_NCTX - 1) >> cs) + 1;
    for (unsigned c = 0; c < nc; c++)
        for (unsigned cl = 0; cl < (ic ? 3u : 1u); cl++) {
            uint32_t t[IMG_NSYM]; memset(t, 0, sizeof t);
            for (unsigned k = 0; k < (1u << cs); k++) {
                unsigned cc = (c << cs) + k;
                if (cc >= IMG_NCTX) continue;
                for (unsigned q = ic ? cl : 0; q < (ic ? cl + 1 : 3u); q++)
                    for (unsigned s = 0; s < IMG_NSYM; s++) t[s] += h[((size_t)q * IMG_NCTX + cc) * IMG_NSYM + s];
            }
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
static void hist_acc(const uint16_t *sym, const uint8_t *cx, size_t m, uint32_t *h, double *rawbits) {
    uint64_t rb = 0;
    for (size_t i = 0; i < m; i++) { h[((size_t)(cx[i] >> 6) * IMG_NCTX + (cx[i] & 63)) * IMG_NSYM + sym[i]]++; rb += sym[i] >= 4 ? (sym[i] >> 2) - 1 : 0; }
    *rawbits = (double)rb;
}

/* thresholds that split the sample values into thirds */
static void thirds(const uint16_t *x, size_t m, int *t0, int *t1) {
    uint32_t *vc = (uint32_t *)calloc(65536, sizeof *vc);
    *t0 = *t1 = 0;
    if (!vc) return;
    size_t n = 0;
    for (size_t i = 0; i < m; i += 3) { vc[x[i]]++; n++; }
    size_t cum = 0; int got = 0;
    for (unsigned v = 0; v < 65536 && got < 2; v++) {
        cum += vc[v];
        if (!got && cum * 3 >= n) { *t0 = (int)v; got = 1; }
        if (got == 1 && cum * 3 >= 2 * n) { *t1 = (int)v; got = 2; }
    }
    free(vc);
}

/* ---- per-chunk value dictionaries ----
 * The image is cut into chunks of whole blocks of R0 rows (the chunk boundaries are chosen by the encoder), and each chunk has
 * its own sorted list of the values present (a volume whose slices were scaled or resampled separately has a different value set
 * in each slice, but the same few hundred values within one). A sample is replaced by its rank in its chunk's list. */
typedef struct {
    size_t nch, rows0, *cbd; unsigned *cmx; int *ct0, *ct1; uint16_t *cdv; size_t *cdo; size_t dbytes;
} chk_t;
static void chk_free(chk_t *C) { free(C->cbd); free(C->cmx); free(C->ct0); free(C->ct1); free(C->cdv); free(C->cdo); memset(C, 0, sizeof *C); }

static int cmp_u16(const void *a, const void *b) { return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b; }
static size_t vi_len(uint64_t v) { size_t n = 1; while (v >= 128) { n++; v >>= 7; } return n; }

/* The coding of a chunk's dictionary d[0..nd) (sorted) given the previous chunk's p[0..np): in full ([varint nd << 1][the values:
 * the first, then the gaps minus one]) or as a delta ([varint (new values) << 1 | 1][a bit per previous value, set when the chunk
 * has it][the new values: the first, then the gaps minus one]), whichever is shorter. Writes to *q unless q is NULL; returns the
 * size in bytes. */
static size_t dict_put(uint8_t **q, const uint16_t *p, size_t np, const uint16_t *d, size_t nd) {
    size_t full = vi_len((uint64_t)nd << 1), prev = 0, dl = (size_t)-1, nw = 0;
    for (size_t k = 0; k < nd; k++) { full += vi_len(d[k] - prev); prev = (size_t)d[k] + 1; }
    if (np) {
        size_t i = 0, gs = 0; prev = 0;
        for (size_t k = 0; k < nd; k++) {
            while (i < np && p[i] < d[k]) i++;
            if (i < np && p[i] == d[k]) i++;
            else { gs += vi_len(d[k] - prev); prev = (size_t)d[k] + 1; nw++; }
        }
        dl = vi_len((uint64_t)nw << 1 | 1) + (np + 7) / 8 + gs;
    }
    if (q) {
        if (dl < full) {
            put_vi(q, (uint64_t)nw << 1 | 1);
            size_t j = 0;
            for (size_t i = 0; i < np; i += 8) {
                unsigned b = 0;
                for (size_t k = 0; k < 8 && i + k < np; k++) { while (j < nd && d[j] < p[i + k]) j++; if (j < nd && d[j] == p[i + k]) b |= 1u << k; }
                *(*q)++ = (uint8_t)b;
            }
            j = 0; prev = 0;
            for (size_t k = 0; k < nd; k++) {
                while (j < np && p[j] < d[k]) j++;
                if (j < np && p[j] == d[k]) continue;
                put_vi(q, d[k] - prev); prev = (size_t)d[k] + 1;
            }
        } else {
            put_vi(q, (uint64_t)nd << 1); prev = 0;
            for (size_t k = 0; k < nd; k++) { put_vi(q, d[k] - prev); prev = (size_t)d[k] + 1; }
        }
    }
    return dl < full ? dl : full;
}

#define CK_MINROWS 5
#define CK_UNIT 2048u    /* samples per block, at least */
#define CK_THR_BYTES 4   /* bytes of the thresholds of a chunk, in the cost model */

/* Builds the chunks' dictionaries (chunk c is x[cbd[c]..cbd[c+1]), cbd[0] = 0, cbd[nch] = m) and the rank image rk. Returns 1, 0
 * when a chunk has too many distinct values, -1 when out of memory. Takes over cbd (malloc'ed, nch + 1 entries) into C. */
static int chunk_build(const uint16_t *x, size_t *cbd, size_t nch, size_t rows0, uint16_t *rk, chk_t *C) {
    memset(C, 0, sizeof *C);
    C->cbd = cbd; C->nch = nch; C->rows0 = rows0;
    C->cmx = (unsigned *)malloc(nch * sizeof *C->cmx); C->ct0 = (int *)malloc(nch * sizeof *C->ct0); C->ct1 = (int *)malloc(nch * sizeof *C->ct1);
    C->cdo = (size_t *)malloc((nch + 1) * sizeof *C->cdo);
    size_t cap = 4096; C->cdv = (uint16_t *)malloc(cap * sizeof *C->cdv);
    uint32_t *gen = (uint32_t *)calloc(65536, sizeof *gen), *cnt = (uint32_t *)malloc(IMG_DICTMAX * sizeof *cnt);
    uint16_t *rank = (uint16_t *)malloc(65536 * sizeof *rank);
    int rc = -1;
    if (!C->cmx || !C->ct0 || !C->ct1 || !C->cdo || !C->cdv || !gen || !cnt || !rank) goto done;
    size_t tot = 0, db = 0;
    for (size_t c = 0; c < nch; c++) {
        size_t lo = cbd[c], hi = cbd[c + 1];
        if (tot + IMG_DICTMAX > cap) { cap = cap * 2 + IMG_DICTMAX; uint16_t *t = (uint16_t *)realloc(C->cdv, cap * sizeof *t); if (!t) goto done; C->cdv = t; }
        uint16_t *d = C->cdv + tot; size_t nd = 0; uint32_t g = (uint32_t)c + 1;
        for (size_t i = lo; i < hi; i++) {
            unsigned v = x[i];
            if (gen[v] != g) { if (nd == IMG_DICTMAX) { rc = 0; goto done; } gen[v] = g; d[nd++] = (uint16_t)v; }
        }
        qsort(d, nd, sizeof *d, cmp_u16);
        for (size_t k = 0; k < nd; k++) rank[d[k]] = (uint16_t)k;
        db += dict_put(NULL, c ? C->cdv + C->cdo[c - 1] : NULL, c ? tot - C->cdo[c - 1] : 0, d, nd) + CK_THR_BYTES + vi_len((hi - lo) / 64);
        memset(cnt, 0, nd * sizeof *cnt);
        size_t n3 = 0;
        for (size_t i = lo; i < hi; i++) { unsigned r = rank[x[i]]; rk[i] = (uint16_t)r; if (((i - lo) % 3) == 0) { cnt[r]++; n3++; } }
        size_t cum = 0; int got = 0; int t0 = 0, t1 = 0;
        for (size_t k = 0; k < nd && got < 2; k++) {
            cum += cnt[k];
            if (!got && cum * 3 >= n3) { t0 = (int)k; got = 1; }
            if (got == 1 && cum * 3 >= 2 * n3) { t1 = (int)k; got = 2; }
        }
        C->cmx[c] = (unsigned)nd - 1; C->ct0[c] = t0; C->ct1[c] = t1; C->cdo[c] = tot;
        tot += nd;
    }
    C->cdo[nch] = tot; C->dbytes = db;
    rc = 1;
done:
    free(gen); free(cnt); free(rank);
    if (rc != 1) chk_free(C);
    return rc;
}

/* ---- the encoder's search for the chunk boundaries ----
 * The image is cut into blocks of R0 rows; a binary tree over them is searched for the cheapest partition into chunks (aligned
 * runs of blocks). The cost of a chunk is a proxy: the bytes of its dictionary, plus the sum over its samples of log2(1 + |e|)
 * where e is the median-edge residual of the ranks, plus a charge per chunk for the break in the neighbourhood. */
typedef struct {
    const uint16_t *x; size_t m, U; unsigned w; size_t nb;
    float *lg; uint64_t *bm; uint16_t *rank; size_t *cuts, ncut; double pen;
} seg_t;
#define SEG_INF 1e18

static double seg_cost(seg_t *S, size_t b0, size_t b1) {
    const uint16_t *x = S->x; size_t w = S->w;
    size_t lo = b0 * S->U, hi = b1 * S->U < S->m ? b1 * S->U : S->m;
    size_t nd = 0; uint64_t *bm = S->bm;
    for (size_t i = lo; i < hi; i++) {
        unsigned v = x[i]; uint64_t bit = (uint64_t)1 << (v & 63);
        nd += !(bm[v >> 6] & bit); bm[v >> 6] |= bit;
    }
    double bytes = 0;
    if (nd > IMG_DICTMAX) { memset(bm, 0, 1024 * sizeof *bm); return SEG_INF; }
    bytes = (double)(vi_len(nd) + CK_THR_BYTES + 2); size_t prev = 0, k = 0;
    for (unsigned wd = 0; wd < 1024; wd++) {
        uint64_t b = bm[wd];
        if (!b) continue;
        bm[wd] = 0;
        while (b) {
            size_t v = (size_t)wd * 64 + (size_t)__builtin_ctzll(b); b &= b - 1;
            S->rank[v] = (uint16_t)k++; bytes += (double)vi_len(v - prev); prev = v + 1;
        }
    }
    double acc = 0; const uint16_t *rk = S->rank;
    for (size_t r0 = lo; r0 < hi; r0 += w) {
        size_t re = r0 + w < hi ? r0 + w : hi;
        for (size_t i = r0; i < re; i++) {
            int cur = rk[x[i]], p;
            if (r0 == lo) p = i == r0 ? 0 : rk[x[i - 1]];
            else if (i == r0) p = rk[x[i - w]];
            else {
                int a = rk[x[i - 1]], b = rk[x[i - w]], c = rk[x[i - w - 1]], mx = a > b ? a : b, mn = a < b ? a : b;
                p = c >= mx ? mn : c <= mn ? mx : a + b - c;
            }
            int e = cur - p;
            acc += S->lg[e < 0 ? -e : e];
        }
    }
    return acc + 8.0 * bytes * CK_DW + S->pen;
}

static double seg_solve(seg_t *S, size_t b0, size_t b1) {
    size_t n = b1 - b0;
    if (n == 1) { S->cuts[S->ncut++] = b1; return seg_cost(S, b0, b1); }
    size_t half = 1, save = S->ncut;
    while (half * 2 < n) half *= 2;
    double L = seg_solve(S, b0, b0 + half), R = seg_solve(S, b0 + half, b1), tot = L + R;
    if (L >= SEG_INF || R >= SEG_INF) return SEG_INF;
    double own = seg_cost(S, b0, b1);
    if (own <= tot) { S->ncut = save; S->cuts[S->ncut++] = b1; return own; }
    return tot;
}

/* Is a search for per-chunk dictionaries worth its time? A few blocks spread over the image must have far fewer distinct values
 * than their range holds (sparse in the small), and when one dictionary for the whole image would do (gnd, its size, is not 0),
 * stretches of the size of a slice must have clearly fewer values than that. */
static int chunk_screen(const uint16_t *x, size_t m, size_t U, unsigned gnd) {
    size_t nb = m / U, big = 16 * U < m / 2 ? 16 * U : m / 2, nds[8];
    int sparse = 0;
    if (nb < 4) return 0;
    uint32_t *gen = (uint32_t *)calloc(65536, sizeof *gen);
    if (!gen) return 0;
    for (unsigned t = 0; t < 8; t++) {
        size_t lo = (nb * (2 * t + 1) / 16) * U, nd = 0, nn = 0, bs = (m - big) / 7 * t; unsigned mn = 65535, mx = 0; uint32_t g = 2 * t + 1;
        for (size_t i = lo; i < lo + U; i++) { unsigned v = x[i]; if (gen[v] != g) { gen[v] = g; nd++; if (v < mn) mn = v; if (v > mx) mx = v; } }
        sparse += nd <= IMG_DICTMAX && (mx - mn + 1) >= 2 * nd && nd * 4 <= U;
        g++;
        for (size_t i = bs; i < bs + big; i++) { unsigned v = x[i]; if (gen[v] != g) { gen[v] = g; nn++; } }
        nds[t] = nn;
    }
    free(gen);
    if (gnd) { /* the median of the stretches' counts */
        for (unsigned i = 1; i < 8; i++) { size_t v = nds[i]; unsigned j = i; while (j && nds[j - 1] > v) { nds[j] = nds[j - 1]; j--; } nds[j] = v; }
        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: screen median %zu of %u\n", nds[4], gnd);
        if (nds[4] * 100 > 60 * (size_t)gnd) return 0;
    }
    return sparse >= 4;
}

/* The boundaries of the cheapest partition into chunks: *cbd (malloc'ed, nch + 1 entries), or nch 0 when there is no
 * partition worth coding (one chunk, or a chunk with too many values). Returns -1 when out of memory. */
static int chunk_search(const uint16_t *x, size_t m, unsigned w, unsigned gnd, size_t *rows0, size_t **cbd, size_t *nch) {
    *nch = 0; *cbd = NULL;
    size_t r0 = (CK_UNIT + w - 1) / w; if (r0 < CK_MINROWS) r0 = CK_MINROWS;
    size_t U = r0 * w, nb = (m + U - 1) / U;
    seg_t S; memset(&S, 0, sizeof S);
    S.x = x; S.m = m; S.U = U; S.w = w; S.nb = nb;
    S.lg = (float *)malloc(IMG_DICTMAX * sizeof *S.lg); S.bm = (uint64_t *)calloc(1024, sizeof *S.bm);
    S.rank = (uint16_t *)malloc(65536 * sizeof *S.rank);
    S.cuts = (size_t *)malloc((nb + 1) * sizeof *S.cuts);
    int rc = -1;
    if (!S.lg || !S.bm || !S.rank || !S.cuts) goto done;
    rc = 0;
    if (!chunk_screen(x, m, U, gnd)) goto done;
    for (unsigned e = 0; e < IMG_DICTMAX; e++) S.lg[e] = log2f(1.0f + (float)e);
    S.pen = CK_PEN_BITS * (double)w;
    double c = seg_solve(&S, 0, nb);
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: chunk search U=%zu blocks=%zu chunks=%zu proxy=%.0f bytes\n", U, nb, S.ncut, c / 8);
    if (c >= SEG_INF || S.ncut < 2) goto done;
    size_t *b = (size_t *)malloc((S.ncut + 1) * sizeof *b);
    if (!b) { rc = -1; goto done; }
    b[0] = 0;
    for (size_t k = 0; k < S.ncut; k++) b[k + 1] = S.cuts[k] * U < m ? S.cuts[k] * U : m;
    *cbd = b; *nch = S.ncut; *rows0 = r0;
done:
    free(S.lg); free(S.bm); free(S.rank); free(S.cuts);
    return rc;
}

/* ---- estimating the size of a coding ---- */
typedef struct { size_t s, len; } win_t;

/* The stretches of the samples (whole rows) on which the modes are judged: one from the middle, or with multi three spread over
 * the image; the whole image when it is small. */
static unsigned pick_windows(size_t m, unsigned w, int multi, win_t *W) {
    if (m <= IMG_MODESAMP) { W[0].s = 0; W[0].len = m; return 1; }
    if (!multi) { size_t tm = IMG_MODESAMP / w * w; W[0].len = tm; W[0].s = (m - tm) / 2 / w * w; return 1; }
    size_t len = IMG_MODESAMP / 3 / w * w;
    for (unsigned j = 0; j < 3; j++) {
        size_t center = m / 6 * (2 * j + 1), s = center > len / 2 ? (center - len / 2) / w * w : 0;
        if (s + len > m) s = (m - len) / w * w;
        W[j].s = s; W[j].len = len;
    }
    return 3;
}

/* the chunks (and their boundaries relative to s) that intersect x[s..s+len) */
static int win_chunks(const chk_t *ck, size_t s, size_t len, size_t *c0, size_t *nc, size_t **rel) {
    size_t a = 0;
    while (a + 1 < ck->nch && ck->cbd[a + 1] <= s) a++;
    size_t e = a;
    while (e < ck->nch && ck->cbd[e] < s + len) e++;
    *c0 = a; *nc = e - a;
    *rel = (size_t *)malloc((e - a + 1) * sizeof **rel);
    if (!*rel) return -1;
    for (size_t j = 0; j <= e - a; j++) { size_t v = ck->cbd[a + j]; (*rel)[j] = v <= s ? 0 : v - s > len ? len : v - s; }
    return 0;
}

/* The smallest estimated size in bits over the predictor modes, context coarsenings and intensity contexts for the samples in B
 * (rows of w, the values at most maxv, or with ck the ranks in the chunks' dictionaries), judged on the stretches of
 * pick_windows. Outputs: the mode, context coarsening, intensity contexts, thresholds. */
static int eval_modes(imgbuf *B, size_t m, unsigned w, unsigned maxv, uint16_t *sym, uint8_t *cx, uint8_t *rawp, uint32_t *h, unsigned *bmode, unsigned *bcs, unsigned *bic, int *bt0, int *bt1, double *bbits, const chk_t *ck, int multi) {
    win_t W[3]; unsigned nw = pick_windows(m, w, multi, W);
    size_t rawn = 0, tl = 0, c0[3] = { 0, 0, 0 }, nc[3] = { 0, 0, 0 }, *rel[3] = { NULL, NULL, NULL };
    int rc = -1;
    icp_t ic = { .t0 = 0, .t1 = 0, .icm = 3 };
    for (unsigned j = 0; j < nw; j++) tl += W[j].len;
    if (ck) { for (unsigned j = 0; j < nw; j++) if (win_chunks(ck, W[j].s, W[j].len, &c0[j], &nc[j], &rel[j]) < 0) goto done; }
    else if (nw == 1) thirds(B->x + W[0].s, W[0].len, &ic.t0, &ic.t1);
    else thirds(B->x, m, &ic.t0, &ic.t1);
    *bbits = 1e300; *bt0 = ic.t0; *bt1 = ic.t1;
    for (unsigned mode = 0; mode < 5; mode++) {
        memset(h, 0, sizeof(uint32_t) * 3 * IMG_NCTX * IMG_NSYM);
        double rawbits = 0;
        for (unsigned j = 0; j < nw; j++) {
            icp_t wi = ic;
            if (ck) { wi.cbd = rel[j]; wi.cmx = ck->cmx + c0[j]; wi.ct0 = ck->ct0 + c0[j]; wi.ct1 = ck->ct1 + c0[j]; wi.cdv = ck->cdv; wi.cdo = ck->cdo + c0[j]; }
            if (W[j].len == m) {
                if (imgbuf_prep(B, m, ck != NULL) < 0) goto done;
                img_run(0, mode, w, maxv, B, m, sym, cx, rawp, &rawn, NULL, NULL, 0, &wi);
                imgbuf_unprep(B);
            } else {
                imgbuf T; if (imgbuf_new(&T, W[j].len, w) < 0) goto done;
                memcpy(T.x, B->x + W[j].s, W[j].len * sizeof(uint16_t));
                if (imgbuf_prep(&T, W[j].len, ck != NULL) < 0) { imgbuf_free(&T); goto done; }
                img_run(0, mode, w, maxv, &T, W[j].len, sym, cx, rawp, &rawn, NULL, NULL, 0, &wi);
                imgbuf_free(&T);
            }
            double rb; hist_acc(sym, cx, W[j].len, h, &rb); rawbits += rb;
        }
        for (unsigned cs = 0; cs < 3; cs++)
            for (unsigned u = 0; u < 2; u++) {
                double b = est_bits(h, rawbits, cs, u) * (mode == 4 ? 1.015 : mode == 3 ? 1.004 : 1.0);
                if (b < *bbits) { *bbits = b; *bmode = mode; *bcs = cs; *bic = u; }
            }
    }
    if (tl != m) *bbits *= (double)m / (double)tl;
    rc = 0;
done:
    for (unsigned j = 0; j < 3; j++) free(rel[j]);
    return rc;
}

/* Codes samples s[0..m); chooses the value dictionary (none, one for the image, or one per chunk), mode, cs and intensity contexts
 * (P->mode, cs, ic, t0, t1 are outputs).
 * *out: [varint dictionary kind dk: 0 none, 1 one dictionary, 2 chunks]
 *       dk 1: [varint D][D values: the first, then the gaps minus one, varints]
 *       dk 2: [varint rows per block R0][varint chunks][per chunk: varint length in blocks, the dictionary (see dict_put), with
 *             intensity contexts varint t0, varint t1]
 *       then [varint rANS length][rANS][raw bits]. */
static int img_encode(const uint8_t *s, size_t m, ip_t *P, uint8_t **out, size_t *outn) {
    imgbuf B, Bd, Bc; int hasbd = 0, hasbc = 0;
    chk_t C; memset(&C, 0, sizeof C);
    if (imgbuf_new(&B, m, P->w) < 0) return -1;
    if (img_read(s, m, P, B.x) < 0) { imgbuf_free(&B); return -1; }
    uint16_t *sym = (uint16_t *)malloc(m * sizeof *sym);
    uint8_t *cx = (uint8_t *)malloc(m), *rawp = (uint8_t *)malloc(2 * m + 16);
    uint32_t *h = (uint32_t *)malloc(sizeof(uint32_t) * 3 * IMG_NCTX * IMG_NSYM), *vc = (uint32_t *)calloc(65536, sizeof *vc);
    uint16_t *rank = (uint16_t *)malloc(65536 * sizeof *rank);
    size_t *cbd = NULL; int *ninf = NULL;
    int rc = -1;
    if (!sym || !cx || !rawp || !h || !vc || !rank) goto done;
    imgbuf *cur = &B; unsigned maxv = 0xFFFFu >> P->shift, bmode = 0, bcs = 0, bic = 0; int bt0 = 0, bt1 = 0; double bbits, hbytes = 0;
    if (eval_modes(&B, m, P->w, maxv, sym, cx, rawp, h, &bmode, &bcs, &bic, &bt0, &bt1, &bbits, NULL, 0) < 0) goto done;
    /* a sparse value set (a scaled or companded image) is better coded as ranks in the sorted list of the values present */
    unsigned nd = 0, lo = 65535, hi = 0;
    for (size_t i = 0; i < m; i++) vc[B.x[i]]++;
    for (unsigned v = 0; v < 65536; v++) if (vc[v]) { nd++; if (v < lo) lo = v; hi = v; }
    unsigned usedict = 0, usechunk = 0;
    if (nd >= 2 && nd <= IMG_DICTMAX && (hi - lo + 1) >= 2 * nd && nd <= m / 8) {
        unsigned k = 0; size_t hb = 0, prev = 0;
        for (unsigned v = 0; v < 65536; v++) if (vc[v]) { rank[v] = (uint16_t)k++; hb += 1 + ((v - prev) >> 7 ? 1 : 0); prev = v + 1; }
        if (imgbuf_new(&Bd, m, P->w) < 0) goto done;
        hasbd = 1;
        for (size_t i = 0; i < m; i++) Bd.x[i] = rank[B.x[i]];
        unsigned dm, dcs, dic; int dt0, dt1; double dbits;
        if (eval_modes(&Bd, m, P->w, nd - 1, sym, cx, rawp, h, &dm, &dcs, &dic, &dt0, &dt1, &dbits, NULL, 0) < 0) goto done;
        if (dbits + 8.0 * (double)hb < bbits) { usedict = 1; cur = &Bd; bmode = dm; bcs = dcs; bic = dic; bt0 = dt0; bt1 = dt1; bbits = dbits + 8.0 * (double)hb; maxv = nd - 1; hbytes = (double)hb; }
        else { imgbuf_free(&Bd); hasbd = 0; }
    }
    /* per-chunk dictionaries: the partition is searched on a proxy; the coding of the partition is then judged, on stretches
     * spread over the image, against the best of the others */
    if (!getenv("HZ_NOCHUNK")) {
        size_t nch = 0, rows0 = 0;
        int sr = chunk_search(B.x, m, P->w, nd <= IMG_DICTMAX ? nd : 0, &rows0, &cbd, &nch);
        if (sr < 0) goto done;
        if (nch >= 2) {
            if (imgbuf_new(&Bc, m, P->w) < 0) goto done;
            hasbc = 1;
            int br = chunk_build(B.x, cbd, nch, rows0, Bc.x, &C);
            cbd = NULL;
            if (br < 0) goto done;
            if (br == 1) {
                unsigned dm, dcs, dic, om, ocs, oic; int dt0, dt1, ot0, ot1; double dbits, obits;
                if (eval_modes(&Bc, m, P->w, 0, sym, cx, rawp, h, &dm, &dcs, &dic, &dt0, &dt1, &dbits, &C, 1) < 0) goto done;
                dbits += 8.0 * (double)C.dbytes;
                if (eval_modes(cur, m, P->w, maxv, sym, cx, rawp, h, &om, &ocs, &oic, &ot0, &ot1, &obits, NULL, 1) < 0) goto done;
                obits += 8.0 * hbytes;
                if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: chunks %zu (dict %zu bytes) est %.0f bytes vs %.0f without\n", nch, C.dbytes, dbits / 8, obits / 8);
                if (dbits < obits) {
                    usechunk = 1; usedict = 0; cur = &Bc; bmode = dm; bcs = dcs; bic = dic; bbits = dbits;
                    if (hasbd) { imgbuf_free(&Bd); hasbd = 0; }
                }
            }
        }
        if (!usechunk) { if (hasbc) imgbuf_free(&Bc); hasbc = 0; chk_free(&C); }
    }
    size_t rawn = 0;
    icp_t icp = { .t0 = bic ? bt0 : INT32_MAX, .t1 = bic ? bt1 : INT32_MAX, .icm = bic ? 3u : 1u };
    if (usechunk) {
        icp.cbd = C.cbd; icp.cmx = C.cmx; icp.cdv = C.cdv; icp.cdo = C.cdo; icp.ct0 = C.ct0; icp.ct1 = C.ct1;
        if (!bic) {
            ninf = (int *)malloc(C.nch * sizeof *ninf);
            if (!ninf) goto done;
            for (size_t c = 0; c < C.nch; c++) ninf[c] = INT32_MAX;
            icp.ct0 = icp.ct1 = ninf;
        }
        bt0 = bt1 = 0;
    }
    if (imgbuf_prep(cur, m, usechunk) < 0) goto done;
    img_run(0, bmode, P->w, maxv, cur, m, sym, cx, rawp, &rawn, NULL, NULL, 0, &icp);
    imgbuf_unprep(cur);
    P->mode = bmode; P->cs = bcs; P->ic = bic; P->t0 = (unsigned)bt0; P->t1 = (unsigned)bt1;
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: image m=%zu w=%u be=%u sg=%u shift=%u dict=%u chunks=%zu mode=%u cs=%u ic=%u est=%.0f bytes\n", m, P->w, P->be, P->sg, P->shift, usedict ? nd : 0, usechunk ? C.nch : 0, bmode, bcs, bic, bbits / 8);
    for (size_t i = 0; i < m; i++) cx[i] = (uint8_t)(((cx[i] & 63) >> bcs) * icp.icm + (cx[i] >> 6));
    unsigned nctx = (((IMG_NCTX - 1) >> bcs) + 1) * icp.icm;
    size_t cap = sbe_mc_bound(m, IMG_NSYM, nctx), rn = 0;
    uint8_t *rs = (uint8_t *)malloc(cap);
    if (!rs) goto done;
    if (sbe_mc_encode(sym, cx, m, IMG_NSYM, nctx, rs, cap, &rn) < 0) { free(rs); goto done; }
    size_t dcap = usechunk ? C.cdo[C.nch] * 3 + C.nch * 24 + (C.cdo[C.nch] + 7) / 8 * 2 : usedict ? 3 * (size_t)nd : 0;
    uint8_t *o = (uint8_t *)malloc(rn + rawn + dcap + 32);
    if (!o) { free(rs); goto done; }
    uint8_t *q = o;
    if (usechunk) {
        size_t U = C.rows0 * P->w;
        put_vi(&q, 2); put_vi(&q, C.rows0); put_vi(&q, C.nch);
        for (size_t c = 0; c < C.nch; c++) {
            put_vi(&q, (C.cbd[c + 1] - C.cbd[c] + U - 1) / U);
            dict_put(&q, c ? C.cdv + C.cdo[c - 1] : NULL, c ? C.cdo[c] - C.cdo[c - 1] : 0, C.cdv + C.cdo[c], C.cdo[c + 1] - C.cdo[c]);
            if (bic) { put_vi(&q, (uint64_t)C.ct0[c]); put_vi(&q, (uint64_t)C.ct1[c]); }
        }
    } else if (usedict) {
        put_vi(&q, 1); put_vi(&q, nd);
        size_t prev = 0;
        for (unsigned v = 0; v < 65536; v++) if (vc[v]) { put_vi(&q, v - prev); prev = (size_t)v + 1; }
    } else put_vi(&q, 0);
    put_vi(&q, rn);
    memcpy(q, rs, rn); q += rn; memcpy(q, rawp, rawn); q += rawn;
    free(rs);
    *out = o; *outn = (size_t)(q - o);
    rc = 0;
done:
    free(sym); free(cx); free(rawp); free(h); free(vc); free(rank); free(ninf); free(cbd); imgbuf_free(&B);
    if (hasbd) imgbuf_free(&Bd);
    if (hasbc) imgbuf_free(&Bc);
    chk_free(&C);
    return rc;
}

static int img_decode(const uint8_t *body, size_t bn, size_t m, const ip_t *P, uint8_t *dst) {
    const uint8_t *q = body, *end = body + bn; uint64_t rl, dk, nd = 0;
    chk_t C; memset(&C, 0, sizeof C);
    if (get_vi(&q, end, &dk) < 0 || dk > 2) return -1;
    uint16_t *dv = NULL; /* rank to value; zero beyond the dictionary, so that no decoded rank can index out of it */
    if (dk == 1) {
        if (get_vi(&q, end, &nd) < 0 || nd < 1 || nd > IMG_DICTMAX) return -1;
        dv = (uint16_t *)calloc(65536, sizeof *dv);
        if (!dv) return -1;
        uint64_t prev = 0;
        for (uint64_t k = 0; k < nd; k++) {
            uint64_t g;
            if (get_vi(&q, end, &g) < 0 || g > 65535 || prev + g > 65535) { free(dv); return -1; }
            dv[k] = (uint16_t)(prev + g); prev += g + 1;
        }
    } else if (dk == 2) {
        uint64_t R0, nch, U;
        if (get_vi(&q, end, &R0) < 0 || R0 < CK_MINROWS || R0 > m / P->w + 1 || get_vi(&q, end, &nch) < 0) return -1;
        U = R0 * P->w;
        if (nch < 1 || nch > (uint64_t)(end - q) / 3 || nch > m) return -1;
        C.nch = (size_t)nch; C.rows0 = (size_t)R0;
        C.cbd = (size_t *)malloc((nch + 1) * sizeof *C.cbd);
        C.cmx = (unsigned *)malloc(nch * sizeof *C.cmx); C.ct0 = (int *)malloc(nch * sizeof *C.ct0); C.ct1 = (int *)malloc(nch * sizeof *C.ct1);
        C.cdo = (size_t *)malloc((nch + 1) * sizeof *C.cdo);
        size_t cap = 4096; C.cdv = (uint16_t *)malloc(cap * sizeof *C.cdv);
        if (!C.cbd || !C.cmx || !C.ct0 || !C.ct1 || !C.cdo || !C.cdv) { chk_free(&C); return -1; }
        uint16_t *nw = (uint16_t *)malloc(IMG_DICTMAX * sizeof *nw);
        if (!nw) { chk_free(&C); return -1; }
        size_t tot = 0; C.cbd[0] = 0;
        for (size_t c = 0; c < nch; c++) {
            uint64_t head, d, g, len, prev = 0;
            if (get_vi(&q, end, &len) < 0 || len < 1 || len > m / U + 1 || C.cbd[c] >= m) { chk_free(&C); free(nw); return -1; }
            C.cbd[c + 1] = (size_t)(C.cbd[c] + len * U < m ? C.cbd[c] + len * U : m);
            if (get_vi(&q, end, &head) < 0) { chk_free(&C); free(nw); return -1; }
            if (tot + IMG_DICTMAX > cap) { cap = cap * 2 + IMG_DICTMAX; uint16_t *t = (uint16_t *)realloc(C.cdv, cap * sizeof *t); if (!t) { chk_free(&C); free(nw); return -1; } C.cdv = t; }
            C.cdo[c] = tot;
            if (!(head & 1)) {
                d = head >> 1;
                if (d < 1 || d > IMG_DICTMAX || d > (uint64_t)(end - q)) { chk_free(&C); free(nw); return -1; }
                for (uint64_t k = 0; k < d; k++) {
                    if (get_vi(&q, end, &g) < 0 || g > 65535 || prev + g > 65535) { chk_free(&C); free(nw); return -1; }
                    C.cdv[tot++] = (uint16_t)(prev + g); prev += g + 1;
                }
            } else { /* the previous chunk's values that are kept, merged with the new ones */
                uint64_t nn = head >> 1; size_t np = c ? C.cdo[c] - C.cdo[c - 1] : 0;
                if (!c || nn > IMG_DICTMAX || (np + 7) / 8 > (size_t)(end - q)) { chk_free(&C); free(nw); return -1; }
                const uint8_t *bm = q; q += (np + 7) / 8;
                for (uint64_t k = 0; k < nn; k++) {
                    if (get_vi(&q, end, &g) < 0 || g > 65535 || prev + g > 65535) { chk_free(&C); free(nw); return -1; }
                    nw[k] = (uint16_t)(prev + g); prev += g + 1;
                }
                const uint16_t *pv = C.cdv + C.cdo[c - 1]; size_t j = 0;
                for (size_t i = 0; i < np; i++) {
                    if (!(bm[i >> 3] >> (i & 7) & 1)) continue;
                    while (j < nn && nw[j] < pv[i]) C.cdv[tot++] = nw[j++];
                    C.cdv[tot++] = pv[i];
                    if (tot - C.cdo[c] > IMG_DICTMAX) { chk_free(&C); free(nw); return -1; }
                }
                while (j < nn) C.cdv[tot++] = nw[j++];
                d = tot - C.cdo[c];
                if (d < 1 || d > IMG_DICTMAX) { chk_free(&C); free(nw); return -1; }
            }
            C.cmx[c] = (unsigned)d - 1;
            if (P->ic) {
                uint64_t a, b;
                if (get_vi(&q, end, &a) < 0 || get_vi(&q, end, &b) < 0 || a > 65535 || b > 65535) { chk_free(&C); free(nw); return -1; }
                C.ct0[c] = (int)a; C.ct1[c] = (int)b;
            } else C.ct0[c] = C.ct1[c] = INT32_MAX;
        }
        free(nw);
        C.cdo[nch] = tot;
        if (C.cbd[nch] != m) { chk_free(&C); return -1; }
    }
    if (get_vi(&q, end, &rl) < 0 || rl > (uint64_t)(end - q)) { free(dv); chk_free(&C); return -1; }
    imgbuf B;
    if (imgbuf_new(&B, m, P->w) < 0 || imgbuf_prep(&B, m, dk == 2) < 0) { imgbuf_free(&B); free(dv); chk_free(&C); return -1; }
    icp_t icp = { .t0 = P->ic ? (int)P->t0 : INT32_MAX, .t1 = P->ic ? (int)P->t1 : INT32_MAX, .icm = P->ic ? 3u : 1u };
    if (dk == 2) { icp.cbd = C.cbd; icp.cmx = C.cmx; icp.ct0 = C.ct0; icp.ct1 = C.ct1; icp.cdv = C.cdv; icp.cdo = C.cdo; }
    sbe_mc mc; unsigned nctx = (((IMG_NCTX - 1) >> P->cs) + 1) * icp.icm;
    if (sbe_mc_open(&mc, q, (size_t)rl, IMG_NSYM, nctx) < 0) { imgbuf_free(&B); free(dv); chk_free(&C); return -1; }
    rbits rb = { q + rl, (size_t)(end - q) - (size_t)rl, 0, 0, 0, 0 };
    img_run(1, P->mode, P->w, dk == 1 ? (unsigned)nd - 1 : 0xFFFFu >> P->shift, &B, m, NULL, NULL, NULL, NULL, &mc, &rb, P->cs, &icp);
    size_t used; int ok = sbe_mc_finish(&mc, q, &used) == 0 && !rb.err && used == rl;
    sbe_mc_close(&mc);
    if (ok) {
        unsigned flip = P->sg ? 0x8000u : 0;
        size_t nchunk = dk == 2 ? C.nch : 1;
        for (size_t c = 0; c < nchunk; c++) {
            size_t lo = dk == 2 ? C.cbd[c] : 0, hi = dk == 2 ? C.cbd[c + 1] : m;
            const uint16_t *d = dk == 2 ? C.cdv + C.cdo[c] : dv; size_t dn = dk == 2 ? C.cdo[c + 1] - C.cdo[c] : 65536;
            for (size_t i = lo; i < hi; i++) {
                unsigned x = B.x[i];
                if (dk) x = x < dn ? d[x] : 0;
                unsigned v = (((x << P->shift) | P->low) ^ flip) & 0xFFFFu;
                if (P->be) { dst[2 * i] = (uint8_t)(v >> 8); dst[2 * i + 1] = (uint8_t)v; } else { dst[2 * i] = (uint8_t)v; dst[2 * i + 1] = (uint8_t)(v >> 8); }
            }
        }
    }
    imgbuf_free(&B); free(dv); chk_free(&C);
    return ok ? 0 : -1;
}

/* ---- float arrays (kind 2) ----
 * Values of 2, 4 or 8 bytes (little-endian) read as sign, exponent and mantissa fields. The symbol of a value is its
 * (exponent, sign) pair, or a special symbol for an exact zero; the mantissa follows raw (without the low bits that are zero
 * in every value). The symbols are coded with sbe_mc, a table per block of values (and per "the previous value was zero").
 * Payload (kind 2): byte 2, varint region offset, varint values m, byte hypothesis, byte tz, varint values per block,
 * varint rANS length, the rANS stream, then the raw mantissa bits. */
#define FP_WIN 2048u
#define FP_MIN ((size_t)16384) /* fewest values in a region */
#define FP_MAXVAL ((size_t)1 << 26) /* most values in a region */
#define FP_BLK 32768u          /* values per table block, at least */
#define FP_TRIAL ((size_t)1 << 15)
static const struct { unsigned w, eb, mb; } FH[4] = { { 4, 8, 23 }, { 2, 5, 10 }, { 2, 8, 7 }, { 8, 11, 52 } };

static inline uint64_t ld_le(const uint8_t *p, unsigned w) {
    uint64_t v = 0;
    for (unsigned k = w; k-- > 0;) v = v << 8 | p[k];
    return v;
}
static inline void st_le(uint8_t *p, uint64_t v, unsigned w) { for (unsigned k = 0; k < w; k++) { p[k] = (uint8_t)v; v >>= 8; } }

/* symbol of a value under hypothesis h */
static inline unsigned fp_sym(uint64_t v, unsigned h) {
    unsigned eb = FH[h].eb, mb = FH[h].mb;
    if (!v) return 1u << (eb + 1);
    return (unsigned)(((v >> mb) & ((1u << eb) - 1)) << 1 | (v >> (eb + mb)));
}

/* estimated bits per value of cnt values at p under hypothesis h: entropy of the symbols (order 0) plus the raw mantissa */
static double fp_cost(const uint8_t *p, size_t cnt, unsigned h, unsigned tz, unsigned *orm, uint32_t *hist, double *mant) {
    unsigned w = FH[h].w, eb = FH[h].eb, mb = FH[h].mb, ns = (1u << (eb + 1)) + 1;
    memset(hist, 0, ns * sizeof *hist);
    uint64_t om = 0, mm = ((uint64_t)1 << mb) - 1; size_t nz = 0;
    unsigned mt = mb < 8 ? mb : 8; uint32_t mh[256]; memset(mh, 0, sizeof mh);
    for (size_t i = 0; i < cnt; i++) {
        uint64_t v = ld_le(p + w * i, w);
        hist[fp_sym(v, h)]++;
        if (v) { nz++; om |= v & mm; mh[(v & mm) >> (mb - mt)]++; }
    }
    if (mant) { /* entropy of the top mantissa bits as a fraction of their width: 1 for the noise of real floats */
        double e = 0; for (unsigned s = 0; s < (1u << mt); s++) if (mh[s]) e -= mh[s] * log2((double)mh[s] / (double)nz);
        *mant = nz ? e / ((double)nz * mt) : 0;
    }
    if (orm) *orm = om ? (unsigned)__builtin_ctzll(om) : mb;
    unsigned t = orm ? *orm : tz;
    double bits = 0;
    for (unsigned s = 0; s < ns; s++) if (hist[s]) bits -= hist[s] * log2((double)hist[s] / (double)cnt);
    bits += (double)nz * (double)(mb > t ? mb - t : 0);
    return bits / (double)cnt;
}

static int fp_detect(const uint8_t *in, size_t n, struct num_plan *P) {
    if (n < 4 * FP_MIN) return 0;
    uint32_t *hist = (uint32_t *)malloc(4098 * sizeof *hist);
    if (!hist) return -1;
    double best = 1e30; unsigned bh = 0, bph = 0, btz = 0;
    size_t mid = n / 2;
    for (unsigned h = 0; h < 4; h++) {
        unsigned w = FH[h].w; size_t cnt = 65536 / (w / 2); if (cnt * w > n / 2) cnt = n / 2 / w;
        for (unsigned ph = 0; ph < w; ph++) {
            unsigned tz; double mant;
            double bits = fp_cost(in + ((mid - cnt * w / 2) & ~(size_t)7) + ph, cnt, h, 0, &tz, hist, &mant);
            double ratio = bits / (8.0 * w);
            if (ratio < best && mant >= 0.95) { best = ratio; bh = h; bph = ph; btz = tz; }
        }
    }
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: float hypothesis %u phase %u ratio %.3f tz %u\n", bh, bph, best, btz);
    if (best > 0.92) { free(hist); return 0; }
    unsigned w = FH[bh].w;
    /* the region: the longest run of windows (gaps of up to two windows allowed) that look like the same kind of floats */
    size_t total = (n - bph) / w, nwin = total / FP_WIN;
    size_t bs = 0, be_ = 0, bl = 0, rs = 0, last = 0; int inrun = 0; unsigned gap = 0;
    for (size_t k = 0; k <= nwin; k++) {
        int good = 0;
        if (k < nwin) good = fp_cost(in + bph + w * k * FP_WIN, FP_WIN, bh, btz, NULL, hist, NULL) / (8.0 * w) <= 0.95;
        if (good) { if (!inrun) { rs = k; inrun = 1; } last = k; gap = 0; }
        else if (inrun && (++gap > 2 || k == nwin)) {
            if (last - rs + 1 > bl) { bl = last - rs + 1; bs = rs; be_ = last; }
            inrun = 0; gap = 0;
        }
    }
    free(hist);
    if (!bl) return 0;
    size_t m = (be_ + 1 - bs) * FP_WIN;
    if (be_ + 1 == nwin) m = total - bs * FP_WIN;
    if (m > FP_MAXVAL) m = FP_MAXVAL;
    if (m < FP_MIN) return 0;
    P->kind = 2; P->off = bph + (size_t)w * bs * FP_WIN; P->m = m; P->n = n; P->esz = w;
    P->fp.hyp = bh; P->fp.tz = btz;
    return 1;
}

typedef struct { uint64_t acc; unsigned nb; size_t pos; uint8_t *p; } bitw;
static inline void bw_put32(bitw *b, uint64_t v, unsigned n) { /* n <= 32 */
    b->acc |= v << b->nb; b->nb += n;
    while (b->nb >= 8) { b->p[b->pos++] = (uint8_t)b->acc; b->acc >>= 8; b->nb -= 8; }
}
static inline uint64_t rb_getn(rbits *b, unsigned n) { /* n <= 52 */
    uint64_t v = 0; unsigned sh = 0;
    while (n) { unsigned k = n > 16 ? 16 : n; v |= (uint64_t)rb_get(b, k) << sh; sh += k; n -= k; }
    return v;
}

static int fp_encode(const uint8_t *s, size_t m, fp_t *F, uint8_t **out, size_t *outn) {
    unsigned h = F->hyp, w = FH[h].w, eb = FH[h].eb, mb = FH[h].mb, ns = (1u << (eb + 1)) + 1, Z = ns - 1;
    uint64_t mm = ((uint64_t)1 << mb) - 1, om = 0;
    for (size_t i = 0; i < m; i++) { uint64_t v = ld_le(s + w * i, w); if (v) om |= v & mm; }
    unsigned tz = om ? (unsigned)__builtin_ctzll(om) : mb;
    F->tz = tz;
    size_t blk = FP_BLK; if ((m + 126) / 127 > blk) blk = (m + 126) / 127;
    F->blk = blk;
    size_t nblk = (m + blk - 1) / blk; unsigned nctx = (unsigned)(2 * nblk);
    uint16_t *sym = (uint16_t *)malloc(m * sizeof *sym);
    uint8_t *cx = (uint8_t *)malloc(m), *raw = (uint8_t *)malloc(m * (size_t)(mb - tz) / 8 + 16);
    int rc = -1;
    if (!sym || !cx || !raw) goto done;
    bitw bw = { 0, 0, 0, raw };
    unsigned pz = 0;
    for (size_t i = 0; i < m; i++) {
        uint64_t v = ld_le(s + w * i, w);
        unsigned sy = fp_sym(v, h);
        sym[i] = (uint16_t)sy; cx[i] = (uint8_t)(2 * (i / blk) + pz); pz = sy == Z;
        if (sy != Z && mb > tz) { uint64_t mant = (v & mm) >> tz; unsigned nb = mb - tz; if (nb > 32) { bw_put32(&bw, mant & 0xFFFFFFFFu, 32); bw_put32(&bw, mant >> 32, nb - 32); } else bw_put32(&bw, mant, nb); }
    }
    if (bw.nb) raw[bw.pos++] = (uint8_t)bw.acc;
    size_t cap = sbe_mc_bound(m, ns, nctx), rn = 0;
    uint8_t *rs = (uint8_t *)malloc(cap);
    if (!rs) goto done;
    if (sbe_mc_encode(sym, cx, m, ns, nctx, rs, cap, &rn) < 0) { free(rs); goto done; }
    uint8_t *o = (uint8_t *)malloc(rn + bw.pos + 16);
    if (!o) { free(rs); goto done; }
    uint8_t *q = o; put_vi(&q, rn);
    memcpy(q, rs, rn); q += rn; memcpy(q, raw, bw.pos); q += bw.pos;
    free(rs);
    *out = o; *outn = (size_t)(q - o);
    rc = 0;
done:
    free(sym); free(cx); free(raw);
    return rc;
}

static int fp_decode(const uint8_t *body, size_t bn, size_t m, const fp_t *F, uint8_t *dst) {
    unsigned h = F->hyp, w = FH[h].w, eb = FH[h].eb, mb = FH[h].mb, tz = F->tz, ns = (1u << (eb + 1)) + 1, Z = ns - 1;
    size_t blk = F->blk, nblk = (m + blk - 1) / blk;
    if (tz > mb || blk < 1 || nblk > 127) return -1;
    const uint8_t *q = body, *end = body + bn; uint64_t rl;
    if (get_vi(&q, end, &rl) < 0 || rl > (uint64_t)(end - q)) return -1;
    sbe_mc mc;
    if (sbe_mc_open(&mc, q, (size_t)rl, ns, (unsigned)(2 * nblk)) < 0) return -1;
    rbits rb = { q + rl, (size_t)(end - q) - (size_t)rl, 0, 0, 0, 0 };
    unsigned pz = 0; size_t bi = 0, left = blk;
    for (size_t i = 0; i < m; i++) {
        unsigned sy = sbe_mc_get(&mc, (unsigned)(2 * bi) + pz);
        uint64_t v = 0;
        if (sy != Z) {
            v = (uint64_t)(sy >> 1) << mb | (uint64_t)(sy & 1) << (eb + mb);
            if (mb > tz) v |= rb_getn(&rb, mb - tz) << tz;
        }
        pz = sy == Z;
        st_le(dst + w * i, v, w);
        if (--left == 0) { bi++; left = blk; }
    }
    size_t used; int ok = sbe_mc_finish(&mc, q, &used) == 0 && !rb.err && used == rl;
    sbe_mc_close(&mc);
    return ok ? 0 : -1;
}

/* ---- plan and container ---- */
int num_plan_make(const uint8_t *in, size_t n, num_plan **out) {
    struct num_plan P; memset(&P, 0, sizeof P);
    int r = img_detect(in, n, &P);
    if (r == 1) { P.kind = 1; P.esz = 2; }
    if (r == 0) r = fp_detect(in, n, &P);
    if (r <= 0) return r;
    num_plan *p = (num_plan *)malloc(sizeof *p);
    if (!p) return -1;
    *p = P; *out = p;
    return 1;
}
void num_plan_free(num_plan *p) { free(p); }

int num_plan_wants_trial(const num_plan *p) { return p->kind == 1; }

/* the trial slice: whole rows (images) or whole values */
void num_plan_trial(const num_plan *p, size_t *off, size_t *len) {
    size_t unit = p->kind == 1 ? p->ip.w : 1, cap = p->kind == 1 ? IMG_TRIAL : FP_TRIAL;
    size_t s = p->m < cap ? p->m : cap / unit * unit, so = (p->m - s) / 2 / unit * unit;
    *off = p->off + p->esz * so; *len = p->esz * s;
}

size_t num_plan_slice_bytes(const num_plan *p, const uint8_t *in) {
    size_t off, len; num_plan_trial(p, &off, &len);
    uint8_t *o = NULL; size_t on = 0;
    if (p->kind == 1) { ip_t ip = p->ip; if (img_encode(in + off, len / 2, &ip, &o, &on) < 0) return 0; }
    else { fp_t fp = p->fp; if (fp_encode(in + off, len / p->esz, &fp, &o, &on) < 0) return 0; }
    free(o);
    return on + 16;
}

int num_plan_encode(const num_plan *p, const uint8_t *in, size_t n, uint8_t **pay, size_t *payn, uint8_t **rest, size_t *restn) {
    uint8_t *body = NULL; size_t bn = 0;
    ip_t ip = p->ip; fp_t fp = p->fp;
    if (p->kind == 1) { if (img_encode(in + p->off, p->m, &ip, &body, &bn) < 0) return -1; }
    else if (fp_encode(in + p->off, p->m, &fp, &body, &bn) < 0) return -1;
    uint8_t *o = (uint8_t *)malloc(bn + 64), *q = o;
    if (!o) { free(body); return -1; }
    *q++ = (uint8_t)p->kind; put_vi(&q, p->off); put_vi(&q, p->m);
    if (p->kind == 1) {
        put_vi(&q, ip.w);
        *q++ = (uint8_t)(ip.be | ip.sg << 1 | ip.cs << 2 | ip.mode << 4 | ip.ic << 7);
        *q++ = (uint8_t)ip.shift; put_vi(&q, ip.low);
        if (ip.ic) { put_vi(&q, ip.t0); put_vi(&q, ip.t1); }
    } else {
        *q++ = (uint8_t)fp.hyp; *q++ = (uint8_t)fp.tz; put_vi(&q, fp.blk);
    }
    memcpy(q, body, bn); q += bn; free(body);
    size_t rb = p->esz * p->m, rn = n - rb;
    uint8_t *r = (uint8_t *)malloc(rn ? rn : 1);
    if (!r) { free(o); return -1; }
    memcpy(r, in, p->off); memcpy(r + p->off, in + p->off + rb, n - p->off - rb);
    *pay = o; *payn = (size_t)(q - o); *rest = r; *restn = rn;
    return 0;
}

/* header of a payload: kind, region (offset, values, bytes per value), parameters, the body after them */
typedef struct { int kind; size_t off, m, esz; ip_t ip; fp_t fp; const uint8_t *body; } hdr_t;
static int hdr_parse(const uint8_t *pay, size_t payn, size_t n, hdr_t *H) {
    const uint8_t *q = pay, *end = pay + payn; uint64_t v;
    if (payn < 2 || (*q != 1 && *q != 2)) return -1;
    H->kind = *q++;
    if (get_vi(&q, end, &v) < 0) return -1;
    H->off = (size_t)v;
    if (get_vi(&q, end, &v) < 0) return -1;
    H->m = (size_t)v;
    if (H->kind == 1) {
        ip_t *ip = &H->ip; H->esz = 2;
        if (get_vi(&q, end, &v) < 0 || v < 8 || v > 65535) return -1;
        ip->w = (unsigned)v;
        if (end - q < 2) return -1;
        unsigned fl = *q++; ip->be = fl & 1; ip->sg = fl >> 1 & 1; ip->cs = fl >> 2 & 3; ip->mode = fl >> 4 & 7; ip->ic = fl >> 7; ip->shift = *q++;
        if (ip->cs > 2 || ip->mode > 4 || ip->shift > 12) return -1;
        if (get_vi(&q, end, &v) < 0 || v >= (1ull << ip->shift)) return -1;
        ip->low = (unsigned)v;
        if (ip->ic) {
            if (get_vi(&q, end, &v) < 0 || v > 65535) return -1;
            ip->t0 = (unsigned)v;
            if (get_vi(&q, end, &v) < 0 || v > 65535) return -1;
            ip->t1 = (unsigned)v;
        }
    } else {
        if (end - q < 2 || *q > 3) return -1;
        H->fp.hyp = *q++; H->fp.tz = *q++; H->esz = FH[H->fp.hyp].w;
        if (get_vi(&q, end, &v) < 0 || v < 1 || v > ((uint64_t)1 << 40)) return -1;
        H->fp.blk = (size_t)v;
    }
    if (H->m < 1 || H->m > n / H->esz || H->off > n - H->esz * H->m) return -1;
    H->body = q;
    return 0;
}

size_t num_rest_size(const uint8_t *pay, size_t payn, size_t n) {
    hdr_t H;
    if (hdr_parse(pay, payn, n, &H) < 0) return (size_t)-1;
    return n - H.esz * H.m;
}

int num_decode(const uint8_t *pay, size_t payn, const uint8_t *rest, size_t restn, uint8_t *out, size_t n) {
    hdr_t H;
    if (hdr_parse(pay, payn, n, &H) < 0 || restn != n - H.esz * H.m) return -1;
    size_t bn = (size_t)(pay + payn - H.body), rb = H.esz * H.m;
    if (H.kind == 1 ? img_decode(H.body, bn, H.m, &H.ip, out + H.off) < 0 : fp_decode(H.body, bn, H.m, &H.fp, out + H.off) < 0) return -1;
    memcpy(out, rest, H.off); memcpy(out + H.off + rb, rest + H.off, n - H.off - rb);
    return 0;
}
