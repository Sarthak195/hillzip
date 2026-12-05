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

void huff_codes(const uint8_t *lens, int nsym, uint16_t *codes) {
    unsigned cnt[16] = { 0 }, next[16];
    for (int s = 0; s < nsym; s++) cnt[lens[s]]++;
    cnt[0] = 0;
    unsigned code = 0;
    for (int l = 1; l < 16; l++) { code = (code + cnt[l - 1]) << 1; next[l] = code; }
    for (int s = 0; s < nsym; s++) {
        unsigned l = lens[s], c = 0;
        if (!l) { codes[s] = 0; continue; }
        unsigned v = next[l]++;
        for (unsigned i = 0; i < l; i++) { c = (c << 1) | (v & 1); v >>= 1; }
        codes[s] = (uint16_t)c;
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

void huff_fill_lit(const uint8_t *lens, int nsym, int tlog, int single, hl_t *tab) {
    if (single >= 0) { tab[0].sym = (uint8_t)single; tab[0].len = 0; return; }
    uint16_t codes[HF_LIT_ALPHA];
    huff_codes(lens, nsym, codes);
    for (int s = 0; s < nsym; s++) {
        unsigned l = lens[s];
        if (!l) continue;
        for (unsigned i = codes[s]; i < (1u << tlog); i += 1u << l) { tab[i].sym = (uint8_t)s; tab[i].len = (uint8_t)l; }
    }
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

/* ---- literals section ---- */
typedef struct { uint64_t bits; int nb; buf_t *b; } bw_t;
static inline int bw_put(bw_t *w, uint32_t v, int n) {
    w->bits |= (uint64_t)v << w->nb; w->nb += n;
    if (w->nb >= 32) {
        uint32_t x = (uint32_t)w->bits;
        if (buf_put(w->b, &x, 4)) return -1;
        w->bits >>= 32; w->nb -= 32;
    }
    return 0;
}
static inline int bw_flush(bw_t *w) {
    while (w->nb > 0) { if (buf_byte(w->b, (unsigned)(w->bits & 255))) return -1; w->bits >>= 8; w->nb -= 8; }
    w->nb = 0; w->bits = 0;
    return 0;
}

int lits_encode(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode) {
    *mode = LM_RAW;
    if (n == 0) return 0;
    uint32_t freq[HF_LIT_ALPHA] = { 0 };
    for (uint32_t i = 0; i < n; i++) freq[lit[i]]++;
    if (freq[lit[0]] == n) { *mode = LM_RLE; return buf_byte(out, lit[0]); }
    if (n >= 16) {
        uint8_t lens[HF_LIT_ALPHA];
        uint16_t codes[HF_LIT_ALPHA];
        huff_build(freq, HF_LIT_ALPHA, HF_LIT_MAXLEN, lens);
        huff_codes(lens, HF_LIT_ALPHA, codes);
        uint64_t bits = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) bits += (uint64_t)freq[s] * lens[s];
        if (bits / 8 + 140 < n) { /* cheap estimate before building the real thing */
            buf_t t = { 0, 0, 0 }, streams[4] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
            int rc = huff_write_lens(&t, lens, HF_LIT_ALPHA);
            uint32_t seg = (n + 3) / 4;
            for (int i = 0; i < 4 && !rc; i++) {
                uint32_t a = i * seg, e = i == 3 ? n : (i + 1) * seg;
                bw_t w = { 0, 0, &streams[i] };
                for (uint32_t k = a; k < e && !rc; k++) rc = bw_put(&w, codes[lit[k]], lens[lit[k]]);
                if (!rc) rc = bw_flush(&w);
            }
            size_t total = t.n + 20;
            if (!rc) for (int i = 0; i < 4; i++) total += streams[i].n;
            if (!rc && total < n) {
                *mode = LM_HUFF;
                rc = buf_put(out, t.p, t.n);
                for (int i = 0; i < 4 && !rc; i++) rc = buf_varint(out, (uint32_t)streams[i].n);
                for (int i = 0; i < 4 && !rc; i++) rc = buf_put(out, streams[i].p, streams[i].n);
            }
            free(t.p);
            for (int i = 0; i < 4; i++) free(streams[i].p);
            if (rc) return -1;
            if (*mode == LM_HUFF) return 0;
        }
    }
    return buf_put(out, lit, n);
}

int lits_decode(const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t n, uint8_t *dst, const uint8_t **litp) {
    const uint8_t *p = *pp;
    if (mode == LM_RAW) {
        if ((size_t)(end - p) < n) return -1;
        *litp = p; *pp = p + n;
        return 0;
    }
    if (mode == LM_RLE) {
        if (p >= end || n == 0) return -1;
        memset(dst, *p, n); *litp = dst; *pp = p + 1;
        return 0;
    }
    if (mode != LM_HUFF || n < 16) return -1;
    uint8_t lens[HF_LIT_ALPHA];
    int single, tlog;
    if (huff_read_lens(&p, end, lens, HF_LIT_ALPHA, HF_LIT_MAXLEN, &single, &tlog)) return -1;
    hl_t tab[1 << HF_LIT_MAXLEN];
    huff_fill_lit(lens, HF_LIT_ALPHA, tlog, single, tab);
    uint32_t sz[4];
    for (int i = 0; i < 4; i++) if (get_varint(&p, end, &sz[i])) return -1;
    if ((uint64_t)sz[0] + sz[1] + sz[2] + sz[3] > (uint64_t)(end - p)) return -1;
    uint32_t seg = (n + 3) / 4, cnt[4] = { seg, seg, seg, n - 3 * seg };
    br_t b0, b1, b2, b3;
    br_init(&b0, p, sz[0]); p += sz[0];
    br_init(&b1, p, sz[1]); p += sz[1];
    br_init(&b2, p, sz[2]); p += sz[2];
    br_init(&b3, p, sz[3]); p += sz[3];
    uint8_t *o0 = dst, *o1 = dst + seg, *o2 = dst + 2 * seg, *o3 = dst + 3 * seg;
    const uint32_t mask = (1u << tlog) - 1;
#define SYM(b, o) do { hl_t e = tab[(b).bits & mask]; *(o)++ = e.sym; (b).bits >>= e.len; (b).nb -= e.len; } while (0)
#define SYM5(b, o) do { br_refill(&(b)); SYM(b, o); SYM(b, o); SYM(b, o); SYM(b, o); SYM(b, o); } while (0)
    uint32_t iters = cnt[3] / 5;
    for (uint32_t it = 0; it < iters; it++) { SYM5(b0, o0); SYM5(b1, o1); SYM5(b2, o2); SYM5(b3, o3); }
    for (uint32_t k = iters * 5; k < cnt[0]; k++) { br_refill(&b0); SYM(b0, o0); }
    for (uint32_t k = iters * 5; k < cnt[1]; k++) { br_refill(&b1); SYM(b1, o1); }
    for (uint32_t k = iters * 5; k < cnt[2]; k++) { br_refill(&b2); SYM(b2, o2); }
    for (uint32_t k = iters * 5; k < cnt[3]; k++) { br_refill(&b3); SYM(b3, o3); }
#undef SYM5
#undef SYM
    if (br_overrun(&b0) || br_overrun(&b1) || br_overrun(&b2) || br_overrun(&b3)) return -1;
    *litp = dst; *pp = p;
    return 0;
}
