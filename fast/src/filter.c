/* filter.c: per-block reversible pre-filters, chosen by cheap statistics.
 *  - x86 BCJ: rel32 targets of CALL/JMP (E8/E9) become absolute addresses.
 *  - TD: byte-plane split at stride s, then a delta inside each plane.
 *  - S16: 16-bit samples predicted from the left (or by the median edge detector for images),
 *    residual zigzagged and split into byte planes.
 * All filters keep the length, so LZ positions stay the same. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>
#include "filter.h"
#include "hf.h"
#if defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#endif

#define FLT_BLK ((size_t)1 << 18)
#define FLT_SAMPLE ((size_t)1 << 15)
#define FLT_TRIAL FLT_BLK
#ifndef F_TRIAL_PASSES
#define F_TRIAL_PASSES 1 /* the trials only compare sizes: one parse pass is enough */
#endif
enum { FM_NONE = 0, FM_BCJ = 1, FM_TD = 2, FM_S16 = 8, FM_S16_2D = 9, FM_S16_ST = 10, FM_S16_PL = 16 }; /* FM_TD + k: stride FLT_STRIDE[k]; FM_S16_2D and FM_S16_PL + k carry a u16 row width */
#define FLT_NPL 5 /* FM_S16_PL + k (k < FLT_NPL): 2D predictor ((4 + k) * (left + above) - 2k * aboveleft) / 8: k = 0 averages the two neighbours (noisy images), k = 4 is the plane a + b - c */
static inline int has_arg(unsigned mode) { return mode == FM_S16_2D || (mode >= FM_S16_PL && mode < FM_S16_PL + FLT_NPL); }
static const unsigned char FLT_STRIDE[] = { 1, 2, 3, 4, 6, 8 };
#define FLT_NSTRIDE ((int)sizeof FLT_STRIDE)

/* ---- x86 BCJ ----
 * CALL/JMP (E8/E9 rel32): when the top byte of the 32-bit displacement is 00 or FF, the displacement
 * becomes an absolute address (low 25 bits, sign kept in the top byte). Conditional jumps (0F 8x) were
 * tried and are worse as absolute addresses.
 * A visited E8/E9 that was not converted looked at the byte 4 positions on. A later conversion within
 * 3 bytes rewrites that byte, and the decoder must still see the opcode as unconverted. So when such
 * opcodes precede a conversion, the address is walked through the (permutation) conversion again until
 * the bytes they inspect are neither 00 nor FF; the decoder walks back the same way.
 * mode 0: statistics only (p is not modified), 1: encode, 2: decode. */
#define BCJ_M25 0x1FFFFFFu
static inline uint32_t bcj_sext(uint32_t x25) { return (x25 ^ 0x1000000u) - 0x1000000u; }

static int bcj_scan(uint8_t *p, size_t n, uint32_t base, int mode, uint8_t *tab, unsigned *stat) {
    unsigned c = 0, r_rel = 0, r_abs = 0;
    unsigned pm = 0; /* bit k: position i-1-k was a visited, unconverted opcode */
    if (mode == 0) memset(tab, 0, 2 * 65536);
    for (size_t i = 0; i + 5 <= n;) {
        if (n - i >= 13) { /* jump over up to 8 bytes that are not E8/E9 at once (a zero byte of (v & 0xFE) ^ 0xE8 marks the first opcode) */
            uint64_t v;
            memcpy(&v, p + i, 8);
            uint64_t y = (v & 0xFEFEFEFEFEFEFEFEull) ^ 0xE8E8E8E8E8E8E8E8ull;
            uint64_t t = (y - 0x0101010101010101ull) & ~y & 0x8080808080808080ull;
            if (!t) { i += 8; pm = 0; continue; }
            unsigned k = (unsigned)__builtin_ctzll(t) >> 3;
            i += k; pm = (pm << k) & 7;
        }
        if ((p[i] & 0xFE) == 0xE8) {
            if (p[i + 4] == 0 || p[i + 4] == 0xFF) {
                uint32_t v = (uint32_t)p[i + 1] | (uint32_t)p[i + 2] << 8 | (uint32_t)p[i + 3] << 16 | (uint32_t)p[i + 4] << 24;
                uint32_t off = base + (uint32_t)i + 5;
                if (mode == 0) {
                    uint32_t rel = v & 0xFFFFFF, ab = (rel + off) & 0xFFFFFF;
                    uint32_t h1 = (rel * 2654435761u) >> 16, h2 = (ab * 2654435761u) >> 16;
                    c++; r_rel += tab[h1]; tab[h1] = 1; r_abs += tab[65536 + h2]; tab[65536 + h2] = 1;
                } else {
                    uint32_t x = v & BCJ_M25;
                    for (;;) {
                        x = (mode == 1 ? x + off : x - off) & BCJ_M25;
                        uint32_t s = bcj_sext(x);
                        int bad = 0;
                        for (unsigned k = 0; k < 3; k++) {
                            unsigned b = (s >> (8 * (2 - k))) & 0xFF;
                            if ((pm >> k & 1) && (b == 0 || b == 0xFF)) bad = 1;
                        }
                        if (!bad) break;
                    }
                    uint32_t s = bcj_sext(x);
                    p[i + 1] = (uint8_t)s; p[i + 2] = (uint8_t)(s >> 8); p[i + 3] = (uint8_t)(s >> 16);
                    p[i + 4] = (uint8_t)(0 - ((s >> 24) & 1));
                }
                i += 5; pm = 0;
                continue;
            }
            pm = ((pm << 1) | 1) & 7;
        } else pm = (pm << 1) & 7;
        i++;
    }
    /* BCJ pays when targets repeat noticeably more often as absolute addresses than as displacements */
    if (stat) *stat = r_abs >= r_rel + 32 + c / 8;
    return 0;
}

/* ---- byte planes + delta ---- */
static void td_fwd(uint8_t *p, size_t n, unsigned s, uint8_t *tmp) {
    size_t r = n / s;
    if (r < 2) return;
    for (unsigned j = 0; j < s; j++) {
        const uint8_t *src = p + j;
        uint8_t *dst = tmp + j * r;
        uint8_t prev = 0;
        for (size_t k = 0; k < r; k++) { uint8_t t = src[k * s]; dst[k] = (uint8_t)(t - prev); prev = t; }
    }
    memcpy(p, tmp, r * s);
}

static void td_inv(uint8_t *p, size_t n, unsigned s, uint8_t *tmp) {
    size_t r = n / s;
    if (r < 2) return;
    for (unsigned j = 0; j < s; j++) {
        const uint8_t *src = p + j * r;
        uint8_t *dst = tmp + j;
        uint8_t acc = 0;
        for (size_t k = 0; k < r; k++) { acc = (uint8_t)(acc + src[k]); dst[k * s] = acc; }
    }
    memcpy(p, tmp, r * s);
}

/* ---- 16-bit samples: predict each little-endian word, zigzag the residual, split into byte planes ----
 * w == 0 predicts from the left neighbour; w > 0 uses the median edge detector (left, above, above-left)
 * with rows of w words (images). */
static inline unsigned rd16(const uint8_t *p, size_t i) { return (unsigned)p[2 * i] | (unsigned)p[2 * i + 1] << 8; }

static inline unsigned pl_pred(unsigned a, unsigned b, unsigned c, int k) {
    int v = ((4 + k) * (int)(a + b) - 2 * k * (int)c) >> 3;
    return (unsigned)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

/* k < 0: median edge detector, else the pl_pred family */
static inline unsigned s16_pred(const uint8_t *x, size_t i, unsigned w, unsigned ch, int k) {
    unsigned a = i >= ch ? rd16(x, i - ch) : 0;
    if (!w || i < w) return a;
    unsigned b = rd16(x, i - w);
    if (i % w == 0) return b; /* first word of a row: no left neighbour, predict from above (independent rows decode in parallel) */
    unsigned c = rd16(x, i - w - 1);
    if (k >= 0) return pl_pred(a, b, c, k);
    unsigned mx = a > b ? a : b, mn = a < b ? a : b;
    return c >= mx ? mn : c <= mn ? mx : a + b - c;
}

static void s16_fwd(uint8_t *p, size_t n, unsigned w, unsigned ch, int k, uint8_t *tmp) {
    size_t m = n / 2;
    if (m < 2) return;
    uint8_t *lo = tmp, *hi = tmp + m;
    for (size_t i = 0; i < m; i++) {
        uint16_t d = (uint16_t)(rd16(p, i) - s16_pred(p, i, w, ch, k));
        uint16_t z = (uint16_t)((uint16_t)(d << 1) ^ (uint16_t)((int16_t)d >> 15));
        lo[i] = (uint8_t)z; hi[i] = (uint8_t)(z >> 8);
    }
    memcpy(p, tmp, 2 * m);
}

static inline unsigned unzz(unsigned z) { return (z >> 1) ^ (0u - (z & 1)); }
/* dv[i] = unzz(lo[i] | hi[i] << 8) for n samples: the residual planes zigzag-decoded once, 16 samples per step with NEON, so the serial
 * predictor loops below spend their instructions on the prediction only. */
static void unzz_planes(uint16_t *dv, const uint8_t *lo, const uint8_t *hi, size_t n) {
    size_t i = 0;
#if defined(__ARM_NEON) && defined(__aarch64__)
    const uint16x8_t one = vdupq_n_u16(1), zero = vdupq_n_u16(0);
    for (; i + 16 <= n; i += 16) {
        uint8x16x2_t zz = vzipq_u8(vld1q_u8(lo + i), vld1q_u8(hi + i));
        uint16x8_t z0 = vreinterpretq_u16_u8(zz.val[0]), z1 = vreinterpretq_u16_u8(zz.val[1]);
        vst1q_u16(dv + i, veorq_u16(vshrq_n_u16(z0, 1), vsubq_u16(zero, vandq_u16(z0, one))));
        vst1q_u16(dv + i + 8, veorq_u16(vshrq_n_u16(z1, 1), vsubq_u16(zero, vandq_u16(z1, one))));
    }
#endif
    for (; i < n; i++) dv[i] = (uint16_t)unzz((unsigned)(lo[i] | hi[i] << 8));
}

/* median edge detector: clamp(a + b - c, min(a, b), max(a, b)), a short dependency chain through a */
static inline unsigned med_pred(unsigned a, unsigned b, unsigned c) {
    int ia = (int)a, ib = (int)b, mn = ia < ib ? ia : ib, mx = ia > ib ? ia : ib, g = ia + ib - (int)c;
    g = g < mn ? mn : g;
    g = g > mx ? mx : g;
    return (unsigned)g;
}

/* Samples [i, end) of an image with rows of w words, i >= w, one after the other. dv: the zigzag-decoded residuals. */
static void s16_rows_seq(uint16_t *o, const uint16_t *dv, size_t w, size_t i, size_t end) {
    size_t col = i % w;
    unsigned a = col ? o[i - 1] : 0;
    for (; i < end; i++) {
        unsigned d = dv[i], b = o[i - w];
        a = (uint16_t)((col ? med_pred(a, b, o[i - w - 1]) : b) + d);
        o[i] = (uint16_t)a;
        if (++col == w) col = 0;
    }
}

/* Four rows R..R+3 at once: the median predictor makes each row a serial chain through its left neighbour, but a row only needs
 * the row above up to the column it is on, so lane t works on column s - 2t at step s and the four chains overlap. cb[t] keeps the
 * above-left sample of the lane's next column (the above sample of this one). */
static void s16_rows4(uint16_t *o, const uint16_t *dv, size_t w, size_t R) {
    unsigned a[4] = { 0, 0, 0, 0 }, cb[4] = { 0, 0, 0, 0 };
#define LANE(T, COL) do { \
        size_t i_ = (R + (T)) * w + (size_t)(COL); \
        unsigned b_ = o[i_ - w]; \
        a[T] = (uint16_t)(med_pred(a[T], b_, cb[T]) + dv[i_]); \
        cb[T] = b_; o[i_] = (uint16_t)a[T]; \
    } while (0)
#define LANE0(T) do { \
        size_t i_ = (R + (T)) * w; \
        unsigned b_ = o[i_ - w]; \
        a[T] = (uint16_t)(b_ + dv[i_]); \
        cb[T] = b_; o[i_] = (uint16_t)a[T]; \
    } while (0)
    long W = (long)w, s = 0;
    for (; s < 7 && s < W + 6; s++)
        for (int t = 0; t < 4; t++) {
            long col = s - 2 * t;
            if (col < 0 || col >= W) continue;
            if (col == 0) { if (t == 0) LANE0(0); else if (t == 1) LANE0(1); else if (t == 2) LANE0(2); else LANE0(3); }
            else if (t == 0) LANE(0, col); else if (t == 1) LANE(1, col); else if (t == 2) LANE(2, col); else LANE(3, col);
        }
    for (; s < W; s++) { LANE(0, s); LANE(1, s - 2); LANE(2, s - 4); LANE(3, s - 6); }
    for (; s < W + 6; s++)
        for (int t = 0; t < 4; t++) {
            long col = s - 2 * t;
            if (col < 0 || col >= W) continue;
            if (t == 0) LANE(0, col); else if (t == 1) LANE(1, col); else if (t == 2) LANE(2, col); else LANE(3, col);
        }
#undef LANE
#undef LANE0
}

/* Row r >= 1 of a plane-family image, columns 1..end-1 (dependency chain through the left neighbour a). */
static inline __attribute__((always_inline)) void pl_run(uint16_t *o, const uint16_t *dv, size_t i, size_t m, size_t w, int k) {
    unsigned a = o[i - 1];
    for (; i < m; i++) {
        unsigned d = dv[i];
        /* ((4 + k)(a + b) - 2kc) >> 3 == a + (((k - 4) a + (4 + k) b - 2kc) >> 3): the part that does not depend on a is off the chain */
        int t = (4 + k) * (int)o[i - w] - 2 * k * (int)o[i - w - 1];
        int v = k == 0 ? (int)(a + o[i - w]) >> 1 : (int)a + (((k - 4) * (int)a + t) >> 3);
        v = v < 0 ? 0 : v > 65535 ? 65535 : v;
        a = (uint16_t)((unsigned)v + d);
        o[i] = (uint16_t)a;
    }
}

/* Four rows R..R+3 of a plane-family image at once, lane t one column behind lane t - 1 (a row only needs the row above up to its own
 * column), so the four dependency chains through the left neighbour overlap. cb[t]: the above sample of the lane's previous column,
 * which is the above-left sample of its next one. k is a constant at every call site. */
static inline __attribute__((always_inline)) void pl_rows4(uint16_t *o, const uint16_t *dv, size_t w, size_t R, int k) {
    unsigned a[4] = { 0, 0, 0, 0 }, cb[4] = { 0, 0, 0, 0 };
#define PLANE(T, COL) do { \
        size_t i_ = (R + (T)) * w + (size_t)(COL); \
        unsigned b_ = o[i_ - w]; \
        int t_ = (4 + k) * (int)b_ - 2 * k * (int)cb[T]; \
        int v_ = k == 0 ? (int)(a[T] + b_) >> 1 : (int)a[T] + (((k - 4) * (int)a[T] + t_) >> 3); \
        v_ = v_ < 0 ? 0 : v_ > 65535 ? 65535 : v_; \
        a[T] = (uint16_t)((unsigned)v_ + dv[i_]); \
        cb[T] = b_; o[i_] = (uint16_t)a[T]; \
    } while (0)
#define PLANE0(T) do { \
        size_t i_ = (R + (T)) * w; \
        unsigned b_ = o[i_ - w]; \
        a[T] = (uint16_t)(b_ + dv[i_]); \
        cb[T] = b_; o[i_] = (uint16_t)a[T]; \
    } while (0)
    long W = (long)w, s = 0;
    for (; s < 4 && s < W + 3; s++)
        for (int t = 0; t < 4; t++) {
            long col = s - t;
            if (col < 0 || col >= W) continue;
            if (col == 0) { if (t == 0) PLANE0(0); else if (t == 1) PLANE0(1); else if (t == 2) PLANE0(2); else PLANE0(3); }
            else if (t == 0) PLANE(0, col); else if (t == 1) PLANE(1, col); else if (t == 2) PLANE(2, col); else PLANE(3, col);
        }
    for (; s < W; s++) { PLANE(0, s); PLANE(1, s - 1); PLANE(2, s - 2); PLANE(3, s - 3); }
    for (; s < W + 3; s++)
        for (int t = 0; t < 4; t++) {
            long col = s - t;
            if (col < 0 || col >= W) continue;
            if (t == 0) PLANE(0, col); else if (t == 1) PLANE(1, col); else if (t == 2) PLANE(2, col); else PLANE(3, col);
        }
#undef PLANE
#undef PLANE0
}

static void s16_inv(uint8_t *p, size_t n, unsigned w, unsigned ch, int k, uint8_t *tmp) {
    size_t m = n / 2;
    if (m < 2) return;
    const uint8_t *lo = p, *hi = p + m;
    uint16_t *o = (uint16_t *)tmp, *dv = (uint16_t *)(tmp + FLT_BLK); /* tmp holds 2 * FLT_BLK bytes */
    if (w && ch == 1) unzz_planes(dv, lo, hi, m);
    if (!w && ch == 1) {
        unsigned a = 0;
        for (size_t i = 0; i < m; i++) { a = (uint16_t)(a + unzz((unsigned)(lo[i] | hi[i] << 8))); o[i] = (uint16_t)a; }
    } else if (!w && ch == 2) {
        unsigned a0 = 0, a1 = 0;
        size_t i = 0;
        for (; i + 1 < m; i += 2) {
            a0 = (uint16_t)(a0 + unzz((unsigned)(lo[i] | hi[i] << 8))); o[i] = (uint16_t)a0;
            a1 = (uint16_t)(a1 + unzz((unsigned)(lo[i + 1] | hi[i + 1] << 8))); o[i + 1] = (uint16_t)a1;
        }
        if (i < m) { a0 = (uint16_t)(a0 + unzz((unsigned)(lo[i] | hi[i] << 8))); o[i] = (uint16_t)a0; }
    } else if (w && ch == 1 && k < 0) {
        size_t first = w < m ? w : m, i = 0;
        unsigned a = 0;
        for (; i < first; i++) { a = (uint16_t)(a + dv[i]); o[i] = (uint16_t)a; }
        size_t R = 1, rows = m / w;
        for (; R + 4 <= rows; R += 4) s16_rows4(o, dv, w, R);
        if (R * w < m) s16_rows_seq(o, dv, w, R * w, m);
    } else if (w && ch == 1) {
        size_t first = w < m ? w : m, i = 0;
        unsigned a = 0;
        for (; i < first; i++) { a = (uint16_t)(a + dv[i]); o[i] = (uint16_t)a; }
        size_t R = 1, rows = m / w;
        for (; R + 4 <= rows; R += 4) {
            switch (k) {
            case 0: pl_rows4(o, dv, w, R, 0); break;
            case 1: pl_rows4(o, dv, w, R, 1); break;
            case 2: pl_rows4(o, dv, w, R, 2); break;
            case 3: pl_rows4(o, dv, w, R, 3); break;
            default: pl_rows4(o, dv, w, R, 4); break;
            }
        }
        for (i = R * w; i < m; i += w) {
            size_t end = i + w < m ? i + w : m;
            o[i] = (uint16_t)(o[i - w] + dv[i]);
            switch (k) { /* one copy of the loop per k, so the weights are constants */
            case 0: pl_run(o, dv, i + 1, end, w, 0); break;
            case 1: pl_run(o, dv, i + 1, end, w, 1); break;
            case 2: pl_run(o, dv, i + 1, end, w, 2); break;
            case 3: pl_run(o, dv, i + 1, end, w, 3); break;
            default: pl_run(o, dv, i + 1, end, w, 4); break;
            }
        }
    } else {
        for (size_t i = 0; i < m; i++) {
            unsigned z = (unsigned)(lo[i] | hi[i] << 8);
            unsigned x = (uint16_t)(s16_pred(tmp, i, w, ch, k) + unzz(z));
            tmp[2 * i] = (uint8_t)x; tmp[2 * i + 1] = (uint8_t)(x >> 8);
        }
    }
    memcpy(p, tmp, 2 * m);
}

/* Row-width detection works on a sample of up to FLT_SAMPLE_W words from the middle of the block (wbuf). */
#define FLT_WMAX 8192 /* widest row (in words) the search considers; also bounded by a quarter of the sample, and by the u16 side field */
#define FLT_SAMPLE_W 32768
#define FLT_COARSE 8192 /* words per lag in the coarse pass */
#define FLT_NCAND 8
static size_t width_sample(const uint8_t *p, size_t n, uint16_t *wbuf /* FLT_SAMPLE_W */) {
    size_t m = n / 2, cnt = m < FLT_SAMPLE_W ? m : FLT_SAMPLE_W;
    for (size_t i = 0; i < cnt; i++) wbuf[i] = (uint16_t)rd16(p, (m - cnt) / 2 + i);
    return cnt;
}

/* sum of |x[i] - x[i - w]| for i in [lo, hi), lo >= w; fits 32 bits for up to 65535 words */
static inline uint32_t lag_sad(const uint16_t *x, size_t lo, size_t hi, size_t w) {
    uint32_t s = 0;
    for (size_t i = lo; i < hi; i++) { int d = (int)x[i] - (int)x[i - w]; s += (uint32_t)(d < 0 ? -d : d); }
    return s;
}

static inline double lag_mean(const uint16_t *x, size_t cnt, size_t w) { return (double)lag_sad(x, w, cnt, w) / (double)(cnt - w); }

/* row width (in words) that makes vertical neighbours closest, or 0 when none is convincing.
 * Two passes keep a wide search cheap: every candidate width is scored on the same short stretch of the sample,
 * then the best few are scored on the whole sample and the closest one wins (the smaller width on a tie). */
static unsigned find_width(const uint8_t *p, size_t n, uint16_t *wbuf /* FLT_SAMPLE_W */) {
    size_t cnt = width_sample(p, n, wbuf);
    if (cnt < 4 * 64) return 0;
    double m1 = lag_mean(wbuf, cnt, 1), bm = 1e30;
    unsigned wmax = (unsigned)(cnt / 4 < FLT_WMAX ? cnt / 4 : FLT_WMAX), bw = 0;
    size_t clo = wmax, chi = cnt < wmax + FLT_COARSE ? cnt : wmax + FLT_COARSE;
    uint32_t cs[FLT_NCAND]; unsigned cw[FLT_NCAND], nc = 0;
    for (unsigned w = 8; w <= wmax; w++) {
        uint32_t s = lag_sad(wbuf, clo, chi, w);
        if (nc == FLT_NCAND && s >= cs[nc - 1]) continue;
        unsigned k = nc < FLT_NCAND ? nc++ : nc - 1;
        while (k > 0 && cs[k - 1] > s) { cs[k] = cs[k - 1]; cw[k] = cw[k - 1]; k--; }
        cs[k] = s; cw[k] = w;
    }
    for (unsigned k = 0; k < nc; k++) {
        double mw = lag_mean(wbuf, cnt, cw[k]);
        if (mw < bm || (mw == bm && cw[k] < bw)) { bm = mw; bw = cw[k]; }
    }
    return bm < 1.5 * m1 ? bw : 0;
}

/* does the row width w still look right for this block? (the criterion find_width applies to its winner) */
static int width_still_pays(const uint8_t *p, size_t n, unsigned w, uint16_t *wbuf) {
    size_t cnt = width_sample(p, n, wbuf);
    if (cnt < 4 * 64 || w >= cnt) return 1;
    return lag_mean(wbuf, cnt, w) <= 1.5 * lag_mean(wbuf, cnt, 1);
}

/* order-0 entropy (bits) of the two byte planes of the zigzagged residuals of 2D predictor k over a block: ranks the predictors cheaply */
static double pl_proxy(const uint8_t *p, size_t n, unsigned w, int k, uint32_t *cnt /* 512 */) {
    size_t m = n / 2;
    memset(cnt, 0, 512 * sizeof *cnt);
    for (size_t i = 0; i < m; i++) {
        uint16_t d = (uint16_t)(rd16(p, i) - s16_pred(p, i, w, 1, k));
        uint16_t z = (uint16_t)((uint16_t)(d << 1) ^ (uint16_t)((int16_t)d >> 15));
        cnt[z & 255]++; cnt[256 + (z >> 8)]++;
    }
    double bits = 0, lm = log2((double)m);
    for (int q = 0; q < 512; q++) if (cnt[q]) bits -= cnt[q] * (log2((double)cnt[q]) - lm);
    return bits;
}

/* ---- statistics ---- */
/* order-1 conditional entropy of the raw bytes, bits per byte */
static double h1_raw(const uint8_t *p, size_t n, uint16_t *cnt /* 65536 */) {
    uint32_t tot[256];
    memset(cnt, 0, 65536 * sizeof *cnt); memset(tot, 0, sizeof tot);
    for (size_t i = 1; i < n; i++) { cnt[p[i - 1] << 8 | p[i]]++; tot[p[i - 1]]++; }
    double bits = 0;
    for (int a = 0; a < 256; a++) {
        if (!tot[a]) continue;
        double lt = log2((double)tot[a]);
        for (int b = 0; b < 256; b++) { unsigned c = cnt[a << 8 | b]; if (c) bits -= c * (log2((double)c) - lt); }
    }
    return bits / (double)(n - 1);
}

/* per-lane order-0 entropy of the lane delta at stride s */
static double h0_lane(const uint8_t *p, size_t n, unsigned s, uint16_t *cnt /* 8 * 256 */) {
    uint32_t tot[8] = { 0 };
    memset(cnt, 0, 8 * 256 * sizeof *cnt);
    unsigned ln = 0;
    for (size_t i = s; i < n; i++) {
        cnt[ln * 256 + (uint8_t)(p[i] - p[i - s])]++; tot[ln]++;
        if (++ln == s) ln = 0;
    }
    double bits = 0;
    for (unsigned j = 0; j < s; j++) {
        if (!tot[j]) continue;
        double lt = log2((double)tot[j]);
        for (int b = 0; b < 256; b++) { unsigned c = cnt[j * 256 + b]; if (c) bits -= c * (log2((double)c) - lt); }
    }
    return bits / (double)(n - s);
}

/* size of a quick pass of fast's own coder over a sample: the final test that a transform really pays */
static size_t trial_size(const uint8_t *s, size_t n) {
    hf_params p = hf_params_default();
    p.passes = F_TRIAL_PASSES;
    p.chain_depth = 8; p.nice_len = 32; p.hash_bits = 16; p.window_log = 18;
    uint8_t *o; size_t on;
    if (hf_compress(s, n, &p, &o, &on) < 0) return (size_t)-1;
    free(o);
    return on;
}

/* one block's filter: mode plus an argument (row width for FM_S16_2D) */
static void apply_fwd(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp) {
    if (mode == FM_BCJ) bcj_scan(p, L, base, 1, NULL, NULL);
    else if (mode == FM_S16) s16_fwd(p, L, 0, 1, -1, tmp);
    else if (mode == FM_S16_ST) s16_fwd(p, L, 0, 2, -1, tmp);
    else if (mode == FM_S16_2D) s16_fwd(p, L, arg, 1, -1, tmp);
    else if (mode >= FM_S16_PL && mode < FM_S16_PL + FLT_NPL) s16_fwd(p, L, arg, 1, (int)(mode - FM_S16_PL), tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_fwd(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

static void apply_inv(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp) {
    if (mode == FM_BCJ) bcj_scan(p, L, base, 2, NULL, NULL);
    else if (mode == FM_S16) s16_inv(p, L, 0, 1, -1, tmp);
    else if (mode == FM_S16_ST) s16_inv(p, L, 0, 2, -1, tmp);
    else if (mode == FM_S16_2D) s16_inv(p, L, arg, 1, -1, tmp);
    else if (mode >= FM_S16_PL && mode < FM_S16_PL + FLT_NPL) s16_inv(p, L, arg, 1, (int)(mode - FM_S16_PL), tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_inv(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

/* quick LZ size of the block after a candidate filter */
static size_t trial_with(const uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *smp, uint8_t *tmp) {
    memcpy(smp, p, L);
    apply_fwd(smp, L, mode, arg, base, tmp);
    return trial_size(smp, L);
}

int filter_encode(uint8_t *buf, size_t n, uint8_t **side, size_t *side_n) {
    *side = NULL; *side_n = 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    if (!nb) return 0;
    uint8_t *modes = (uint8_t *)calloc(nb, 1);
    uint16_t *args = (uint16_t *)calloc(nb, sizeof *args);
    uint8_t *tmp = (uint8_t *)malloc(FLT_BLK);
    uint16_t *cnt = (uint16_t *)malloc(65536 * sizeof *cnt);
    uint32_t cnt32[512];
    uint8_t *tab = (uint8_t *)malloc(2 * 65536);
    uint8_t *smp = (uint8_t *)calloc(FLT_BLK + HF_SLACK, 1);
    uint16_t *wbuf = (uint16_t *)malloc(FLT_SAMPLE_W * sizeof *wbuf);
    int rc = -1, any = 0;
    if (!modes || !args || !tmp || !cnt || !tab || !smp || !wbuf) goto done;
    int hk = -1, hage = 0, hmax = 16;           /* stride that last won/lost a trial, and how many blocks reused it */
    unsigned hmode = FM_NONE, harg = 0;
    int bage = -1, bok = 0;          /* blocks since the last BCJ trial (-1: none in progress) and its verdict */
    size_t budget = n / 3 + ((size_t)1 << 20); /* bytes the trials may compress: bounds the encoder slowdown */
    for (size_t b = 0; b < nb; b++) {
        uint8_t *p = buf + b * FLT_BLK;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        uint32_t base = (uint32_t)(b * FLT_BLK);
        if (L < 4096) continue;
        unsigned pay = 0;
        bcj_scan(p, L, base, 0, tab, &pay);
        if (pay) {
            /* the repeat statistic nominates x86 code; a trial confirms it at the start of a run of blocks */
            if (bage >= 16 || bage < 0) {
                bage = 0; bok = 0;
                if (budget >= 2 * L) {
                    budget -= 2 * L;
                    size_t raw = trial_with(p, L, FM_NONE, 0, base, smp, tmp);
                    size_t bj = trial_with(p, L, FM_BCJ, 0, base, smp, tmp);
                    bok = raw != (size_t)-1 && bj != (size_t)-1 && (double)bj < 0.99 * (double)raw;
                } else bage = -1;
            } else bage++;
            if (bok) {
                bcj_scan(p, L, base, 1, NULL, NULL);
                modes[b] = FM_BCJ; any = 1;
                hk = -1;
                continue;
            }
        } else bage = -1;

        size_t S = L < FLT_SAMPLE ? L : FLT_SAMPLE;
        const uint8_t *sp = p + (L - S) / 2;
        double h1 = h1_raw(sp, S, cnt), best = 1e9; int bk = -1;
        for (int k = 0; k < FLT_NSTRIDE; k++) {
            double h = h0_lane(sp, S, FLT_STRIDE[k], cnt);
            if (h < best) { best = h; bk = k; }
        }
        if (bk < 0 || best >= 0.93 * h1) { hk = -1; continue; }
        /* the statistics only nominate a stride; a quick LZ pass over the whole block decides.
         * The verdict carries over to the following blocks that nominate the same stride. */
        /* a reused image width is checked against this block's sample: when it stops fitting (a second image of another
         * width), the verdict is dropped and the block is searched afresh */
        if (!(hk == bk && hage < hmax && !(has_arg(hmode) && !width_still_pays(p, L, harg, wbuf)))) {
            unsigned cm[5], ca[5], nc = 0;
            if (FLT_STRIDE[bk] == 2 || FLT_STRIDE[bk] == 4) {
                /* 16-bit samples: mono, interleaved stereo, and (mono) images with a detected row width */
                cm[nc] = FM_S16; ca[nc++] = 0;
                cm[nc] = FM_S16_ST; ca[nc++] = 0;
                unsigned w = FLT_STRIDE[bk] == 2 ? find_width(p, L, wbuf) : 0;
                hmax = FLT_STRIDE[bk] == 2 && !w ? 2 : 16; /* no row width in this block: look again soon, an image may start a block later */
                if (w) {
                    cm[nc] = FM_S16_2D; ca[nc++] = w;
                    int bk2 = 0; double bb = 1e300;
                    for (int k = 0; k < FLT_NPL; k++) { double e = pl_proxy(p, L, w, k, cnt32); if (e < bb) { bb = e; bk2 = k; } }
                    cm[nc] = FM_S16_PL + (unsigned)bk2; ca[nc++] = w;
                }
                if (FLT_STRIDE[bk] == 4) { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
            } else { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
            hmode = FM_NONE; harg = 0; hk = bk; hage = 0;
            if (budget < (size_t)(nc + 1) * L) { hk = -1; continue; }
            budget -= (size_t)(nc + 1) * L;
            size_t raw = trial_with(p, L, FM_NONE, 0, base, smp, tmp), bsz = raw;
            for (unsigned c = 0; c < nc; c++) {
                size_t sz = trial_with(p, L, cm[c], ca[c], base, smp, tmp);
                if (sz != (size_t)-1 && raw != (size_t)-1 && (double)sz < 0.97 * (double)raw && sz < bsz) {
                    bsz = sz; hmode = cm[c]; harg = ca[c];
                }
            }
        } else hage++;
        if (hmode != FM_NONE) {
            apply_fwd(p, L, hmode, harg, base, tmp);
            modes[b] = (uint8_t)hmode; args[b] = (uint16_t)harg; any = 1;
        }
    }
    if (any) {
        size_t sn = nb;
        for (size_t b = 0; b < nb; b++) if (has_arg(modes[b])) sn += 2;
        uint8_t *s = (uint8_t *)malloc(sn);
        if (!s) goto done;
        size_t o = 0;
        for (size_t b = 0; b < nb; b++) {
            s[o++] = modes[b];
            if (has_arg(modes[b])) { s[o++] = (uint8_t)args[b]; s[o++] = (uint8_t)(args[b] >> 8); }
        }
        *side = s; *side_n = sn;
    }
    rc = 0;
done:
    free(modes); free(args); free(tmp); free(cnt); free(tab); free(smp); free(wbuf);
    return rc;
}

int filter_decode(uint8_t *buf, size_t n, const uint8_t *side, size_t side_n) {
    if (side_n == 0) return 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    uint8_t *tmp = (uint8_t *)malloc(2 * FLT_BLK); /* the second half: zigzag-decoded residuals (s16_inv) */
    if (!tmp) return -1;
    size_t o = 0;
    int rc = -1;
    for (size_t b = 0; b < nb; b++) {
        if (o >= side_n) goto done;
        unsigned mode = side[o++], arg = 0;
        if (has_arg(mode)) {
            if (side_n - o < 2) goto done;
            arg = (unsigned)side[o] | (unsigned)side[o + 1] << 8; o += 2;
        } else if (mode != FM_NONE && mode != FM_BCJ && mode != FM_S16 && mode != FM_S16_ST && !(mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE)) goto done;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        apply_inv(buf + b * FLT_BLK, L, mode, arg, (uint32_t)(b * FLT_BLK), tmp);
    }
    rc = o == side_n ? 0 : -1;
done:
    free(tmp);
    return rc;
}
