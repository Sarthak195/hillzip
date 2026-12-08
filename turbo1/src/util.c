/* util.c: growable buffer, length-limited canonical Huffman (build, nibble table headers). */
#include <stdlib.h>
#include "th.h"

int buf_put(buf_t *b, const void *src, size_t n) {
    if (b->cap - b->n < n) {
        if (b->fixed) return -1;
        size_t cap = b->cap ? b->cap : 4096;
        while (cap - b->n < n) cap *= 2;
        uint8_t *p = (uint8_t *)realloc(b->p, cap);
        if (!p) return -1;
        b->p = p; b->cap = cap;
    }
    if (n) memcpy(b->p + b->n, src, n);
    b->n += n;
    return 0;
}
int buf_byte(buf_t *b, unsigned v) { uint8_t c = (uint8_t)v; return buf_put(b, &c, 1); }
int buf_varint(buf_t *b, uint32_t v) {
    uint8_t t[5]; int k = 0;
    while (v >= 128) { t[k++] = (uint8_t)(v | 128); v >>= 7; }
    t[k++] = (uint8_t)v;
    return buf_put(b, t, (size_t)k);
}

/* ---- code construction ---- */
typedef struct { uint32_t f; uint16_t s; } fs_t;
int huff_build(const uint32_t *freq, int nsym, int maxlen, uint8_t *lens) {
    fs_t it[TH_LIT_ALPHA];
    uint64_t key[TH_LIT_ALPHA];
    int n = 0;
    memset(lens, 0, (size_t)nsym);
    for (int s = 0; s < nsym; s++) if (freq[s]) key[n++] = (uint64_t)freq[s] << 8 | (uint64_t)s;
    if (n == 0) return 0;
    if (n == 1) { lens[key[0] & 255] = 1; return 1; }
    /* sort by (frequency, symbol): stable LSD radix sort on the frequency, 6 bits a pass (keys come in symbol order); no data-dependent
     * branches, unlike a comparison sort on fresh counts */
    {
        uint64_t tmp[TH_LIT_ALPHA], *src = key, *dst = tmp;
        uint64_t mx = 0;
        for (int i = 0; i < n; i++) mx |= key[i] >> 8;
        for (int sh = 8; sh < 64 && (mx >> (sh - 8)); sh += 6) {
            uint32_t cnt[64] = { 0 };
            for (int i = 0; i < n; i++) cnt[(src[i] >> sh) & 63]++;
            for (uint32_t b = 0, t = 0; b < 64; b++) { const uint32_t c = cnt[b]; cnt[b] = t; t += c; }
            for (int i = 0; i < n; i++) dst[cnt[(src[i] >> sh) & 63]++] = src[i];
            uint64_t *const x = src; src = dst; dst = x;
        }
        for (int i = 0; i < n; i++) { it[i].f = (uint32_t)(src[i] >> 8); it[i].s = (uint16_t)(src[i] & 255); }
    }
    uint32_t w[2 * TH_LIT_ALPHA];
    uint16_t par[2 * TH_LIT_ALPHA];
    uint8_t dep[2 * TH_LIT_ALPHA];
    for (int i = 0; i < n; i++) w[i] = it[i].f;
    int li = 0, ii = n, ni = n;
    for (int k = 0; k < n - 1; k++) {
        uint32_t sum = 0;
        for (int t = 0; t < 2; t++) {
            int idx;
            if (li < n && (ii >= ni || w[li] <= w[ii])) idx = li++; else idx = ii++;
            par[idx] = (uint16_t)ni; sum += w[idx];
        }
        w[ni++] = sum;
    }
    dep[2 * n - 2] = 0;
    for (int i = 2 * n - 3; i >= 0; i--) dep[i] = (uint8_t)(dep[par[i]] + 1);
    int cnt[32] = { 0 };
    for (int i = 0; i < n; i++) cnt[dep[i] > maxlen ? maxlen : dep[i]]++;
    long total = 0;
    for (int l = 1; l <= maxlen; l++) total += (long)cnt[l] << (maxlen - l);
    /* Over the limit: each step takes a leaf off the deepest level and splits the deepest leaf above it (total - 1, leaves kept).
     * While that leaf sits one level up, a run of steps is one move of k leaves down a level. */
    for (long ex = total - (1L << maxlen); ex > 0;) {
        int l = maxlen - 1;
        while (l > 1 && !cnt[l]) l--;
        if (l == maxlen - 1) { const long k = cnt[l] < ex ? cnt[l] : ex; cnt[l] -= (int)k; cnt[maxlen] += (int)k; ex -= k; }
        else { cnt[maxlen]--; cnt[l]--; cnt[l + 1] += 2; ex--; }
    }
    int idx = 0;
    for (int l = maxlen; l >= 1; l--) for (int c = 0; c < cnt[l]; c++) lens[it[idx++].s] = (uint8_t)l;
    return n;
}

static inline unsigned bitrev16(unsigned v) {
    v = ((v & 0xAAAAu) >> 1) | ((v & 0x5555u) << 1);
    v = ((v & 0xCCCCu) >> 2) | ((v & 0x3333u) << 2);
    v = ((v & 0xF0F0u) >> 4) | ((v & 0x0F0Fu) << 4);
    return ((v & 0xFF00u) >> 8) | ((v & 0x00FFu) << 8);
}

void huff_codes(const uint8_t *lens, int nsym, uint16_t *codes) {
    unsigned cnt[16] = { 0 }, next[16];
    for (int s = 0; s < nsym; s++) cnt[lens[s]]++;
    cnt[0] = 0;
    unsigned code = 0;
    for (int l = 1; l < 16; l++) { code = (code + cnt[l - 1]) << 1; next[l] = code; }
    for (int s = 0; s < nsym; s++) {
        unsigned l = lens[s];
        if (!l) { codes[s] = 0; continue; }
        codes[s] = (uint16_t)(bitrev16(next[l]++) >> (16 - l)); /* canonical code, bit-reversed for an LSB-first reader */
    }
}

/* ---- table headers: nibbles; 0..11 length, 12 zero run (+2), 13 repeat previous (+2), 14 single symbol (2 nibbles) ---- */
int huff_write_lens(buf_t *b, const uint8_t *lens, int nsym) {
    uint8_t nib[2 * TH_LIT_ALPHA + 8];
    int k = 0, used = 0, last = 0;
    for (int i = 0; i < nsym; i++) if (lens[i]) { used++; last = i; }
    if (used == 1) { nib[k++] = 14; nib[k++] = (uint8_t)(last & 15); nib[k++] = (uint8_t)(last >> 4); }
    else {
        for (int i = 0; i < nsym;) {
            int run = 1;
            while (i + run < nsym && lens[i + run] == lens[i]) run++;
            if (lens[i] == 0) {
                if (run >= 2) { if (run > 17) run = 17; nib[k++] = 12; nib[k++] = (uint8_t)(run - 2); i += run; }
                else { nib[k++] = 0; i++; }
            } else {
                nib[k++] = lens[i]; i++; run--;
                while (run >= 2) { int t = run > 17 ? 17 : run; nib[k++] = 13; nib[k++] = (uint8_t)(t - 2); run -= t; i += t; }
            }
        }
    }
    if (k & 1) nib[k++] = 0;
    for (int i = 0; i < k; i += 2) if (buf_byte(b, nib[i] | (nib[i + 1] << 4))) return -1;
    return 0;
}

int huff_read_lens(const uint8_t **pp, const uint8_t *end, uint8_t *lens, int nsym, int maxlen, int *single, int *tlog) {
    const uint8_t *p = *pp;
    size_t avail = (size_t)(end - p) * 2, nib = 0;
#define GETN(v) do { if (nib >= avail) return -1; v = (p[nib >> 1] >> ((nib & 1) * 4)) & 15; nib++; } while (0)
    memset(lens, 0, (size_t)nsym);
    *single = -1; *tlog = 0;
    unsigned v;
    GETN(v);
    if (v == 14) {
        unsigned lo, hi;
        GETN(lo); GETN(hi);
        if ((int)(lo | hi << 4) >= nsym) return -1;
        *single = (int)(lo | hi << 4);
    } else {
        int i = 0, prev = 0, first = 1;
        while (i < nsym) {
            if (!first) GETN(v);
            first = 0;
            if ((int)v <= maxlen) { lens[i++] = (uint8_t)v; prev = (int)v; }
            else if (v == 12 || v == 13) {
                unsigned t;
                GETN(t); t += 2;
                if (i + (int)t > nsym) return -1;
                memset(lens + i, v == 12 ? 0 : prev, t);
                if (v == 12) prev = 0;
                i += (int)t;
            } else return -1;
        }
        unsigned cnt[16] = { 0 };
        int maxl = 0, used = 0;
        for (int s = 0; s < nsym; s++) { cnt[lens[s]]++; if (lens[s]) { used++; if (lens[s] > maxl) maxl = lens[s]; } }
        if (used < 2) return -1;
        uint64_t sum = 0;
        for (int l = 1; l <= maxl; l++) sum += (uint64_t)cnt[l] << (maxl - l);
        if (sum != (1ull << maxl)) return -1; /* must be a complete prefix code */
        *tlog = maxl;
    }
    *pp = p + (nib + 1) / 2;
    return 0;
#undef GETN
}

int buf_reserve(buf_t *b, size_t extra) {
    if (b->cap - b->n < extra) {
        if (b->fixed) return -1;
        size_t cap = b->cap ? b->cap : 4096;
        while (cap - b->n < extra) cap *= 2;
        uint8_t *p = (uint8_t *)realloc(b->p, cap);
        if (!p) return -1;
        b->p = p; b->cap = cap;
    }
    return 0;
}
