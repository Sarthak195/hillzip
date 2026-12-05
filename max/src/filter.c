/* filter.c: per-block reversible pre-filters, chosen by cheap statistics.
 *  - x86 BCJ: rel32 targets of CALL/JMP (E8/E9) become absolute addresses.
 *  - sample transform (TD): byte-plane split at stride s, then a delta inside each plane.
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
enum { FM_NONE = 0, FM_BCJ = 1, FM_TD = 2 }; /* FM_TD + k: stride FLT_STRIDE[k] */
static const unsigned char FLT_STRIDE[] = { 1, 2, 3, 4, 6, 8 };
#define FLT_NSTRIDE ((int)sizeof FLT_STRIDE)

/* ---- x86 BCJ ---- */
static void bcj_x86(uint8_t *p, size_t n, uint32_t base, int enc) {
    if (n < 5) return;
    /* A skipped E8/E9 looks at p[i+4]; a later conversion within 3 bytes would rewrite that byte
     * between encoder and decoder, so conversions right after a visited opcode are blocked. */
    ptrdiff_t last = -10;
    for (size_t i = 0; i + 5 <= n;) {
        if ((p[i] & 0xFE) == 0xE8 && (ptrdiff_t)i - last > 3 && (p[i + 4] == 0 || p[i + 4] == 0xFF)) {
            uint32_t v = (uint32_t)p[i + 1] | (uint32_t)p[i + 2] << 8 | (uint32_t)p[i + 3] << 16 | (uint32_t)p[i + 4] << 24;
            uint32_t off = base + (uint32_t)i + 5;
            v = enc ? v + off : v - off;
            p[i + 1] = (uint8_t)v; p[i + 2] = (uint8_t)(v >> 8); p[i + 3] = (uint8_t)(v >> 16);
            p[i + 4] = (uint8_t)(0 - ((v >> 24) & 1));
            i += 5;
        } else {
            if ((p[i] & 0xFE) == 0xE8) last = (ptrdiff_t)i;
            i++;
        }
    }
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

/* does BCJ pay? compare how often the 24-bit target repeats as absolute vs relative */
static int bcj_pays(const uint8_t *p, size_t n, uint32_t base, uint8_t *tab /* 2 * 65536 */) {
    memset(tab, 0, 2 * 65536);
    unsigned c = 0, r_rel = 0, r_abs = 0;
    ptrdiff_t last = -10;
    for (size_t i = 0; i + 5 <= n;) {
        if ((p[i] & 0xFE) == 0xE8 && (ptrdiff_t)i - last > 3 && (p[i + 4] == 0 || p[i + 4] == 0xFF)) {
            uint32_t rel = (uint32_t)p[i + 1] | (uint32_t)p[i + 2] << 8 | (uint32_t)p[i + 3] << 16;
            uint32_t ab = (rel + base + (uint32_t)i + 5) & 0xFFFFFF;
            uint32_t h1 = (rel * 2654435761u) >> 16, h2 = (ab * 2654435761u) >> 16;
            c++; r_rel += tab[h1]; tab[h1] = 1; r_abs += tab[65536 + h2]; tab[65536 + h2] = 1;
            i += 5;
        } else {
            if ((p[i] & 0xFE) == 0xE8) last = (ptrdiff_t)i;
            i++;
        }
    }
    return r_abs >= r_rel + 32 + c / 8;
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

int filter_encode(uint8_t *buf, size_t n, uint8_t **side, size_t *side_n) {
    *side = NULL; *side_n = 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    if (!nb) return 0;
    uint8_t *modes = (uint8_t *)calloc(nb, 1);
    uint8_t *tmp = (uint8_t *)malloc(FLT_BLK);
    uint16_t *cnt = (uint16_t *)malloc(65536 * sizeof *cnt);
    uint8_t *tab = (uint8_t *)malloc(2 * 65536);
    uint8_t *smp = (uint8_t *)malloc(FLT_BLK);
    if (!modes || !tmp || !cnt || !tab || !smp) { free(modes); free(tmp); free(cnt); free(tab); free(smp); return -1; }
    int any = 0, hk = -1, hdec = 0, hage = 0;
    for (size_t b = 0; b < nb; b++) {
        uint8_t *p = buf + b * FLT_BLK;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        if (L < 4096) continue;
        if (bcj_pays(p, L, (uint32_t)(b * FLT_BLK), tab)) {
            bcj_x86(p, L, (uint32_t)(b * FLT_BLK), 1);
            modes[b] = FM_BCJ; any = 1;
            continue;
        }
        size_t S = L < FLT_SAMPLE ? L : FLT_SAMPLE;
        const uint8_t *sp = p + (L - S) / 2;
        double h1 = h1_raw(sp, S, cnt), best = 1e9; int bk = -1;
        for (int k = 0; k < FLT_NSTRIDE; k++) {
            double h = h0_lane(sp, S, FLT_STRIDE[k], cnt);
            if (h < best) { best = h; bk = k; }
        }
        if (bk < 0 || best >= 0.88 * h1) { hk = -1; continue; }
        /* the statistics only nominate a stride; a quick LZ pass over the whole block decides.
         * The verdict carries over to the following blocks that nominate the same stride. */
        int take;
        if (hk == bk && hage < 16) { take = hdec; hage++; }
        else {
            memcpy(smp, p, L);
            size_t raw = trial_size(smp, L);
            td_fwd(smp, L, FLT_STRIDE[bk], tmp);
            size_t td = trial_size(smp, L);
            take = raw != (size_t)-1 && td != (size_t)-1 && (double)td < 0.97 * (double)raw;
            hk = bk; hdec = take; hage = 0;
        }
        if (take) {
            td_fwd(p, L, FLT_STRIDE[bk], tmp);
            modes[b] = (uint8_t)(FM_TD + bk); any = 1;
        }
    }
    free(tmp); free(cnt); free(tab); free(smp);
    if (!any) { free(modes); return 0; }
    *side = modes; *side_n = nb;
    return 0;
}

int filter_decode(uint8_t *buf, size_t n, const uint8_t *side, size_t side_n) {
    if (side_n == 0) return 0;
    size_t nb = (n + FLT_BLK - 1) / FLT_BLK;
    if (side_n != nb) return -1;
    for (size_t b = 0; b < nb; b++) if (side[b] >= FM_TD + FLT_NSTRIDE) return -1;
    uint8_t *tmp = (uint8_t *)malloc(FLT_BLK);
    if (!tmp) return -1;
    for (size_t b = 0; b < nb; b++) {
        uint8_t *p = buf + b * FLT_BLK;
        size_t L = n - b * FLT_BLK < FLT_BLK ? n - b * FLT_BLK : FLT_BLK;
        if (side[b] == FM_BCJ) bcj_x86(p, L, (uint32_t)(b * FLT_BLK), 0);
        else if (side[b] >= FM_TD) td_inv(p, L, FLT_STRIDE[side[b] - FM_TD], tmp);
    }
    free(tmp);
    return 0;
}
