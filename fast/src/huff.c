/* huff.c: length-limited canonical Huffman (build, nibble table headers, decode tables), growable buffer, literals section. */
#include <stdlib.h>
#include "hf.h"

int buf_put(buf_t *b, const void *src, size_t n) {
    if (b->cap - b->n < n) {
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
static int fs_cmp(const void *a, const void *b) {
    const fs_t *x = (const fs_t *)a, *y = (const fs_t *)b;
    if (x->f != y->f) return x->f < y->f ? -1 : 1;
    return (int)x->s - (int)y->s;
}

int huff_build(const uint32_t *freq, int nsym, int maxlen, uint8_t *lens) {
    fs_t it[HF_LIT_ALPHA];
    int n = 0;
    memset(lens, 0, (size_t)nsym);
    for (int s = 0; s < nsym; s++) if (freq[s]) { it[n].f = freq[s]; it[n].s = (uint16_t)s; n++; }
    if (n == 0) return 0;
    if (n == 1) { lens[it[0].s] = 1; return 1; }
    qsort(it, (size_t)n, sizeof it[0], fs_cmp);
    uint32_t w[2 * HF_LIT_ALPHA];
    uint16_t par[2 * HF_LIT_ALPHA];
    uint8_t dep[2 * HF_LIT_ALPHA];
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
    while (total > (1L << maxlen)) {
        cnt[maxlen]--;
        for (int l = maxlen - 1; l > 0; l--) if (cnt[l]) { cnt[l]--; cnt[l + 1] += 2; break; }
        total--;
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
    uint8_t nib[2 * HF_LIT_ALPHA + 8];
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

void huff_fill_seq(const uint8_t *lens, int nsym, int tlog, int single, hs_t *tab) {
    if (single >= 0) {
        tab[0].base = vcode_base((uint32_t)single); tab[0].clen = 0; tab[0].xbits = (uint8_t)vcode_xbits((uint32_t)single); tab[0].pad = 0;
        return;
    }
    uint16_t codes[HF_LIT_ALPHA];
    huff_codes(lens, nsym, codes);
    for (int s = 0; s < nsym; s++) {
        unsigned l = lens[s];
        if (!l) continue;
        for (unsigned i = codes[s]; i < (1u << tlog); i += 1u << l) {
            tab[i].base = vcode_base((uint32_t)s); tab[i].clen = (uint8_t)l; tab[i].xbits = (uint8_t)vcode_xbits((uint32_t)s); tab[i].pad = 0;
        }
    }
}

