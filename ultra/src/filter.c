/* filter.c: per-block reversible pre-filters, chosen by cheap statistics.
 *  - x86 BCJ: rel32 targets of CALL/JMP (E8/E9) become absolute addresses.
 *  - TD: byte-plane split at stride s, then a delta inside each plane.
 *  - S16: 16-bit samples predicted from the left (or by the median edge detector for images),
 *    residual zigzagged and split into byte planes.
 *  - REC: fixed-length records (a table of structs, a star catalogue, ...): columns that are better as the difference from
 *    the previous record's byte get it, and columns no model compresses move to the end of each record.
 *  - ND: 32- or 64-bit words (integers, or floats mapped to ordered integers): numeric delta, zigzag, split into byte planes.
 *  - CSV: rows with one delimiter and a fixed field count become one stream per column.
 * All filters keep the length, so LZ positions stay the same. */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <stddef.h>
#include "filter.h"
#include "hz.h"

#define FLT_BLK ((size_t)1 << 18)
#define FLT_SAMPLE ((size_t)1 << 15)
#define FLT_TRIAL FLT_BLK
enum { FM_NONE = 0, FM_BCJ = 1, FM_TD = 2, FM_S16 = 8, FM_S16_2D = 9, FM_S16_ST = 10, FM_REC = 11, FM_REC_SAME = 12, FM_ND = 13, FM_CSV = 17, FM_BCJ_M = 18, FM_A64 = 19, FM_A64_M = 20, FM_BCJ64 = 21, FM_BCJ64_M = 22 }; /* FM_TD + k: stride FLT_STRIDE[k]; FM_S16_2D carries a u16 row width;
 * FM_REC carries a u16 record length and one delta flag bit per column; FM_REC_SAME repeats the previous FM_REC description;
 * FM_ND + k (k < 4): numeric delta of 32-bit (k < 2) or 64-bit words, integers (k even) or floats mapped to ordered integers (k odd) */
#define FLT_NND 4
#define FLT_CMAX 1024 /* most columns of a delimited block; FM_CSV carries delimiter, u16 column count, u32 row count */
#define REC_DELTA_FRAC 0.95 /* a column takes the delta when its estimated cost is below this fraction of the raw cost */
#define REC_MIN_RATE 0.10   /* repeat rate at the record length, at least */
#define REC_PEAK 1.25       /* and this much above the rates one position either side */
#define REC_ABOVE 1.6       /* and this much above the median rate over all lags */
#define REC_GAIN 0.02       /* estimated saving of the column deltas that makes an LZ trial worth running */
#define REC_TAIL 7.5        /* a column that no model gets below this many bits per byte goes to the end of the record */
#define REC_MIN_RAW 0.25    /* trial size of the raw slice, as a fraction of it, at least */
#define ND_MIN_RAW 0.55
#define ND_SAMPLE 8192
#define ND_FRAC 0.97        /* word delta planes need this fraction of the entropy of plain planes to be tried */
#define REC_NEST 16384 /* records the flag choice looks at */
#ifndef FLT_SLICE
#define FLT_SLICE ((size_t)1 << 16)
#endif
/* trials of the record, word and delimited-text filters run on a slice this long */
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
/* per-slice statistics: c candidates, rr/ra repeated as displacement/absolute */
typedef struct { unsigned c, rr, ra; unsigned sc[32], srr[32], sra[32]; } bstat;
#define BCJ_M25 0x1FFFFFFu
#define BCJ_SL 13 /* slice of the mask: 8 KiB (a block has 32) */
static inline uint32_t bcj_sext(uint32_t x25) { return (x25 ^ 0x1000000u) - 0x1000000u; }

static void bcj_scan(uint8_t *p, size_t n, uint32_t base, int mode, uint32_t mask) {
    unsigned pm = 0; /* bit k: position i-1-k was a visited, unconverted opcode */
    for (size_t i = 0; i + 5 <= n;) {
        if ((p[i] & 0xFE) == 0xE8 && (mask >> ((i >> BCJ_SL) & 31) & 1)) {
            if (p[i + 4] == 0 || p[i + 4] == 0xFF) {
                uint32_t v = (uint32_t)p[i + 1] | (uint32_t)p[i + 2] << 8 | (uint32_t)p[i + 3] << 16 | (uint32_t)p[i + 4] << 24;
                uint32_t off = base + (uint32_t)i + 5;
                {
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
}

/* ---- ARM64 BCJ ----
 * BL (imm26) and ADRP (21-bit page offset, when within +-512 MB) become absolute targets, as xz does. The words are aligned
 * to 4 bytes in file coordinates; a slice of 16 KiB (16 per block) is converted only when its mask bit is set. */
#define A64_SL 14
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static void a64_conv(uint8_t *p, size_t n, uint32_t base, int dec, uint32_t mask) {
    for (size_t i = 0; i + 4 <= n; i += 4) {
        if (!(mask >> ((i >> A64_SL) & 31) & 1)) { i |= ((size_t)1 << A64_SL) - 4; continue; }
        uint32_t w = rd32(p + i), pc = base + (uint32_t)i;
        if ((w >> 26) == 0x25) {
            uint32_t v = w & 0x3FFFFFFu, a = pc >> 2;
            v = (dec ? v - a : v + a) & 0x3FFFFFFu;
            wr32(p + i, 0x94000000u | v);
#ifdef A64_B
        } else if ((w >> 26) == 0x05) {
            uint32_t v = w & 0x3FFFFFFu, a = pc >> 2;
            v = (dec ? v - a : v + a) & 0x3FFFFFFu;
            wr32(p + i, 0x14000000u | v);
#endif
#ifndef A64_NOADRP
        } else if ((w & 0x9F000000u) == 0x90000000u) {
            uint32_t src = ((w >> 29) & 3) | ((w >> 3) & 0x001FFFFCu);
            if ((src + 0x00020000u) & 0x001C0000u) continue;
            uint32_t a = pc >> 12;
            src = (dec ? src - a : src + a) & 0x3FFFFu;
            w = (w & 0x9000001Fu) | (src & 3) << 29 | (src & 0x0003FFFCu) << 3 | ((0u - (src & 0x00020000u)) & 0x00E00000u);
            wr32(p + i, w);
#endif
        }
    }
}


/* ---- x86-64 RIP-relative operands ----
 * An instruction with a [rip+disp32] operand (ModRM mod 00, r/m 101: LEA, MOV and the like, CALL/JMP [rip+x]) gets its
 * displacement turned into the absolute address (disp + position of the end of the displacement field), so the same global,
 * string or import slot looks the same wherever it is used. The decision looks at prefix, opcode and ModRM only, which no conversion
 * touches (a converted instruction is skipped whole), so the decoder makes the same decisions. */
/* the position of the displacement of a [rip+disp32] operand of the instruction at i, or 0: optional REX.W, then MOV/LEA
 * (8B, 8D, 89) with ModRM mod 00 r/m 101, or CALL/JMP [rip+x] (FF 15, FF 25) */
static inline size_t rip_disp(const uint8_t *p, size_t i) {
    size_t q = i;
    unsigned b = p[q];
    if ((b & 0xF8) == 0x48) b = p[++q];
    if ((b == 0x8B || b == 0x8D || b == 0x89) && (p[q + 1] & 0xC7) == 0x05) return q + 2;
    if (b == 0xFF && (p[q + 1] == 0x15 || p[q + 1] == 0x25)) return q + 2;
    return 0;
}

static void rip_conv(uint8_t *p, size_t n, uint32_t base, int dec, uint32_t mask) {
    for (size_t i = 0; i + 7 <= n;) {
        size_t d = rip_disp(p, i);
        if (d && d + 4 <= n && (mask >> ((i >> BCJ_SL) & 31) & 1)) {
            uint32_t v = rd32(p + d), a = base + (uint32_t)(d + 4);
            wr32(p + d, dec ? v - a : v + a);
            i = d + 4;
        } else i++;
    }
}

/* x86 block: with rip set (x86-64 code) the RIP-relative operands are converted first, then CALL/JMP rel32 */
static void x86_fwd(uint8_t *p, size_t n, uint32_t base, uint32_t mask, int rip) {
    if (rip) rip_conv(p, n, base, 0, mask);
    bcj_scan(p, n, base, 1, mask);
}
static void x86_inv(uint8_t *p, size_t n, uint32_t base, uint32_t mask, int rip) {
    bcj_scan(p, n, base, 2, mask);
    if (rip) rip_conv(p, n, base, 1, mask);
}

/* number of RIP-relative MOV/LEA with REX.W in the block: x86-64 code has them by the thousand, x86-32 code almost never */
static unsigned rip_count(const uint8_t *p, size_t n) {
    unsigned c = 0;
    for (size_t i = 0; i + 3 <= n; i++) c += (p[i] & 0xFB) == 0x48 && (p[i + 1] == 0x8D || p[i + 1] == 0x8B || p[i + 1] == 0x89) && (p[i + 2] & 0xC7) == 0x05;
    return c;
}

/* ---- code statistics ----
 * The candidates of a block (x86: E8/E9 with a displacement whose top byte is 00 or FF; ARM64: BL and in-range ADRP, per 4-byte word)
 * give, per candidate, its slice and its target as a displacement (rel) and as an absolute address (ab). A target that comes up
 * again as an absolute address more often than as a displacement says the converted form is easier to predict. */
#define NCAND_MAX (FLT_BLK / 4)
typedef struct { uint32_t rel[NCAND_MAX], ab[NCAND_MAX]; uint8_t sl[NCAND_MAX]; unsigned n; } cands;

static void cand_x86(const uint8_t *p, size_t n, uint32_t base, cands *cl) {
    unsigned c = 0;
    for (size_t i = 0; i + 5 <= n;) {
        if ((p[i] & 0xFE) == 0xE8 && (p[i + 4] == 0 || p[i + 4] == 0xFF)) {
            uint32_t v = ((uint32_t)p[i + 1] | (uint32_t)p[i + 2] << 8 | (uint32_t)p[i + 3] << 16) & 0xFFFFFF;
            cl->rel[c] = v; cl->ab[c] = (v + base + (uint32_t)i + 5) & 0xFFFFFF; cl->sl[c++] = (uint8_t)((i >> BCJ_SL) & 31);
            i += 5;
        } else i++;
    }
    cl->n = c;
}

static void cand_a64(const uint8_t *p, size_t n, uint32_t base, cands *cl) {
    unsigned c = 0;
    for (size_t i = 0; i + 4 <= n; i += 4) {
        uint32_t w = rd32(p + i), pc = base + (uint32_t)i;
        if ((w >> 26) == 0x25) { cl->rel[c] = w & 0x3FFFFFFu; cl->ab[c] = ((w & 0x3FFFFFFu) + (pc >> 2)) & 0x3FFFFFFu; }
        else if ((w & 0x9F000000u) == 0x90000000u) {
            uint32_t src = ((w >> 29) & 3) | ((w >> 3) & 0x001FFFFCu);
            if ((src + 0x00020000u) & 0x001C0000u) continue;
            cl->rel[c] = src | 0x4000000u; cl->ab[c] = ((src + (pc >> 12)) & 0x3FFFFu) | 0x8000000u;
        } else continue;
        cl->sl[c++] = (uint8_t)((i >> A64_SL) & 31);
    }
    cl->n = c;
}

/* repeats among the candidates of the block, in order: a target seen earlier counts */
static void cand_stat(const cands *cl, uint8_t *tab /* 2 * 65536 */, bstat *st) {
    memset(tab, 0, 2 * 65536); memset(st, 0, sizeof *st);
    for (unsigned k = 0; k < cl->n; k++) {
        uint32_t h1 = (cl->rel[k] * 2654435761u) >> 16, h2 = (cl->ab[k] * 2654435761u) >> 16;
        unsigned r1 = tab[h1], r2 = tab[65536 + h2], s = cl->sl[k];
        tab[h1] = 1; tab[65536 + h2] = 1;
        st->c++; st->rr += r1; st->ra += r2; st->sc[s]++; st->srr[s] += r1; st->sra[s] += r2;
    }
}


/* Slices (bit k of the result) that look like code of the nominated kind: counted over the whole block, their targets repeat
 * more often as absolute addresses than as displacements. */
static uint32_t slice_mask(const cands *cl, unsigned ns, uint8_t *tab /* 2 * 65536 */) {
    memset(tab, 0, 2 * 65536);
    for (unsigned k = 0; k < cl->n; k++) {
        uint32_t h1 = (cl->rel[k] * 2654435761u) >> 16, h2 = (cl->ab[k] * 2654435761u) >> 16;
        if (tab[h1] < 255) tab[h1]++;
        if (tab[65536 + h2] < 255) tab[65536 + h2]++;
    }
    unsigned sc[32] = { 0 }, rr[32] = { 0 }, ra[32] = { 0 };
    for (unsigned k = 0; k < cl->n; k++) {
        uint32_t h1 = (cl->rel[k] * 2654435761u) >> 16, h2 = (cl->ab[k] * 2654435761u) >> 16;
        unsigned s = cl->sl[k];
        sc[s]++; rr[s] += tab[h1] >= 2; ra[s] += tab[65536 + h2] >= 2;
    }
    static int t0 = -1, td = 8;
#ifdef HZ_FDBG
    if (t0 < 0) { const char *e = getenv("HZ_T0"); t0 = e ? atoi(e) : 1; e = getenv("HZ_TD"); td = e ? atoi(e) : 16; }
#else
    t0 = 1; td = 16;
#endif
    uint32_t m = 0;
    for (unsigned s = 0; s < ns; s++) if ((int)(ra[s] > rr[s] ? ra[s] : rr[s]) >= t0 + (int)(sc[s] / td)) m |= 1u << s;
#ifdef HZ_FDBG
    if (getenv("HZ_FST")) { for (unsigned s = 0; s < ns; s++) fprintf(stderr, "%u/%u/%u ", sc[s], rr[s], ra[s]); fprintf(stderr, "m=%x%c", m, 10); }
#endif
    return m;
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
static double rec_choose(const uint8_t *p, size_t n, size_t base, unsigned L, uint8_t *fl) {
    unsigned fb = (L + 7) / 8;
    memset(fl, 0, 2 * fb);
    if (n < 4 * (size_t)L) return 0;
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
    double sum_raw = 0, sum_best = 0;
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
        sum_raw += bits[0]; sum_best += d ? bits[1] : bits[0];
        if (d) fl[j >> 3] |= (uint8_t)(1u << (j & 7));
        double lo = bits[0];
        if (bits[1] < lo) lo = bits[1];
        if (bits0[0] < lo) lo = bits0[0];
        if (bits0[1] < lo) lo = bits0[1];
        if (REC_TAIL > 0 && lo >= REC_TAIL * (double)r) fl[fb + (j >> 3)] |= (uint8_t)(1u << (j & 7));
        for (size_t k = 0; k < r; k++) { size_t q = off + k * L + j; pc[k] = d ? (uint8_t)(p[q] - p[q - L]) : p[q]; }
    }
    return sum_raw > 0 ? (sum_raw - sum_best) / sum_raw : 0; /* estimated saving of the deltas */
}

/* Record length from how often a byte equals the one L positions on, over a sample from the middle of the block.
 * A record length shows as a peak in that count (higher than at L-1 and L+1, and well above the median over all lags); the
 * smallest L within 15% of the best peak wins, since multiples of the length peak just as high. Returns 0 when there is no
 * convincing peak. A short sample screens first, so blocks without any structure cost little. */
#define FLT_RSAMPLE 16384
#define FLT_RQUICK 4096
/* number of positions i < n with a[i] == b[i] */
static uint32_t eq_count(const uint8_t *a, const uint8_t *b, size_t n) {
    uint32_t total = 0;
    size_t i = 0;
#if defined(__ARM_NEON)
    while (i + 16 <= n) {
        uint8x16_t acc = vdupq_n_u8(0);
        for (unsigned k = 0; k < 255 && i + 16 <= n; k++, i += 16) acc = vsubq_u8(acc, vceqq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
        total += vaddvq_u16(vpaddlq_u8(acc));
    }
#endif
    for (; i < n; i++) total += a[i] == b[i];
    return total;
}

static unsigned rec_scan(const uint8_t *s, size_t S) {
    double sc[FLT_RMAX + 2], bestv = 0;
    for (unsigned l = 1; l <= FLT_RMAX + 1; l++) {
        sc[l] = (double)eq_count(s, s + l, S - l) / (double)(S - l);
    }
    for (unsigned l = FLT_RMIN; l <= FLT_RMAX; l++) {
        double nb = sc[l - 1] > sc[l + 1] ? sc[l - 1] : sc[l + 1];
        if (sc[l] >= REC_MIN_RATE && sc[l] >= REC_PEAK * nb && sc[l] > bestv) bestv = sc[l];
    }
    if (bestv == 0) return 0;
    unsigned hist[257] = { 0 }, acc = 0, q = 0; /* median rate over all lags, in steps of 1/256 */
    for (unsigned l = 1; l <= FLT_RMAX; l++) hist[(unsigned)(sc[l] * 256.0)]++;
    while (q < 256 && (acc += hist[q]) < FLT_RMAX / 2) q++;
    if (bestv < REC_ABOVE * ((double)q / 256.0)) return 0;
    for (unsigned l = FLT_RMIN; l <= FLT_RMAX; l++) {
        double nb = sc[l - 1] > sc[l + 1] ? sc[l - 1] : sc[l + 1];
        if (sc[l] >= REC_MIN_RATE && sc[l] >= REC_PEAK * nb && sc[l] >= 0.85 * bestv) return l;
    }
    return 0;
}

static unsigned find_rec(const uint8_t *p, size_t n) {
    if (n < FLT_RSAMPLE) return 0;
    if (!rec_scan(p + (n - FLT_RQUICK) / 2, FLT_RQUICK)) return 0;
    return rec_scan(p + (n - FLT_RSAMPLE) / 2, FLT_RSAMPLE);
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
    if (S > ND_SAMPLE) { sp += (S - ND_SAMPLE) / 2; S = ND_SAMPLE; }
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

/* ---- delimited text ----
 * A block of rows with one delimiter character and the same number of fields in every row is turned into column streams:
 * [head][column 0][column 1]...[column C-1][tail]. The head is the partial row before the first newline and the tail
 * the bytes after the last one; both stay in place. Column j holds, row after row, field j followed by its terminator (the
 * delimiter, or the newline for the last column), so no byte is added or lost. The decoder finds the column ends by counting
 * terminators, then deals the rows out again. */
typedef struct { unsigned delim, cols; size_t rows, r0, r1; } csv_info; /* body = [r0, r1) */

static int csv_probe(const uint8_t *p, size_t n, csv_info *ci) {
    const uint8_t *f = memchr(p, '\n', n);
    if (!f) return 0;
    size_t r0 = (size_t)(f - p) + 1, r1 = r0;
    size_t i = r0;
    {   /* last newline */
        size_t j = n;
        while (j > r0 && p[j - 1] != '\n') j--;
        if (j <= r0) return 0;
        r1 = j;
    }
    static const uint8_t dl[] = { ',', '\t', ';', '|' };
    for (unsigned d = 0; d < sizeof dl; d++) {
        unsigned cols = 1;
        const uint8_t *e = memchr(p + r0, '\n', r1 - r0);
        for (const uint8_t *q = p + r0; q < e; q++) cols += *q == dl[d];
        if (cols < 2 || cols > FLT_CMAX) continue;
        size_t rows = 0;
        unsigned cur = 1;
        for (i = r0; i < r1; i++) {
            uint8_t c = p[i];
            if (c == dl[d]) cur++;
            else if (c == '\n') { if (cur != cols) break; cur = 1; rows++; }
        }
        if (i == r1 && rows >= 16) { ci->delim = dl[d]; ci->cols = cols; ci->rows = rows; ci->r0 = r0; ci->r1 = r1; return 1; }
    }
    return 0;
}

static void csv_fwd(uint8_t *p, size_t n, uint8_t *tmp) {
    csv_info ci;
    if (!csv_probe(p, n, &ci)) return;
    size_t colsz[FLT_CMAX], wr[FLT_CMAX];
    unsigned C = ci.cols, j = 0;
    memset(colsz, 0, C * sizeof *colsz);
    for (size_t i = ci.r0; i < ci.r1; i++) {
        colsz[j]++;
        if (p[i] == ci.delim) j++;
        else if (p[i] == '\n') j = 0;
    }
    size_t o = 0;
    for (j = 0; j < C; j++) { wr[j] = o; o += colsz[j]; }
    j = 0;
    for (size_t i = ci.r0; i < ci.r1; i++) {
        tmp[wr[j]++] = p[i];
        if (p[i] == ci.delim) j++;
        else if (p[i] == '\n') j = 0;
    }
    memcpy(p + ci.r0, tmp, ci.r1 - ci.r0);
}

/* side: delimiter, u16 column count, u32 row count. Returns 0, or -1 when the streams do not hold that many rows. */
static int csv_inv(uint8_t *p, size_t n, const uint8_t *sd, uint8_t *tmp) {
    unsigned delim = sd[0], C = (unsigned)sd[1] | (unsigned)sd[2] << 8;
    size_t rows = (size_t)sd[3] | (size_t)sd[4] << 8 | (size_t)sd[5] << 16 | (size_t)sd[6] << 24;
    const uint8_t *f = memchr(p, '\n', n);
    if (!f || C < 2 || C > FLT_CMAX || !rows) return -1;
    size_t r0 = (size_t)(f - p) + 1, pos = r0;
    const uint8_t *cp[FLT_CMAX];
    for (unsigned j = 0; j < C; j++) {
        cp[j] = p + pos;
        uint8_t t = j + 1 < C ? (uint8_t)delim : (uint8_t)'\n';
        size_t cnt = 0;
        while (cnt < rows) {
            if (pos >= n) return -1;
            cnt += p[pos++] == t;
        }
    }
    size_t r1 = pos, o = 0;
    for (size_t r = 0; r < rows; r++) {
        for (unsigned j = 0; j < C; j++) {
            uint8_t t = j + 1 < C ? (uint8_t)delim : (uint8_t)'\n', c;
            do { c = *cp[j]++; tmp[o++] = c; } while (c != t);
        }
    }
    if (o != r1 - r0) return -1;
    memcpy(p + r0, tmp, o);
    return 0;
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
static size_t trial_size(const uint8_t *s, size_t n, int deep) {
    hz_params p = hz_params_default();
    p.chain_depth = deep ? 32 : 4; p.nice_len = deep ? 96 : 24; p.hash_bits = 16;
    uint8_t *o; size_t on;
    if (lz_compress(s, n, &p, &o, &on) < 0) return (size_t)-1;
    free(o);
    return on;
}

/* one block's filter: mode plus an argument (row width for FM_S16_2D) */
static void apply_fwd(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp, const uint8_t *fl) {
    if (mode == FM_BCJ) x86_fwd(p, L, base, ~0u, 0);
    else if (mode == FM_BCJ_M) x86_fwd(p, L, base, arg, 0);
    else if (mode == FM_BCJ64) x86_fwd(p, L, base, ~0u, 1);
    else if (mode == FM_BCJ64_M) x86_fwd(p, L, base, arg, 1);
    else if (mode == FM_A64) a64_conv(p, L, base, 0, ~0u);
    else if (mode == FM_A64_M) a64_conv(p, L, base, 0, arg);
    else if (mode == FM_S16) s16_fwd(p, L, 0, 1, tmp);
    else if (mode == FM_S16_ST) s16_fwd(p, L, 0, 2, tmp);
    else if (mode == FM_S16_2D) s16_fwd(p, L, arg, 1, tmp);
    else if (mode == FM_REC) rec_fwd(p, L, base, arg, fl, tmp);
    else if (mode >= FM_ND && mode < FM_ND + FLT_NND) nd_fwd(p, L, mode - FM_ND, tmp);
    else if (mode == FM_CSV) csv_fwd(p, L, tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_fwd(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

static void apply_inv(uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *tmp, const uint8_t *fl) {
    if (mode == FM_BCJ) x86_inv(p, L, base, ~0u, 0);
    else if (mode == FM_BCJ_M) x86_inv(p, L, base, arg, 0);
    else if (mode == FM_BCJ64) x86_inv(p, L, base, ~0u, 1);
    else if (mode == FM_BCJ64_M) x86_inv(p, L, base, arg, 1);
    else if (mode == FM_A64) a64_conv(p, L, base, 1, ~0u);
    else if (mode == FM_A64_M) a64_conv(p, L, base, 1, arg);
    else if (mode == FM_S16) s16_inv(p, L, 0, 1, tmp);
    else if (mode == FM_S16_ST) s16_inv(p, L, 0, 2, tmp);
    else if (mode == FM_S16_2D) s16_inv(p, L, arg, 1, tmp);
    else if (mode == FM_REC) rec_inv(p, L, base, arg, fl, tmp);
    else if (mode >= FM_ND && mode < FM_ND + FLT_NND) nd_inv(p, L, mode - FM_ND, tmp);
    else if (mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) td_inv(p, L, FLT_STRIDE[mode - FM_TD], tmp);
}

/* quick LZ size of the block after a candidate filter */
static size_t trial_with(const uint8_t *p, size_t L, unsigned mode, unsigned arg, uint32_t base, uint8_t *smp, uint8_t *tmp, int deep) {
    uint8_t fl[FLT_RMAX / 4];
    if (mode == FM_REC) rec_choose(p, L, base, arg, fl);
    memcpy(smp, p, L);
    apply_fwd(smp, L, mode, arg, base, tmp, fl);
    return trial_size(smp, L, deep);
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
    unsigned hmode = FM_NONE, harg = 0, hnd = 0, hrl = 0, hcv = 0;
    int bage = -1, bok = 0; unsigned btyp = 0;          /* blocks since the last BCJ trial (-1: none in progress) and its verdict */
    unsigned lrec = 0; uint8_t lfl[FLT_RMAX / 4]; /* the last FM_REC description written */
    unsigned rfail = 0, rskip = 0, nfail = 0, nskip = 0; /* consecutive lost trials of REC and ND, and blocks left to skip them */
    size_t budget = n / 4 + ((size_t)1 << 20); /* bytes the trials may compress: bounds the encoder slowdown */
    size_t bbudget = budget;         /* the same for the BCJ trials alone, so the other filters' trials cannot starve them */
    for (size_t b = 0; b < nb; b++) {
        uint8_t *p = buf + b * FLT_BLK;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        uint32_t base = (uint32_t)(b * FLT_BLK);
        unsigned mode = FM_NONE, arg = 0;
        if (L < 4096) { sb_put(&sb, FM_NONE); continue; }
        /* executable code: the repeat statistics nominate x86 or ARM64 code; a trial confirms it at the start of a run of blocks,
         * and a mask of slices says which parts of the block look like code and are converted */
        unsigned bt = 0;
        {
            static cands cl;
            bstat bx, ba;
            cand_x86(p, L, base, &cl); cand_stat(&cl, tab, &bx);
            cand_a64(p, L, base, &cl); cand_stat(&cl, tab, &ba);
#ifdef HZ_FDBG
            if (getenv("HZ_FST")) { unsigned rc = 0; for (size_t i = 0; i + 3 <= L; i++) rc += (p[i] == 0x48 || p[i] == 0x4C) && (p[i + 1] == 0x8D || p[i + 1] == 0x8B || p[i + 1] == 0x89) && (p[i + 2] & 0xC7) == 0x05; fprintf(stderr, "ST c=%u rr=%u ra=%u rip=%u%c", bx.c, bx.rr, bx.ra, rc, 10); }
#endif
            int px = bx.ra >= bx.rr + 32 + bx.c / 8, pa = ba.ra >= ba.rr + 32 + ba.c / 8 || (size_t)ba.c * 75 >= L; /* dense BL/ADRP words: a trial decides */
            if (px && (!pa || bx.ra - bx.rr >= ba.ra - ba.rr)) bt = rip_count(p, L) >= 32 + L / 8192 ? 3 : 1; /* 3: x86-64 */
            else if (pa) bt = 2;
#ifdef HZ_FDBG
            if (getenv("HZ_FORCE_A64")) bt = 2;
#endif
        }
        if (bt) {
            if (bt != btyp || bage >= 16 || bage < 0) {
                bage = 0; bok = 0; btyp = bt;
                size_t *bbp = &bbudget;
#ifdef HZ_FDBG
                if (getenv("HZ_SHARE")) bbp = &budget;
#endif
                if (*bbp >= 2 * L) {
                    *bbp -= 2 * L;
                    size_t raw = trial_with(p, L, FM_NONE, 0, base, smp, tmp, 0);
                    size_t bj = trial_with(p, L, bt == 1 ? FM_BCJ : bt == 3 ? FM_BCJ64 : FM_A64, 0, base, smp, tmp, 0);
                    bok = raw != (size_t)-1 && bj != (size_t)-1 && (double)bj < 0.99 * (double)raw;
                } else bage = -1;
            } else bage++;
            if (bok) {
                unsigned ns = (unsigned)((L + ((size_t)1 << (bt != 2 ? BCJ_SL : A64_SL)) - 1) >> (bt != 2 ? BCJ_SL : A64_SL));
                uint32_t mk = 0, full = ns >= 32 ? 0xFFFFFFFFu : (1u << ns) - 1;
                { static cands cl; if (bt != 2) cand_x86(p, L, base, &cl); else cand_a64(p, L, base, &cl); mk = slice_mask(&cl, ns, tab); }
                if (mk == 0) goto nobcj;
                if (mk == full) {
                    if (bt != 2) x86_fwd(p, L, base, ~0u, bt == 3); else a64_conv(p, L, base, 0, ~0u);
                    sb_put(&sb, bt == 1 ? FM_BCJ : bt == 3 ? FM_BCJ64 : FM_A64);
                } else {
                    if (bt != 2) x86_fwd(p, L, base, mk, bt == 3); else a64_conv(p, L, base, 0, mk);
                    sb_put(&sb, bt == 1 ? FM_BCJ_M : bt == 3 ? FM_BCJ64_M : FM_A64_M);
                    for (int q = 0; q < 4; q++) sb_put(&sb, mk >> (8 * q) & 0xFF);
                }
                any = 1;
                hk = -1; hmode = FM_NONE;
                continue;
            }
        } else bage = -1;
nobcj:;

        size_t S = L < FLT_SAMPLE ? L : FLT_SAMPLE;
        const uint8_t *sp = p + (L - S) / 2;
        double h1 = h1_raw(sp, S, cnt), best = 1e9; int bk = -1;
        for (int k = 0; k < FLT_NSTRIDE; k++) {
            double h = h0_lane(sp, S, FLT_STRIDE[k], cnt);
            if (h < best) { best = h; bk = k; }
        }
        int have_stride = bk >= 0 && best < 0.93 * h1;
        unsigned rl = L == FLT_BLK && !(have_stride && FLT_STRIDE[bk] == 2) ? find_rec(p, L) : 0; /* 16-bit samples are not records */
        unsigned ndk = !have_stride || FLT_STRIDE[bk] == 4 || FLT_STRIDE[bk] == 8 ? nd_nominate(sp, S, smp, tmp) : 0;
        csv_info ci;
        unsigned cv = csv_probe(p, L, &ci) ? ci.delim << 16 | ci.cols : 0;
        /* a nominee whose trials keep losing is tried less and less often (blocks to skip: 1, 3, 7, ... up to 63) */
        if (rl && rskip) { rskip--; rl = 0; }
        if (ndk && nskip) { nskip--; ndk = 0; }
#ifdef HZ_FDBG
        { const char *e = getenv("HZ_FOFF"); unsigned off = e ? (unsigned)atoi(e) : 0; if (off & 1) rl = 0; if (off & 2) ndk = 0; if (off & 4) cv = 0; if (off & 8) have_stride = 0; }
#endif
        if (cv) rl = ndk = 0; /* delimited text is not a fixed-record or numeric-word table */
        if (!have_stride && !rl && !ndk && !cv) { hk = -1; hmode = FM_NONE; sb_put(&sb, FM_NONE); continue; }
        /* the statistics only nominate a stride or a record length; a quick LZ pass over the whole block decides.
         * The verdict carries over to the following blocks that nominate the same one. */
        /* a reused image width is checked against this block's sample: when it stops fitting (a second image of another
         * width), the verdict is dropped and the block is searched afresh */
        int reuse;
        reuse = hk == (have_stride ? bk : -1) && hnd == ndk && hrl == rl && hcv == cv && (hage < 16 || budget < 6 * L) && !(hmode == FM_S16_2D && !width_still_pays(p, L, harg, wbuf));
        if (!reuse) {
            unsigned cm[8], ca[8], nc = 0, nnew;
            if (have_stride) {
                if (FLT_STRIDE[bk] == 2 || FLT_STRIDE[bk] == 4) {
                    /* 16-bit samples: mono, interleaved stereo, and (mono) images with a detected row width */
                    cm[nc] = FM_S16; ca[nc++] = 0;
                    cm[nc] = FM_S16_ST; ca[nc++] = 0;
                    unsigned w = FLT_STRIDE[bk] == 2 ? find_width(p, L, wbuf) : 0;
                    if (w) { cm[nc] = FM_S16_2D; ca[nc++] = w; }
                    if (FLT_STRIDE[bk] == 4) { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
                } else { cm[nc] = (unsigned)(FM_TD + bk); ca[nc++] = 0; }
            }
            nnew = nc; /* the candidates from here on are tried on a slice of the block */
            if (cv) { cm[nc] = FM_CSV; ca[nc++] = cv; }
            if (rl) {
                uint8_t fl0[FLT_RMAX / 4];
                if (rec_choose(p, L, base, rl, fl0) >= REC_GAIN) { cm[nc] = FM_REC; ca[nc++] = rl; }
            }
            if (ndk) { cm[nc] = FM_ND + 2 * (ndk - 1); ca[nc++] = 0; cm[nc] = FM_ND + 2 * (ndk - 1) + 1; ca[nc++] = 0; }
            hmode = FM_NONE; harg = 0; hk = have_stride ? bk : -1; hnd = ndk; hrl = rl; hcv = cv; hage = 0;
            if (!nc) { if (rfail < 6) rfail++; rskip = (1u << rfail) - 1; sb_put(&sb, FM_NONE); continue; } /* only a record nominee that failed the estimate */
            size_t SL = L < 2 * FLT_SLICE ? L : FLT_SLICE, so = ((L - SL) / 2) & ~(size_t)7;
            size_t cost = (nnew ? (size_t)(nnew + 1) * L : 0) + (nc > nnew ? (size_t)(nc - nnew + 1 + (nnew ? 1 : 0)) * SL : 0);
            if (budget < cost) { hk = -1; sb_put(&sb, FM_NONE); continue; }
            budget -= cost;
            double bratio = 1.0;
            if (nnew) {
                size_t raw = trial_with(p, L, FM_NONE, 0, base, smp, tmp, 0);
                for (unsigned c = 0; c < nnew; c++) {
                    size_t sz = trial_with(p, L, cm[c], ca[c], base, smp, tmp, 0);
                    if (sz != (size_t)-1 && raw != (size_t)-1 && (double)sz < 0.97 * (double)raw && (double)sz < bratio * (double)raw) { bratio = (double)sz / (double)raw; hmode = cm[c]; harg = ca[c]; }
                }
            }
            if (nc > nnew) {
                unsigned p1m = hmode, p1a = harg;
                size_t raw = trial_with(p + so, SL, FM_NONE, 0, base + (uint32_t)so, smp, tmp, 1);
                if (hmode != FM_NONE && raw != (size_t)-1) { /* the winner so far, measured on the same slice and at the same depth as the newcomers */
                    size_t sz = trial_with(p + so, SL, hmode, harg, base + (uint32_t)so, smp, tmp, 1);
                    bratio = sz != (size_t)-1 ? (double)sz / (double)raw : 1.0;
                }
                for (unsigned c = nnew; c < nc; c++) {
                    size_t sz = trial_with(p + so, SL, cm[c], ca[c], base + (uint32_t)so, smp, tmp, 1);
                    /* data the LZ pass already compresses well (repeats, zero runs) gains little in practice from a reordering
                     * that also hides repeats from earlier blocks, whatever a trial on one slice says */
#ifdef HZ_FDBG
                    if (getenv("HZ_FBLK")) fprintf(stderr, "TRIAL %zu mode %u raw %.3f sz %.3f best %.3f%c", b, cm[c], (double)raw / (double)SL, (double)sz / (double)SL, bratio * (double)raw / (double)SL, 10);
#endif
                    double need = cm[c] == FM_REC ? REC_MIN_RAW : cm[c] == FM_CSV ? 0 : ND_MIN_RAW;
                    if (sz != (size_t)-1 && raw != (size_t)-1 && (double)raw >= need * (double)SL && (double)sz < (cm[c] == FM_REC ? 0.99 : 0.97) * (double)raw && (double)sz < bratio * (double)raw) { bratio = (double)sz / (double)raw; hmode = cm[c]; harg = ca[c]; }
                }
                /* a slice does not see matches from far away in the block that a reordering would hide: the newcomer that won
                 * on the slice has to win on the whole block as well (against plain data, and against the earlier winner) */
                if (SL < L && hmode != p1m) {
                    int ok = 0;
                    if (budget >= (p1m != FM_NONE ? 3 : 2) * L) {
                        budget -= (p1m != FM_NONE ? 3 : 2) * L;
                        size_t rf = trial_with(p, L, FM_NONE, 0, base, smp, tmp, 1), sf = trial_with(p, L, hmode, harg, base, smp, tmp, 1);
                        double thr = hmode == FM_REC ? 0.99 : 0.97;
                        ok = rf != (size_t)-1 && sf != (size_t)-1 && (double)sf < thr * (double)rf;
                        if (ok && p1m != FM_NONE) { size_t s1 = trial_with(p, L, p1m, p1a, base, smp, tmp, 1); ok = s1 == (size_t)-1 || sf < s1; }
                    }
                    if (!ok) { hmode = p1m; harg = p1a; }
                }
            }
            if (rl) { if (hmode == FM_REC) rfail = 0; else { if (rfail < 6) rfail++; rskip = (1u << rfail) - 1; } }
            if (ndk) { if (hmode >= FM_ND && hmode < FM_ND + FLT_NND) nfail = 0; else { if (nfail < 6) nfail++; nskip = (1u << nfail) - 1; } }
        } else hage++;
        mode = hmode; arg = harg;
        if (mode == FM_REC) {
            uint8_t fl[FLT_RMAX / 4];
#ifdef HZ_FDBG
            if (getenv("HZ_FBLK")) fprintf(stderr, "BLK %zu REC %u%c", b, arg, 10);
#endif
            rec_choose(p, L, base, arg, fl);
            rec_fwd(p, L, base, arg, fl, tmp);
            unsigned fb = 2 * ((arg + 7) / 8);
            if (lrec == arg && !memcmp(lfl, fl, fb)) sb_put(&sb, FM_REC_SAME);
            else {
                sb_put(&sb, FM_REC); sb_put(&sb, arg & 0xFF); sb_put(&sb, arg >> 8);
                for (unsigned j = 0; j < fb; j++) sb_put(&sb, fl[j]);
                lrec = arg; memcpy(lfl, fl, fb);
            }
            any = 1;
            continue;
        }
        if (mode == FM_CSV) {
            csv_info c2;
            if (!csv_probe(p, L, &c2)) { sb_put(&sb, FM_NONE); continue; }
            csv_fwd(p, L, tmp);
            sb_put(&sb, FM_CSV); sb_put(&sb, c2.delim); sb_put(&sb, c2.cols & 0xFF); sb_put(&sb, c2.cols >> 8);
            for (int q = 0; q < 4; q++) sb_put(&sb, (unsigned)(c2.rows >> (8 * q)) & 0xFF);
            any = 1;
            continue;
        }
        if (mode != FM_NONE) {
#ifdef HZ_FDBG
            if (getenv("HZ_FBLK")) fprintf(stderr, "BLK %zu mode %u arg %u%c", b, mode, arg, 10);
#endif
            apply_fwd(p, L, mode, arg, base, tmp, NULL);
            any = 1;
        }
        sb_put(&sb, mode);
        if (mode == FM_S16_2D) { sb_put(&sb, arg & 0xFF); sb_put(&sb, arg >> 8); }
    }
    if (sb.fail) goto done;
#ifdef HZ_FDBG
    if (getenv("HZ_FDBG")) { for (size_t i = 0; i < sb.n; i++) fprintf(stderr, "%u ", sb.p[i]); fprintf(stderr, "%c", 10); }
#endif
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
        } else if (mode == FM_CSV) {
            if (side_n - o < 7) goto done;
            size_t cl = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
            if (csv_inv(buf + b * FLT_BLK, cl, side + o, tmp) < 0) goto done;
            o += 7;
            continue;
        } else if (mode == FM_REC_SAME) {
            if (!lrec) goto done;
            arg = lrec; fl = lfl; mode = FM_REC;
        } else if (mode == FM_BCJ_M || mode == FM_A64_M || mode == FM_BCJ64_M) {
            if (side_n - o < 4) goto done;
            arg = (unsigned)side[o] | (unsigned)side[o + 1] << 8 | (unsigned)side[o + 2] << 16 | (unsigned)side[o + 3] << 24; o += 4;
        } else if (mode != FM_NONE && mode != FM_BCJ && mode != FM_BCJ64 && mode != FM_A64 && mode != FM_S16 && mode != FM_S16_ST && !(mode >= FM_TD && mode < FM_TD + FLT_NSTRIDE) && !(mode >= FM_ND && mode < FM_ND + FLT_NND)) goto done;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        apply_inv(buf + b * FLT_BLK, L, mode, arg, (uint32_t)(b * FLT_BLK), tmp, fl);
    }
    rc = o == side_n ? 0 : -1;
done:
    free(tmp);
    return rc;
}
