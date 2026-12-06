/* filter.c: per-block reversible pre-filters, chosen by cheap statistics.
 *  - x86 BCJ: rel32 targets of CALL/JMP (E8/E9) become absolute addresses.
 *  - TD: byte-plane split at stride s, then a delta inside each plane.
 *  - S16: 16-bit samples predicted from the left (or by the median edge detector for images),
 *    residual zigzagged and split into byte planes.
 *  - REC: fixed-length records (a table of structs, a star catalogue, ...): the span is transposed into one column per
 *    record byte, and every column is stored either raw or as the difference from the previous record's byte.
 * All filters keep the length, so LZ positions stay the same. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>
#include "filter.h"
#include "hz.h"

#define FLT_BLK ((size_t)1 << 18)
#define FLT_SAMPLE ((size_t)1 << 15)
#define FLT_TRIAL FLT_BLK
enum { FM_NONE = 0, FM_BCJ = 1, FM_TD = 2, FM_S16 = 8, FM_S16_2D = 9, FM_S16_ST = 10, FM_REC = 11, FM_REC_SAME = 12, FM_ND = 13 }; /* FM_TD + k: stride FLT_STRIDE[k]; FM_S16_2D carries a u16 row width;
 * FM_REC carries a u16 record length and one delta flag bit per column; FM_REC_SAME repeats the previous FM_REC description;
 * FM_ND + k (k < 4): numeric delta of 32-bit (k < 2) or 64-bit words, integers (k even) or floats mapped to ordered integers (k odd) */
#define FLT_NND 4
#include <stdio.h>
static double rec_tune(int i) { static double v[5] = { 0.95, 0.10, 1.25, 7.5, 0.9 }; static int init; if (!init) { init = 1; const char *e = getenv("HZ_REC"); if (e) sscanf(e, "%lf,%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3], &v[4]); } return v[i]; }
#define REC_DELTA_FRAC rec_tune(0)
#define REC_MIN_RATE rec_tune(1)
#define REC_PEAK rec_tune(2)
#define REC_TAIL rec_tune(3)
#define REC_ABOVE 1.6
#define ND_FRAC rec_tune(4)
#define REC_NEST 16384 /* records the flag choice looks at */
#define FLT_RMIN 9     /* shortest record length considered: shorter ones are the strides of the TD and S16 filters */
#define FLT_RMAX 1024  /* longest record length considered */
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

static inline unsigned s16_pred(const uint8_t *x, size_t i, unsigned w, unsigned ch) {
    unsigned a = i >= ch ? rd16(x, i - ch) : 0;
    if (!w) return a;
    unsigned b = i >= w ? rd16(x, i - w) : a;
    unsigned c = i > w ? rd16(x, i - w - 1) : b;
    unsigned mx = a > b ? a : b, mn = a < b ? a : b;
    return c >= mx ? mn : c <= mn ? mx : a + b - c;
}

static void s16_fwd(uint8_t *p, size_t n, unsigned w, unsigned ch, uint8_t *tmp) {
    size_t m = n / 2;
    if (m < 2) return;
    uint8_t *lo = tmp, *hi = tmp + m;
    for (size_t i = 0; i < m; i++) {
        uint16_t d = (uint16_t)(rd16(p, i) - s16_pred(p, i, w, ch));
        uint16_t z = (uint16_t)((uint16_t)(d << 1) ^ (uint16_t)((int16_t)d >> 15));
        lo[i] = (uint8_t)z; hi[i] = (uint8_t)(z >> 8);
    }
    memcpy(p, tmp, 2 * m);
}

static void s16_inv(uint8_t *p, size_t n, unsigned w, unsigned ch, uint8_t *tmp) {
    size_t m = n / 2;
    if (m < 2) return;
    const uint8_t *lo = p, *hi = p + m;
    for (size_t i = 0; i < m; i++) {
        uint16_t z = (uint16_t)(lo[i] | hi[i] << 8);
        uint16_t d = (uint16_t)((z >> 1) ^ (uint16_t)(0 - (z & 1)));
        uint16_t x = (uint16_t)(s16_pred(tmp, i, w, ch) + d);
        tmp[2 * i] = (uint8_t)x; tmp[2 * i + 1] = (uint8_t)(x >> 8);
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

/* ---- fixed-length records ----
 * Records of L bytes start at multiples of L in file coordinates, so column c of byte i is (base + i) % L for every block
 * of one file. A column with its flag set holds the difference from the same byte of the previous record; the others stay
 * as they are, so the fields of a record stay next to each other (the coder uses the previous byte as context). The first
 * record of a block is left alone: blocks stand alone. */
static void rec_order(unsigned L, const uint8_t *fl, uint16_t *perm) {
    unsigned fb = (L + 7) / 8, t = 0;
    for (unsigned c = 0; c < L; c++) if (!(fl[fb + (c >> 3)] >> (c & 7) & 1)) perm[t++] = (uint16_t)c;
    for (unsigned c = 0; c < L; c++) if (fl[fb + (c >> 3)] >> (c & 7) & 1) perm[t++] = (uint16_t)c;
    const char *e = getenv("HZ_REV");
    if (e) { unsigned w = (unsigned)atoi(e); for (unsigned g = 0; w > 1 && g + w <= L; g += w) for (unsigned i = 0; i < w / 2; i++) { uint16_t x = perm[g + i]; perm[g + i] = perm[g + w - 1 - i]; perm[g + w - 1 - i] = x; } }
}

static void rec_fwd(uint8_t *p, size_t n, size_t base, unsigned L, const uint8_t *fl, uint8_t *tmp) {
    if (n <= L) return;
    uint8_t mask[FLT_RMAX];
    for (unsigned c = 0; c < L; c++) mask[c] = (uint8_t)(0 - (fl[c >> 3] >> (c & 7) & 1));
    size_t i = n - 1;
    unsigned c = (unsigned)((base + i) % L);
    for (;; i--) {
        p[i] = (uint8_t)(p[i] - (p[i - L] & mask[c]));
        if (i == L) break;
        c = c ? c - 1 : L - 1;
    }
    uint16_t perm[FLT_RMAX];
    rec_order(L, fl, perm);
    size_t ph = (L - base % L) % L, r = (n - ph) / L;
    for (size_t k = 0; k < r; k++) {
        const uint8_t *src = p + ph + k * L;
        uint8_t *dst = tmp + k * L;
        for (unsigned t = 0; t < L; t++) dst[t] = src[perm[t]];
    }
    memcpy(p + ph, tmp, r * L);
}

static void rec_inv(uint8_t *p, size_t n, size_t base, unsigned L, const uint8_t *fl, uint8_t *tmp) {
    if (n <= L) return;
    uint16_t perm[FLT_RMAX];
    rec_order(L, fl, perm);
    size_t ph = (L - base % L) % L, r = (n - ph) / L;
    for (size_t k = 0; k < r; k++) {
        const uint8_t *src = p + ph + k * L;
        uint8_t *dst = tmp + k * L;
        for (unsigned t = 0; t < L; t++) dst[perm[t]] = src[t];
    }
    memcpy(p + ph, tmp, r * L);
    uint8_t mask[FLT_RMAX];
    for (unsigned c = 0; c < L; c++) mask[c] = (uint8_t)(0 - (fl[c >> 3] >> (c & 7) & 1));
    unsigned c = (unsigned)((base + L) % L);
    for (size_t i = L; i < n; i++) {
        p[i] = (uint8_t)(p[i] + (p[i - L] & mask[c]));
        if (++c == L) c = 0;
    }
}

/* adaptive cost table: log2 of count + 1/16 (symbol) and of count + 16 (context total) */
static double rec_lg1[REC_NEST + 1], rec_lg2[REC_NEST + 1];
static int rec_lg_init;

/* Choose the flags: columns left to right, a column takes the delta when its estimated adaptive code length, with the
 * (already decided) previous column's byte as context, is clearly below the raw column's. */
static void rec_choose(const uint8_t *p, size_t n, size_t base, unsigned L, uint8_t *fl) {
    unsigned fb = (L + 7) / 8;
    memset(fl, 0, 2 * fb);
    if (n < 4 * (size_t)L) return;
    if (!rec_lg_init) {
        for (int i = 0; i <= REC_NEST; i++) { rec_lg1[i] = log2(i + 0.0625); rec_lg2[i] = log2(i + 16.0); }
        rec_lg_init = 1;
    }
    size_t off = ((L - base % L) % L) + L; /* column 0 of the second record: its bytes have a predecessor in the block */
    size_t r = (n - off) / L;
    if (r > REC_NEST) r = REC_NEST;
    static uint16_t cnt[2][64 * 256];
    static uint16_t tot[2][64];
    static uint16_t cnt0[2][256];
    uint8_t pc[REC_NEST + 1]; /* previous column's transformed byte, per record */
    for (size_t k = 0; k < r; k++) pc[k] = p[off + k * L - 1];
    for (unsigned j = 0; j < L; j++) {
        double bits[2], bits0[2];
        for (int v = 0; v < 2; v++) {
            memset(cnt[v], 0, sizeof cnt[v]); memset(tot[v], 0, sizeof tot[v]); memset(cnt0[v], 0, sizeof cnt0[v]);
            double b = 0, b0 = 0;
            for (size_t k = 0; k < r; k++) {
                size_t q = off + k * L + j;
                unsigned x = v ? (uint8_t)(p[q] - p[q - L]) : p[q], cx = pc[k] >> 2;
                b += rec_lg2[tot[v][cx]] - rec_lg1[cnt[v][cx * 256 + x]];
                cnt[v][cx * 256 + x]++; tot[v][cx]++;
                b0 += rec_lg2[k] - rec_lg1[cnt0[v][x]]; cnt0[v][x]++;
            }
            bits[v] = b; bits0[v] = b0;
        }
        int d = bits[1] < REC_DELTA_FRAC * bits[0];
        if (getenv("HZ_DBG2")) fprintf(stderr, "col %u ctx %.2f %.2f o0 %.2f %.2f\n", j, bits[0] / r, bits[1] / r, bits0[0] / r, bits0[1] / r);
        if (d) fl[j >> 3] |= (uint8_t)(1u << (j & 7));
        double lo = bits[0];
        if (bits[1] < lo) lo = bits[1];
        if (bits0[0] < lo) lo = bits0[0];
        if (bits0[1] < lo) lo = bits0[1];
        if (REC_TAIL > 0 && lo >= REC_TAIL * (double)r) fl[fb + (j >> 3)] |= (uint8_t)(1u << (j & 7));
        for (size_t k = 0; k < r; k++) { size_t q = off + k * L + j; pc[k] = d ? (uint8_t)(p[q] - p[q - L]) : p[q]; }
    }
}

/* Record length from how often a byte equals the one L positions on, over a sample from the middle of the block.
 * A record length shows as a peak in that count (higher than at L-1 and L+1); the smallest L within 15% of the best peak
 * wins, since multiples of the length peak just as high. Returns 0 when there is no convincing peak; *score gets the peak's repeat rate. */
#define FLT_RSAMPLE 32768
static unsigned find_rec(const uint8_t *p, size_t n, double *score) {
    if (n < FLT_RSAMPLE) return 0;
    const uint8_t *s = p + (n - FLT_RSAMPLE) / 2;
    double sc[FLT_RMAX + 2], bestv = 0;
    for (unsigned l = 1; l <= FLT_RMAX + 1; l++) {
        uint32_t c = 0;
        for (size_t i = 0; i + l < FLT_RSAMPLE; i++) c += s[i] == s[i + l];
        sc[l] = (double)c / (double)(FLT_RSAMPLE - l);
    }
    for (unsigned l = FLT_RMIN; l <= FLT_RMAX; l++) {
        double nb = sc[l - 1] > sc[l + 1] ? sc[l - 1] : sc[l + 1];
        if (sc[l] >= REC_MIN_RATE && sc[l] >= REC_PEAK * nb && sc[l] > bestv) bestv = sc[l];
    }
    if (bestv == 0) return 0;
    double srt[FLT_RMAX];
    memcpy(srt, sc + 1, sizeof srt);
    for (unsigned i = 1; i < FLT_RMAX; i++) { double v = srt[i]; unsigned j = i; while (j && srt[j - 1] > v) { srt[j] = srt[j - 1]; j--; } srt[j] = v; }
    if (bestv < REC_ABOVE * srt[FLT_RMAX / 2]) return 0;
    for (unsigned l = FLT_RMIN; l <= FLT_RMAX; l++) {
        double nb = sc[l - 1] > sc[l + 1] ? sc[l - 1] : sc[l + 1];
        if (sc[l] >= REC_MIN_RATE && sc[l] >= REC_PEAK * nb && sc[l] >= 0.85 * bestv) { *score = sc[l]; return l; }
    }
    return 0;
}

/* ---- numeric delta of words ----
 * Little-endian words of w bytes (4 or 8): each word minus the previous one, zigzagged, split into w byte planes. Float words
 * are first mapped to integers that sort like the floats, so a smooth series gives small differences across zero too. */
static inline uint64_t nd_map(uint64_t v, unsigned w) { uint64_t sb = 1ull << (8 * w - 1); return (v & sb) ? (~v & (w == 4 ? 0xFFFFFFFFull : ~0ull)) : (v | sb); }
static inline uint64_t nd_unmap(uint64_t u, unsigned w) { uint64_t sb = 1ull << (8 * w - 1); return (u & sb) ? (u ^ sb) : (~u & (w == 4 ? 0xFFFFFFFFull : ~0ull)); }

static void nd_fwd(uint8_t *p, size_t n, unsigned k, uint8_t *tmp) {
    unsigned w = k < 2 ? 4 : 8, fm = k & 1;
    size_t m = n / w;
    if (m < 2) return;
    uint64_t prev = 0, wm = w == 4 ? 0xFFFFFFFFull : ~0ull;
    for (size_t i = 0; i < m; i++) {
        uint64_t v = 0;
        for (unsigned j = 0; j < w; j++) v |= (uint64_t)p[i * w + j] << (8 * j);
        if (fm) v = nd_map(v, w);
        uint64_t d = (v - prev) & wm;
        prev = v;
        uint64_t z = ((d << 1) ^ (0 - (d >> (8 * w - 1)))) & wm;
        for (unsigned j = 0; j < w; j++) tmp[j * m + i] = (uint8_t)(z >> (8 * j));
    }
    memcpy(p, tmp, m * w);
}

static void nd_inv(uint8_t *p, size_t n, unsigned k, uint8_t *tmp) {
    unsigned w = k < 2 ? 4 : 8, fm = k & 1;
    size_t m = n / w;
    if (m < 2) return;
    uint64_t prev = 0, wm = w == 4 ? 0xFFFFFFFFull : ~0ull;
    for (size_t i = 0; i < m; i++) {
        uint64_t z = 0;
        for (unsigned j = 0; j < w; j++) z |= (uint64_t)p[j * m + i] << (8 * j);
        uint64_t d = ((z >> 1) ^ (0 - (z & 1))) & wm;
        uint64_t v = (prev + d) & wm;
        prev = v;
        if (fm) v = nd_unmap(v, w);
        for (unsigned j = 0; j < w; j++) tmp[i * w + j] = (uint8_t)(v >> (8 * j));
    }
    memcpy(p, tmp, m * w);
}

/* sum over the w planes of the order-0 entropy (bits per word) of a block already split into planes */
static double nd_planes_entropy(const uint8_t *q, size_t m, unsigned w) {
    double bits = 0;
    for (unsigned j = 0; j < w; j++) {
        uint32_t h[256] = { 0 };
        for (size_t i = 0; i < m; i++) h[q[j * m + i]]++;
        double lt = log2((double)m);
        for (int b = 0; b < 256; b++) if (h[b]) bits -= h[b] * (log2((double)h[b]) - lt);
    }
    return bits / (double)m;
}

/* the word size (1: 4 bytes, 2: 8 bytes) whose delta planes (integer or float mapped) have clearly less order-0 entropy than
 * plain byte planes of the same word size, or 0. smp and tmp hold at least FLT_SAMPLE bytes. */
static unsigned nd_nominate(const uint8_t *sp, size_t S, uint8_t *smp, uint8_t *tmp) {
    double raw[2] = { 0, 0 }, best = 1e9;
    unsigned bk = 0;
    for (unsigned wi = 0; wi < 2; wi++) {
        unsigned w = wi ? 8 : 4;
        size_t m = S / w;
        if (m < 256) return 0;
        for (size_t i = 0; i < m; i++) for (unsigned j = 0; j < w; j++) tmp[j * m + i] = sp[i * w + j];
        raw[wi] = nd_planes_entropy(tmp, m, w);
        for (unsigned f = 0; f < 2; f++) {
            unsigned k = wi * 2 + f;
            memcpy(smp, sp, m * w);
            nd_fwd(smp, m * w, k, tmp);
            double e = nd_planes_entropy(smp, m, w);
            if (e < ND_FRAC * raw[wi] && e / raw[wi] < best) { best = e / raw[wi]; bk = wi + 1; }
        }
    }
    return bk;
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

/* size of a quick LZ pass over a sample: the final test that a transform really pays */
static size_t trial_size(const uint8_t *s, size_t n) {
    hz_params p = hz_params_default();
    p.chain_depth = 4; p.nice_len = 24; p.hash_bits = 16;
    uint8_t *o; size_t on;
    if (lz_compress(s, n, &p, &o, &on) < 0) return (size_t)-1;
    free(o);
    return on;
}

/* one block's filter: mode plus an argument (row width for FM_S16_2D) */
static void apply_fwd(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp, const uint8_t *fl) {
    if (mode == FM_BCJ) bcj_scan(p, L, base, 1, NULL, NULL);
    else if (mode == FM_S16) s16_fwd(p, L, 0, 1, tmp);
    else if (mode == FM_S16_ST) s16_fwd(p, L, 0, 2, tmp);
    else if (mode == FM_S16_2D) s16_fwd(p, L, arg, 1, tmp);
    else if (mode == FM_REC) rec_fwd(p, L, base, arg, fl, tmp);
    else if (mode >= FM_ND && mode < FM_ND + FLT_NND) nd_fwd(p, L, mode - FM_ND, tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_fwd(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

static void apply_inv(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp, const uint8_t *fl) {
    if (mode == FM_BCJ) bcj_scan(p, L, base, 2, NULL, NULL);
    else if (mode == FM_S16) s16_inv(p, L, 0, 1, tmp);
    else if (mode == FM_S16_ST) s16_inv(p, L, 0, 2, tmp);
    else if (mode == FM_S16_2D) s16_inv(p, L, arg, 1, tmp);
    else if (mode == FM_REC) rec_inv(p, L, base, arg, fl, tmp);
    else if (mode >= FM_ND && mode < FM_ND + FLT_NND) nd_inv(p, L, mode - FM_ND, tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_inv(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

/* quick LZ size of the block after a candidate filter */
static size_t trial_with(const uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *smp, uint8_t *tmp) {
    uint8_t fl[FLT_RMAX / 4];
    if (mode == FM_REC) rec_choose(p, L, base, arg, fl);
    memcpy(smp, p, L);
    apply_fwd(smp, L, mode, arg, base, tmp, fl);
    return trial_size(smp, L);
}

/* growable side description */
typedef struct { uint8_t *p; size_t n, cap; int fail; } sidebuf;
static void sb_put(sidebuf *s, unsigned v) {
    if (s->n == s->cap) {
        size_t nc = s->cap ? s->cap * 2 : 256;
        uint8_t *q = (uint8_t *)realloc(s->p, nc);
        if (!q) { s->fail = 1; return; }
        s->p = q; s->cap = nc;
    }
    s->p[s->n++] = (uint8_t)v;
}

int filter_encode(uint8_t *buf, size_t n, uint8_t **side, size_t *side_n) {
    *side = NULL; *side_n = 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    if (!nb) return 0;
    uint8_t *tmp = (uint8_t *)malloc(FLT_BLK);
    uint16_t *cnt = (uint16_t *)malloc(65536 * sizeof *cnt);
    uint8_t *tab = (uint8_t *)malloc(2 * 65536);
    uint8_t *smp = (uint8_t *)malloc(FLT_BLK);
    uint16_t *wbuf = (uint16_t *)malloc(FLT_SAMPLE_W * sizeof *wbuf);
    sidebuf sb = { NULL, 0, 0, 0 };
    int rc = -1, any = 0;
    if (!tmp || !cnt || !tab || !smp || !wbuf) goto done;
    int hk = -1, hage = 0;           /* stride that last won/lost a trial, and how many blocks reused it */
    unsigned hmode = FM_NONE, harg = 0, hnd = 0, hrl = 0;
    int bage = -1, bok = 0;          /* blocks since the last BCJ trial (-1: none in progress) and its verdict */
    unsigned lrec = 0; uint8_t lfl[FLT_RMAX / 4]; /* the last FM_REC description written */
    size_t budget = n / 4 + ((size_t)1 << 20); /* bytes the trials may compress: bounds the encoder slowdown */
    for (size_t b = 0; b < nb; b++) {
        uint8_t *p = buf + b * FLT_BLK;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        uint32_t base = (uint32_t)(b * FLT_BLK);
        unsigned mode = FM_NONE, arg = 0;
        if (L < 4096) { sb_put(&sb, FM_NONE); continue; }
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
                sb_put(&sb, FM_BCJ); any = 1;
                hk = -1; hmode = FM_NONE;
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
        int have_stride = bk >= 0 && best < 0.93 * h1;
        double rs = 0;
        unsigned rl = L == FLT_BLK && !(have_stride && FLT_STRIDE[bk] == 2) ? find_rec(p, L, &rs) : 0; /* 16-bit samples are not records */
        if (getenv("HZ_DBG")) fprintf(stderr, "blk %zu stride %d rl %u rs %.3f\n", b, have_stride ? FLT_STRIDE[bk] : 0, rl, rs);
        unsigned ndk = !have_stride || FLT_STRIDE[bk] == 4 || FLT_STRIDE[bk] == 8 ? nd_nominate(sp, S, smp, tmp) : 0;
        if (getenv("HZ_FORCE")) ndk = 1;
        if (!have_stride && !rl && !ndk) { hk = -1; hmode = FM_NONE; sb_put(&sb, FM_NONE); continue; }
        /* the statistics only nominate a stride or a record length; a quick LZ pass over the whole block decides.
         * The verdict carries over to the following blocks that nominate the same one. */
        /* a reused image width is checked against this block's sample: when it stops fitting (a second image of another
         * width), the verdict is dropped and the block is searched afresh */
        int reuse;
        reuse = hk == (have_stride ? bk : -1) && hnd == ndk && hrl == rl && (hage < 16 || budget < 6 * L) && !(hmode == FM_S16_2D && !width_still_pays(p, L, harg, wbuf));
        if (!reuse) {
            unsigned cm[8], ca[8], nc = 0;
            if (have_stride && FLT_STRIDE[bk] != 0) {
                if (FLT_STRIDE[bk] == 2 || FLT_STRIDE[bk] == 4) {
                    /* 16-bit samples: mono, interleaved stereo, and (mono) images with a detected row width */
                    cm[nc] = FM_S16; ca[nc++] = 0;
                    cm[nc] = FM_S16_ST; ca[nc++] = 0;
                    unsigned w = FLT_STRIDE[bk] == 2 ? find_width(p, L, wbuf) : 0;
                    if (w) { cm[nc] = FM_S16_2D; ca[nc++] = w; }
                    if (FLT_STRIDE[bk] == 4) { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
                } else { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
            }
            if (rl) { cm[nc] = FM_REC; ca[nc++] = rl; }
            if (ndk) { cm[nc] = FM_ND + 2 * (ndk - 1); ca[nc++] = 0; cm[nc] = FM_ND + 2 * (ndk - 1) + 1; ca[nc++] = 0; }
            hmode = FM_NONE; harg = 0; hk = have_stride ? bk : -1; hnd = ndk; hrl = rl; hage = 0;
            if (budget < (size_t)(nc + 1) * L) { hk = -1; sb_put(&sb, FM_NONE); continue; }
            budget -= (size_t)(nc + 1) * L;
            size_t raw = trial_with(p, L, FM_NONE, 0, base, smp, tmp), bsz = raw;
            for (unsigned c = 0; c < nc; c++) {
                size_t sz = trial_with(p, L, cm[c], ca[c], base, smp, tmp);
                if (getenv("HZ_DBG")) fprintf(stderr, "  cand %u %u: %zu vs raw %zu\n", cm[c], ca[c], sz, raw);
                if (sz != (size_t)-1 && raw != (size_t)-1 && (double)sz < (cm[c] == FM_REC ? 0.99 : 0.97) * (double)raw && sz < bsz) {
                    bsz = sz; hmode = cm[c]; harg = ca[c];
                }
            }
        } else hage++;
        mode = hmode; arg = harg;
        if (getenv("HZ_DBG")) fprintf(stderr, "  -> mode %u arg %u reuse %d\n", mode, arg, reuse);
        { const char *fe = getenv("HZ_FORCE"); if (fe) { unsigned fm = 0, fa = 0; sscanf(fe, "%u,%u", &fm, &fa); mode = fm; arg = fa; } }
        if (mode == FM_REC) {
            uint8_t fl[FLT_RMAX / 4];
            rec_choose(p, L, base, arg, fl);
            rec_fwd(p, L, base, arg, fl, tmp);
            unsigned fb = 2 * ((arg + 7) / 8);
            if (lrec == arg && !memcmp(lfl, fl, fb)) sb_put(&sb, FM_REC_SAME);
            else {
                sb_put(&sb, FM_REC); sb_put(&sb, arg & 0xFF); sb_put(&sb, arg >> 8);
                for (unsigned j = 0; j < fb; j++) sb_put(&sb, fl[j]);
                lrec = arg; memcpy(lfl, fl, fb);
            }
            any = 1; hage++;
            continue;
        }
        if (mode != FM_NONE) {
            apply_fwd(p, L, mode, arg, base, tmp, NULL);
            any = 1;
        }
        sb_put(&sb, mode);
        if (mode == FM_S16_2D) { sb_put(&sb, arg & 0xFF); sb_put(&sb, arg >> 8); }
    }
    if (sb.fail) goto done;
    if (any) { *side = sb.p; *side_n = sb.n; sb.p = NULL; }
    rc = 0;
done:
    free(sb.p); free(tmp); free(cnt); free(tab); free(smp); free(wbuf);
    return rc;
}

int filter_decode(uint8_t *buf, size_t n, const uint8_t *side, size_t side_n) {
    if (side_n == 0) return 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    uint8_t *tmp = (uint8_t *)malloc(FLT_BLK);
    if (!tmp) return -1;
    size_t o = 0;
    int rc = -1;
    unsigned lrec = 0; uint8_t lfl[FLT_RMAX / 4];
    for (size_t b = 0; b < nb; b++) {
        if (o >= side_n) goto done;
        unsigned mode = side[o++], arg = 0;
        const uint8_t *fl = NULL;
        if (mode == FM_S16_2D) {
            if (side_n - o < 2) goto done;
            arg = (unsigned)side[o] | (unsigned)side[o + 1] << 8; o += 2;
        } else if (mode == FM_REC) {
            if (side_n - o < 2) goto done;
            arg = (unsigned)side[o] | (unsigned)side[o + 1] << 8; o += 2;
            if (arg < 2 || arg > FLT_RMAX || side_n - o < 2 * ((arg + 7) / 8)) goto done;
            memcpy(lfl, side + o, 2 * ((arg + 7) / 8)); o += 2 * ((arg + 7) / 8);
            lrec = arg; fl = lfl;
        } else if (mode == FM_REC_SAME) {
            if (!lrec) goto done;
            arg = lrec; fl = lfl; mode = FM_REC;
        } else if (mode != FM_NONE && mode != FM_BCJ && mode != FM_S16 && mode != FM_S16_ST && !(mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) && !(mode >= FM_ND && mode < FM_ND + FLT_NND)) goto done;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        apply_inv(buf + b * FLT_BLK, L, mode, arg, (uint32_t)(b * FLT_BLK), tmp, fl);
    }
    rc = o == side_n ? 0 : -1;
done:
    free(tmp);
    return rc;
}
