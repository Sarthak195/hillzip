/* wrt.c: word-level transform for text.
 * Words are runs of ASCII letters, in three case forms (lower, Capitalized, UPPER) that share one dictionary
 * entry; other case patterns and overlong runs stay literal. The most useful words (by a gain estimate) become
 * short codes built from byte values the input does not use, so no escape is needed and any input is safe:
 * with too few unused values the transform is simply off. A code is a lead byte of tier 1 (the lead byte is the
 * whole code), tier 2 (lead + 1 byte) or tier 3 (lead + 2 bytes). Flag bytes CAP and UP precede a code to give
 * the case form. With "elide" every dictionary word has a default follower string, an entry of a small table of
 * strings of 1 to 3 non-letter bytes (a space, a comma and a space, a closing angle bracket, ...). The code includes
 * that default; a marker byte after the code names another table entry instead, and a NOSP byte says that none of
 * them follows. The dictionary (lowercase words in rank order, each followed by a byte that is the index of its
 * default follower, a space for index 0) is stored as the head of the transformed buffer, so the LZ coder compresses
 * it too.
 * Side description (little endian): u8 flags (bit 0 elide), u32 tlen, u32 dictlen, u32 nwords, u8 k1 k2 k3,
 * u8 cap up nosp, u8 nfs and per follower string (len 1..3, bytes, marker byte), then the
 * k1 + k2 + k3 lead bytes (tier 1 first). */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "wrt.h"
#include "hz.h"

#define W_MAXLEN 40
#define W_MINFREE 12
#define W_HDR 19

static inline int is_up(unsigned c) { return c - 'A' < 26u; }
static inline int is_lo(unsigned c) { return c - 'a' < 26u; }
static inline int is_let(unsigned c) { return (c | 32) - 'a' < 26u || c >= 128; } /* bytes of UTF-8 and Latin-1 letters count as letters, without a case */
static inline unsigned lower(unsigned c) { return is_up(c) ? c | 32 : c; }

/* case form of the letter run s[0..l): 0 lower (no ASCII capital), 1 Capitalized (an ASCII capital first, none after),
 * 2 UPPER (two or more ASCII capitals and no ASCII small letter), -1 other */
static inline int word_form(const uint8_t *s, size_t l) {
    size_t nu = 0, nl = 0;
    for (size_t i = 0; i < l; i++) { nu += (size_t)is_up(s[i]); nl += (size_t)is_lo(s[i]); }
    if (!nu) return 0;
    if (nu == 1 && is_up(s[0])) return 1;
    return !nl && nu >= 2 ? 2 : -1;
}

static inline uint32_t word_hash(const uint8_t *s, size_t l) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < l; i++) h = (h ^ lower(s[i])) * 16777619u;
    return h;
}

typedef struct { uint32_t off, cnt; int32_t rank; uint8_t len, def; } went; /* def: default follower string (encoder) */
typedef struct { went *e; size_t n, cap; int32_t *tab; size_t tsz; const uint8_t *in; double total; } wdict;

static int wd_find(wdict *d, const uint8_t *s, size_t l, int create, uint32_t pos) {
    uint32_t h = word_hash(s, l);
    size_t m = d->tsz - 1, i = h & m;
    for (;;) {
        int32_t k = d->tab[i];
        if (k < 0) break;
        went *w = &d->e[k];
        if (w->len == l) {
            const uint8_t *t = d->in + w->off;
            size_t j = 0;
            while (j < l && lower(t[j]) == lower(s[j])) j++;
            if (j == l) return k;
        }
        i = (i + 1) & m;
    }
    if (!create) return -1;
    if (d->n == d->cap) {
        size_t nc = d->cap ? d->cap * 2 : 1024;
        went *ne = (went *)realloc(d->e, nc * sizeof *ne);
        if (!ne) return -2;
        d->e = ne; d->cap = nc;
    }
    if ((d->n + 1) * 2 > d->tsz) {
        size_t nt = d->tsz * 2;
        int32_t *tb = (int32_t *)malloc(nt * sizeof *tb);
        if (!tb) return -2;
        for (size_t j = 0; j < nt; j++) tb[j] = -1;
        for (size_t k = 0; k < d->n; k++) {
            const went *w = &d->e[k];
            size_t j = word_hash(d->in + w->off, w->len) & (nt - 1);
            while (tb[j] >= 0) j = (j + 1) & (nt - 1);
            tb[j] = (int32_t)k;
        }
        free(d->tab); d->tab = tb; d->tsz = nt;
        m = nt - 1; i = h & m;
        while (d->tab[i] >= 0) i = (i + 1) & m;
    }
    went *w = &d->e[d->n];
    w->off = pos; w->len = (uint8_t)l; w->cnt = 0; w->rank = -1; w->def = 0;
    d->tab[i] = (int32_t)d->n;
    return (int)d->n++;
}

typedef struct { uint32_t cnt, off, idx; } wsk;
static int wsk_cmp(const void *x, const void *y) {
    const wsk *p = (const wsk *)x, *q = (const wsk *)y;
    if (p->cnt != q->cnt) return p->cnt < q->cnt ? 1 : -1;
    return p->off < q->off ? -1 : p->off > q->off;
}

/* ---- decoder ---- */
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

enum { C_LIT = 0, C_CAP = 1, C_UP = 2, C_NOSP = 3, C_T1 = 4, C_T2 = 5, C_T3 = 6, C_FOL = 7 };
#define W_NFS 16 /* follower strings, including the implicit one */

typedef struct {
    uint8_t cls[256], idx[256];
    uint8_t lead[256];
    unsigned elide, k1, k2, k3, cap, up, nosp;
    unsigned nfs, fl[W_NFS];
    uint8_t fstr[W_NFS][3], fmark[W_NFS];
} wplan;

static int plan_from_side(wplan *pl, const uint8_t *side, size_t side_n) {
    if (side_n < W_HDR + 1) return -1;
    pl->elide = side[0] & 1;
    pl->k1 = side[13]; pl->k2 = side[14]; pl->k3 = side[15];
    pl->cap = side[16]; pl->up = side[17]; pl->nosp = side[18];
    memset(pl->cls, C_LIT, sizeof pl->cls); memset(pl->idx, 0, sizeof pl->idx);
    pl->cls[pl->cap] = C_CAP; pl->cls[pl->up] = C_UP; pl->cls[pl->nosp] = C_NOSP;
    size_t o = W_HDR;
    pl->nfs = side[o++];
    if (pl->nfs > W_NFS || (pl->elide && pl->nfs == 0)) return -1;
    for (unsigned f = 0; f < pl->nfs; f++) {
        if (side_n - o < 1) return -1;
        unsigned l = side[o++];
        if (l < 1 || l > 3 || side_n - o < l + 1u) return -1;
        memcpy(pl->fstr[f], side + o, l); pl->fl[f] = l; o += l;
        unsigned m = side[o++];
        if (pl->cls[m] != C_LIT) return -1;
        pl->cls[m] = C_FOL; pl->idx[m] = (uint8_t)f; pl->fmark[f] = (uint8_t)m;
    }
    size_t nl = (size_t)pl->k1 + pl->k2 + pl->k3;
    if (nl > 256 || side_n != o + nl) return -1;
    memcpy(pl->lead, side + o, nl);
    for (size_t i = 0; i < nl; i++) {
        unsigned b = side[o + i];
        if (pl->cls[b] != C_LIT) return -1; /* a byte value used twice */
        if (i < pl->k1) { pl->cls[b] = C_T1; pl->idx[b] = (uint8_t)i; }
        else if (i < pl->k1 + pl->k2) { pl->cls[b] = C_T2; pl->idx[b] = (uint8_t)(i - pl->k1); }
        else { pl->cls[b] = C_T3; pl->idx[b] = (uint8_t)(i - pl->k1 - pl->k2); }
    }
    return 0;
}

size_t wrt_side_tlen(const uint8_t *side, size_t side_n) { return side_n < W_HDR + 1 ? 0 : rd32(side + 1); }

typedef struct { uint32_t off; uint16_t def; uint8_t len; } wdent; /* def: follower index (0..255), or 256 for none (no elide) */

int wrt_decode(const uint8_t *t, size_t tn, const uint8_t *side, size_t side_n, uint8_t *out, size_t on) {
    wplan pl;
    if (plan_from_side(&pl, side, side_n) < 0 || rd32(side + 1) != tn) return -1;
    size_t dl = rd32(side + 5), nw = rd32(side + 9);
    if (dl > tn || nw > dl) return -1;
    wdent *we = (wdent *)malloc((nw ? nw : 1) * sizeof *we);
    if (!we) return -1;
    int rc = -1;
    size_t p = 0;
    for (size_t k = 0; k < nw; k++) {
        size_t s = p;
        while (p < dl && is_let(t[p])) p++;
        if (p >= dl || p - s > 255) goto done;
        we[k].off = (uint32_t)s; we[k].len = (uint8_t)(p - s);
        we[k].def = pl.elide ? (t[p] == ' ' ? 0 : t[p]) : 256; /* the byte after the letters ends the entry and gives the default follower */
        p++;
    }
    if (p != dl) goto done;
    {
        size_t i = dl, o = 0;
        unsigned flag = 0;
        /* fast loop: while 16 input bytes and 48 output bytes are left, a word is copied as a fixed 32 byte block (the bytes
         * past its end are overwritten by what follows) and its follower as a 4 byte block; the dictionary words are in
         * bounds because 32 bytes follow the dictionary. A word longer than 32 bytes and the end of either buffer go to the
         * careful loop below. */
        if (tn - dl >= 32) {
            uint32_t rbase[256]; uint32_t fs32[257]; uint16_t ov[256]; uint8_t flen[257];
            for (unsigned b = 0; b < 256; b++) {
                unsigned c = pl.cls[b], x = pl.idx[b];
                rbase[b] = c == C_T1 ? x : c == C_T2 ? pl.k1 + (x << 8) : c == C_T3 ? pl.k1 + (pl.k2 << 8) + (x << 16) : 0;
                ov[b] = !pl.elide ? 0 : c == C_NOSP ? 257 : c == C_FOL ? (uint16_t)(x + 1) : 0;
            }
            for (unsigned f = 0; f < 257; f++) {
                if (f < pl.nfs) { uint8_t q[4] = { 0, 0, 0, 0 }; memcpy(q, pl.fstr[f], pl.fl[f]); memcpy(&fs32[f], q, 4); flen[f] = (uint8_t)pl.fl[f]; }
                else { fs32[f] = 0; flen[f] = f == 256 ? 0 : 255; }
            }
            const uint8_t *cls = pl.cls;
            for (;;) {
                if (tn - i < 16 || on - o < 48) break;
                size_t i0 = i;
                unsigned b = t[i++], c = cls[b];
                if (c == C_LIT) { out[o++] = (uint8_t)b; continue; }
                unsigned fl = 0;
                if (c < C_T1) {
                    if (c != C_CAP && c != C_UP) goto done; /* a lone NOSP or FOL marker */
                    fl = c; b = t[i++]; c = cls[b];
                    if (c < C_T1 || c > C_T3) goto done; /* a flag must precede a word code */
                } else if (c > C_T3) goto done;
                unsigned nb = c - C_T1;
                size_t rank = rbase[b] + (((unsigned)t[i] << 8 | t[i + 1]) >> (8 * (2 - nb)));
                i += nb;
                if (rank >= nw) goto done;
                const wdent *e = &we[rank];
                size_t l = e->len;
                if (l > 32) { i = i0; break; }
                const uint8_t *w = t + e->off;
                memcpy(out + o, w, 16); memcpy(out + o + 16, w + 16, 16);
                if (fl) {
                    if (fl == C_UP) { for (size_t j = 0; j < l; j++) out[o + j] = (uint8_t)(is_lo(w[j]) ? w[j] - 32 : w[j]); }
                    else out[o] = (uint8_t)(is_lo(w[0]) ? w[0] - 32 : w[0]);
                }
                o += l;
                unsigned f = e->def, v = ov[t[i]];
                if (v) { i++; f = v - 1; }
                if (flen[f] > 3) goto done;
                memcpy(out + o, &fs32[f], 4); o += flen[f];
            }
        }
        while (i < tn) {
            unsigned b = t[i++], c = pl.cls[b];
            if (c == C_LIT) {
                if (flag || o >= on) goto done;
                out[o++] = (uint8_t)b;
                continue;
            }
            if (c == C_CAP || c == C_UP) {
                if (flag) goto done;
                flag = c;
                continue;
            }
            if (c == C_NOSP || c == C_FOL) goto done;
            size_t rank;
            if (c == C_T1) rank = pl.idx[b];
            else if (c == C_T2) {
                if (i >= tn) goto done;
                rank = (size_t)pl.k1 + ((size_t)pl.idx[b] << 8) + t[i++];
            } else {
                if (tn - i < 2) goto done;
                rank = (size_t)pl.k1 + ((size_t)pl.k2 << 8) + ((size_t)pl.idx[b] << 16) + ((size_t)t[i] << 8) + t[i + 1];
                i += 2;
            }
            if (rank >= nw) goto done;
            size_t l = we[rank].len;
            if (on - o < l) goto done;
            const uint8_t *w = t + we[rank].off;
            if (flag == C_UP) {
                for (size_t j = 0; j < l; j++) out[o + j] = (uint8_t)(is_lo(w[j]) ? w[j] - 32 : w[j]);
            } else {
                memcpy(out + o, w, l);
                if (flag == C_CAP && l && is_lo(w[0])) out[o] = (uint8_t)(w[0] - 32);
            }
            o += l; flag = 0;
            if (pl.elide) {
                int f = we[rank].def;
                if (i < tn) {
                    unsigned nb = t[i], nc = pl.cls[nb];
                    if (nc == C_NOSP) { i++; f = -1; }
                    else if (nc == C_FOL) { i++; f = pl.idx[nb]; }
                }
                if (f >= 0) {
                    if ((unsigned)f >= pl.nfs || on - o < pl.fl[f]) goto done;
                    memcpy(out + o, pl.fstr[f], pl.fl[f]); o += pl.fl[f];
                }
            }
        }
        rc = (o == on && !flag) ? 0 : -1;
    }
done:
    free(we);
    return rc;
}

/* ---- encoder ---- */
static inline void put_code(uint8_t *o, size_t *k, const wplan *pl, size_t r) {
    size_t q = *k;
    if (r < pl->k1) o[q++] = pl->lead[r];
    else if (r < pl->k1 + ((size_t)pl->k2 << 8)) {
        size_t x = r - pl->k1;
        o[q++] = pl->lead[pl->k1 + (x >> 8)]; o[q++] = (uint8_t)x;
    } else {
        size_t x = r - pl->k1 - ((size_t)pl->k2 << 8);
        o[q++] = pl->lead[pl->k1 + pl->k2 + (x >> 16)]; o[q++] = (uint8_t)(x >> 8); o[q++] = (uint8_t)x;
    }
    *k = q;
}

/* Transform in[a..b) into o (capacity cap). Words with rank < nsel are coded. Returns the length, or (size_t)-1 on overflow. */
static size_t wrt_emit(wdict *d, const wplan *pl, size_t nsel, const uint8_t *in, size_t a, size_t b, uint8_t *o, size_t cap) {
    size_t q = 0, i = a;
    while (i < b) {
        if (q + 8 > cap) return (size_t)-1;
        unsigned c = in[i];
        if (!is_let(c)) { o[q++] = (uint8_t)c; i++; continue; }
        size_t j = i + 1;
        while (j < b && is_let(in[j])) j++;
        size_t l = j - i;
        int f = l <= W_MAXLEN ? word_form(in + i, l) : -1;
        int k = f >= 0 ? wd_find(d, in + i, l, 0, 0) : -1;
        if (k < 0 || d->e[k].rank < 0 || (size_t)d->e[k].rank >= nsel) {
            if (q + l + 8 > cap) return (size_t)-1;
            memcpy(o + q, in + i, l); q += l; i = j;
            continue;
        }
        if (f == 1) o[q++] = (uint8_t)pl->cap;
        else if (f == 2) o[q++] = (uint8_t)pl->up;
        put_code(o, &q, pl, (size_t)d->e[k].rank);
        i = j;
        if (pl->elide) {
            int bf = -1; size_t bl = 0;
            for (unsigned f = 0; f < pl->nfs; f++)
                if (pl->fl[f] > bl && i + pl->fl[f] <= b && memcmp(in + i, pl->fstr[f], pl->fl[f]) == 0) { bf = (int)f; bl = pl->fl[f]; }
            if (bf < 0) o[q++] = (uint8_t)pl->nosp;
            else { if ((unsigned)bf != d->e[k].def) o[q++] = pl->fmark[bf]; i += bl; }
        }
    }
    return q;
}

static size_t trial_size(const uint8_t *s, size_t n) {
    hz_params p = hz_params_default();
    p.chain_depth = 4; p.nice_len = 24; p.hash_bits = 16;
    uint8_t *o; size_t on;
    if (lz_compress(s, n, &p, &o, &on) < 0) return (size_t)-1;
    free(o);
    return on;
}

/* Gain model, in bits: a coded word costs about log2(total / count) bits (more in the higher tiers, whose payload
 * bytes are slower to learn), a spelled word about W_BC bits per letter, and a dictionary byte W_DB bits. */
#define W_BC 6.0
#define W_DB 3.4
static const double W_TIERPEN[3] = { 0.0, 2.0, 24.0 };
static inline double word_gain(const went *w, double total, int tier) {
    return (double)w->cnt * (w->len * W_BC - log2(total / (double)w->cnt) - W_TIERPEN[tier]) - W_DB * (w->len + 1.0);
}
#define W_SAMPLE ((size_t)2 << 20)

/* entries worth a dictionary slot (positive gain even with the shortest code), in rank order; ranks are assigned */
static size_t build_order(wdict *d, const uint32_t *all, uint32_t *ord) {
    size_t ne = 0;
    for (size_t k = 0; k < d->n; k++) d->e[k].rank = -1;
    for (size_t k = 0; k < d->n; k++) {
        const went *w = &d->e[all[k]];
        if (w->cnt < 2) break;
        if (word_gain(w, d->total, 0) <= 0) continue;
        d->e[all[k]].rank = (int32_t)ne;
        ord[ne++] = all[k];
    }
    return ne;
}

/* choose tier sizes and the number of words; returns the estimated gain */
static double choose_plan(const went *ent, double total, const uint32_t *ord, size_t ne, unsigned nfree, unsigned *pk, size_t *pn) {
    double *P[3]; size_t z[3];
    for (int j = 0; j < 3; j++) { P[j] = (double *)malloc((ne + 1) * sizeof(double)); if (!P[j]) { for (int t = 0; t < j; t++) free(P[t]); return -1; } }
    for (int j = 0; j < 3; j++) {
        P[j][0] = 0; z[j] = 0;
        for (size_t i = 0; i < ne; i++) {
            const went *w = &ent[ord[i]];
            double M = word_gain(w, total, j);
            P[j][i + 1] = P[j][i] + M;
            if (P[j][i + 1] > P[j][z[j]]) z[j] = i + 1; /* z: where the prefix gain peaks */
        }
    }
    double best = 0; unsigned bk[3] = { 0, 0, 0 };
    for (unsigned k3 = 0; k3 <= nfree && k3 <= 12; k3++) {
        for (unsigned k2 = 0; k2 + k3 <= nfree; k2++) {
            unsigned k1 = nfree - k3 - k2;
            double g = 0; size_t lo = 0;
            size_t hi[3] = { k1, (size_t)k2 << 8, (size_t)k3 << 16 };
            for (int j = 0; j < 3; j++) {
                size_t h = lo + hi[j];
                size_t e = h < z[j] ? h : z[j];
                if (e > ne) e = ne;
                if (e > lo) g += P[j][e] - P[j][lo];
                lo = h;
                if (lo >= ne) break;
            }
            if (g > best) { best = g; bk[0] = k1; bk[1] = k2; bk[2] = k3; }
        }
    }
    /* the number of words the best plan covers */
    size_t lo = 0, N = 0;
    size_t hi[3] = { bk[0], (size_t)bk[1] << 8, (size_t)bk[2] << 16 };
    for (int j = 0; j < 3; j++) {
        size_t h = lo + hi[j];
        size_t e = h < z[j] ? h : z[j];
        if (e > ne) e = ne;
        if (e > lo) N = e;
        lo = h;
    }
    for (int j = 0; j < 3; j++) free(P[j]);
    pk[0] = bk[0]; pk[1] = bk[1]; pk[2] = bk[2];
    *pn = N;
    return best;
}


/* ---- follower table ---- */
#define FK_BITS 16
typedef struct { uint32_t key[1 << FK_BITS], cnt[1 << FK_BITS]; size_t n; } fkstats;

/* key: length (1..3) in the top byte, the bytes below: the start of the non-letter run after a word */
static inline uint32_t fk_key(const uint8_t *p, size_t avail) {
    uint32_t k = 0; unsigned l = 0;
    while (l < 3 && l < avail && !is_let(p[l])) { k |= (uint32_t)p[l] << (8 * l); l++; }
    return l ? (uint32_t)l << 24 | k : 0;
}

static void fk_add(fkstats *s, uint32_t key) {
    if (!key) return;
    size_t i = (key * 2654435761u) >> (32 - FK_BITS);
    for (;;) {
        if (s->key[i] == key) { s->cnt[i]++; return; }
        if (!s->key[i]) break;
        i = (i + 1) & ((1u << FK_BITS) - 1);
    }
    if (s->n >= (1u << FK_BITS) / 2) return;
    s->key[i] = key; s->cnt[i] = 1; s->n++;
}

typedef struct { uint32_t key, cnt; } fkent;
static int fkent_cmp(const void *x, const void *y) {
    const fkent *p = (const fkent *)x, *q = (const fkent *)y;
    if (p->cnt != q->cnt) return p->cnt < q->cnt ? 1 : -1;
    return p->key < q->key ? -1 : p->key > q->key;
}

static inline int fk_prefix(uint32_t c, uint32_t k) { /* is string c a prefix of key k */
    unsigned lc = c >> 24, lk = k >> 24;
    if (lc > lk) return 0;
    uint32_t m = lc == 3 ? 0xFFFFFFu : (1u << (8 * lc)) - 1;
    return (c & m) == (k & m);
}

/* Greedy choice of up to maxn follower strings: each round adds the string that takes the most bytes out of
 * the literal stream (string 0 also saves the NOSP byte every other occurrence would need).
 * Returns the number chosen; the strings are written to pl. */
static unsigned choose_followers(const fkstats *st, double total, unsigned maxn, wplan *pl) {
    enum { TOPK = 512 };
    fkent *top = (fkent *)malloc(st->n * sizeof *top + sizeof *top);
    if (!top) return 0;
    size_t nt = 0;
    for (size_t i = 0; i < (1u << FK_BITS); i++) if (st->key[i]) { top[nt].key = st->key[i]; top[nt].cnt = st->cnt[i]; nt++; }
    qsort(top, nt, sizeof *top, fkent_cmp);
    if (nt > TOPK) nt = TOPK;
    uint32_t cand[TOPK * 3]; size_t nc = 0;
    for (size_t i = 0; i < nt; i++)
        for (unsigned l = 1; l <= (top[i].key >> 24); l++) {
            uint32_t c = (uint32_t)l << 24 | (top[i].key & (l == 3 ? 0xFFFFFFu : (1u << (8 * l)) - 1));
            size_t j = 0;
            while (j < nc && cand[j] != c) j++;
            if (j == nc) cand[nc++] = c;
        }
    unsigned cur[TOPK] = { 0 }, n = 0;
    while (n < maxn) {
        double bg = 0; size_t bi = nc;
        for (size_t c = 0; c < nc; c++) {
            unsigned lc = cand[c] >> 24;
            double g = 0;
            for (size_t k = 0; k < nt; k++)
                if (fk_prefix(cand[c], top[k].key) && lc > cur[k]) g += (double)top[k].cnt * (double)(lc - cur[k] + (n == 0 ? 1 : 0));
            if (g > bg) { bg = g; bi = c; }
        }
        if (bi == nc || bg < total * 0.002) break;
        unsigned lc = cand[bi] >> 24;
        pl->fl[n] = lc;
        for (unsigned j = 0; j < lc; j++) pl->fstr[n][j] = (uint8_t)(cand[bi] >> (8 * j));
        for (size_t k = 0; k < nt; k++) if (fk_prefix(cand[bi], top[k].key) && lc > cur[k]) cur[k] = lc;
        n++;
    }
    free(top);
    return n;
}

/* ---- encoder driver ---- */
static size_t build_dict(const wdict *d, const uint8_t *in, const uint32_t *ord, size_t N, unsigned elide, uint8_t *o) {
    size_t q = 0;
    for (size_t r = 0; r < N; r++) {
        const went *w = &d->e[ord[r]];
        for (size_t j = 0; j < w->len; j++) o[q++] = (uint8_t)lower(in[w->off + j]);
        o[q++] = elide && w->def ? w->def : ' ';
    }
    return q;
}

/* byte histogram of the input; the transform needs enough unused byte values and a mostly-letter input */
static int wrt_screen(const uint8_t *in, size_t n, unsigned *freeb) {
    size_t hist[256] = { 0 }, letters = 0;
    for (size_t i = 0; i < n; i++) hist[in[i]]++;
    for (int c = 0; c < 256; c++) if (is_let((unsigned)c)) letters += hist[c];
    unsigned nf = 0;
    for (int c = 255; c >= 0; c--) if (!hist[c]) freeb[nf++] = (unsigned)c;
    return nf < W_MINFREE || letters * 10 < n * 3 ? -1 : (int)nf;
}

static int wrt_try(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **side, size_t *side_n) {
    *out = NULL; *side = NULL; *out_n = *side_n = 0;
    unsigned freeb[256];
    int nfs = wrt_screen(in, n, freeb);
    if (nfs < 0) return 0;
    unsigned nf = (unsigned)nfs;
    wdict d = { NULL, 0, 0, NULL, 0, in, 0 };
    d.tsz = 1 << 16;
    d.tab = (int32_t *)malloc(d.tsz * sizeof *d.tab);
    fkstats *fs = (fkstats *)calloc(1, sizeof *fs);
    uint32_t *ord = NULL, *all = NULL;
    uint8_t *tb = NULL, *chk = NULL, *dtext = NULL, *tmp = NULL, *sd = NULL;
    int rc = -1;
    if (!d.tab || !fs) goto done;
    for (size_t j = 0; j < d.tsz; j++) d.tab[j] = -1;
    for (size_t i = 0; i < n;) {
        if (!is_let(in[i])) { i++; continue; }
        size_t j = i + 1;
        while (j < n && is_let(in[j])) j++;
        size_t l = j - i;
        if (l <= W_MAXLEN && word_form(in + i, l) >= 0) {
            int k = wd_find(&d, in + i, l, 1, (uint32_t)i);
            if (k == -2 || d.n > ((size_t)1 << 23)) goto done;
            d.e[k].cnt++; d.total += 1.0;
            fk_add(fs, fk_key(in + j, n - j));
        }
        i = j;
    }
    if (d.n == 0) { rc = 0; goto done; }
    /* rank by count, ties by first occurrence */
    ord = (uint32_t *)malloc(d.n * sizeof *ord);
    all = (uint32_t *)malloc(d.n * sizeof *all);
    if (!ord || !all) goto done;
    {
        wsk *a = (wsk *)malloc(d.n * sizeof *a);
        if (!a) goto done;
        for (size_t k = 0; k < d.n; k++) { a[k].cnt = d.e[k].cnt; a[k].off = d.e[k].off; a[k].idx = (uint32_t)k; }
        qsort(a, d.n, sizeof *a, wsk_cmp);
        for (size_t k = 0; k < d.n; k++) all[k] = a[k].idx;
        free(a);
    }
    size_t ne = build_order(&d, all, ord);
    if (ne == 0) { rc = 0; goto done; }
    size_t S = n < W_SAMPLE ? n : W_SAMPLE, sa = (n - S) / 2;
    size_t tcap = n + n / 4 + 4096;
    tb = (uint8_t *)malloc(tcap + 64);
    tmp = (uint8_t *)malloc(S + S / 4 + 4096 + 64);
    if (!tb || !tmp) goto done;
    size_t rawS = trial_size(in + sa, S);
    int bestel = -1; double bestscore = 0; wplan bpl; size_t bN = 0, bdl = 0;
    wplan fol; memset(&fol, 0, sizeof fol);
    unsigned nfol = choose_followers(fs, d.total, W_NFS, &fol);
    if (nfol) {
        /* default follower of every dictionary word: the table string that follows it most often */
        uint32_t *fv = (uint32_t *)calloc(ne * W_NFS, sizeof *fv);
        if (!fv) goto done;
        for (size_t i = 0; i < n;) {
            if (!is_let(in[i])) { i++; continue; }
            size_t j = i + 1;
            while (j < n && is_let(in[j])) j++;
            size_t l = j - i;
            int f = l <= W_MAXLEN ? word_form(in + i, l) : -1;
            int k = f >= 0 ? wd_find(&d, in + i, l, 0, 0) : -1;
            if (k >= 0 && d.e[k].rank >= 0) {
                int bf = -1; size_t bl = 0;
                for (unsigned x = 0; x < nfol; x++)
                    if (fol.fl[x] > bl && j + fol.fl[x] <= n && memcmp(in + j, fol.fstr[x], fol.fl[x]) == 0) { bf = (int)x; bl = fol.fl[x]; }
                if (bf >= 0) fv[(size_t)d.e[k].rank * W_NFS + (unsigned)bf]++;
            }
            i = j;
        }
        for (size_t r = 0; r < ne; r++) {
            unsigned bx = 0;
            for (unsigned x = 1; x < nfol; x++) if (fv[r * W_NFS + x] > fv[r * W_NFS + bx]) bx = x;
            d.e[ord[r]].def = (uint8_t)bx;
        }
        free(fv);
    }
    for (unsigned el = 0; el < 2; el++) { /* 0: no elision, 1: follower table */
        if (el && !nfol) continue;
        unsigned nmark = el ? nfol : 0;
        if (nf < 3 + nmark + 1) continue;
        unsigned k[3]; size_t N = 0;
        if (choose_plan(d.e, d.total, ord, ne, nf - 3 - nmark, k, &N) < 0) goto done;
        if (N == 0) continue;
        wplan pl = fol;
        pl.elide = el; pl.nfs = el ? nfol : 0; pl.k1 = k[0]; pl.k2 = k[1]; pl.k3 = k[2];
        pl.cap = freeb[0]; pl.up = freeb[1]; pl.nosp = freeb[2];
        for (unsigned f = 0; f < pl.nfs; f++) pl.fmark[f] = (uint8_t)freeb[3 + f];
        for (unsigned i = 0; i < k[0] + k[1] + k[2]; i++) pl.lead[i] = (uint8_t)freeb[3 + nmark + i];
        size_t dl = 0;
        for (size_t r = 0; r < N; r++) dl += d.e[ord[r]].len + 1;
        free(dtext); dtext = (uint8_t *)malloc(dl + 64);
        if (!dtext) goto done;
        build_dict(&d, in, ord, N, el, dtext);
        size_t tS = wrt_emit(&d, &pl, N, in, sa, sa + S, tmp, S + S / 4 + 4096);
        if (tS == (size_t)-1) continue;
        size_t ts = trial_size(tmp, tS), dcs = trial_size(dtext, dl);
        if (ts == (size_t)-1 || dcs == (size_t)-1 || rawS == (size_t)-1) continue;
        double scale = (double)n / (double)S;
        double gain = ((double)rawS - (double)ts) * scale - (double)dcs - 0.01 * (double)rawS * scale;
        if (gain > bestscore) { bestscore = gain; bestel = (int)el; bpl = pl; bN = N; bdl = dl; }
    }
    if (bestel < 0) { rc = 0; goto done; }
    {
        /* the winner's dictionary text, then transform everything */
        free(dtext); dtext = (uint8_t *)malloc(bdl + 64);
        if (!dtext) goto done;
        build_dict(&d, in, ord, bN, bpl.elide, dtext);
        size_t body = wrt_emit(&d, &bpl, bN, in, 0, n, tb + bdl, tcap - bdl);
        if (body == (size_t)-1) { rc = 0; goto done; }
        memcpy(tb, dtext, bdl);
        size_t tn = bdl + body;
        size_t nl = (size_t)bpl.k1 + bpl.k2 + bpl.k3, sdn = W_HDR + 1 + nl;
        for (unsigned f = 0; f < bpl.nfs; f++) sdn += 2 + bpl.fl[f];
        sd = (uint8_t *)malloc(sdn);
        if (!sd) goto done;
        sd[0] = (uint8_t)bpl.elide;
        wr32(sd + 1, (uint32_t)tn); wr32(sd + 5, (uint32_t)bdl); wr32(sd + 9, (uint32_t)bN);
        sd[13] = (uint8_t)bpl.k1; sd[14] = (uint8_t)bpl.k2; sd[15] = (uint8_t)bpl.k3;
        sd[16] = (uint8_t)bpl.cap; sd[17] = (uint8_t)bpl.up; sd[18] = (uint8_t)bpl.nosp;
        size_t o = W_HDR;
        sd[o++] = (uint8_t)bpl.nfs;
        for (unsigned f = 0; f < bpl.nfs; f++) {
            sd[o++] = (uint8_t)bpl.fl[f];
            memcpy(sd + o, bpl.fstr[f], bpl.fl[f]); o += bpl.fl[f];
            sd[o++] = bpl.fmark[f];
        }
        memcpy(sd + o, bpl.lead, nl);
        /* safety net: the decoder must give the input back */
        chk = (uint8_t *)malloc(n ? n : 1);
        if (!chk) goto done;
        if (wrt_decode(tb, tn, sd, sdn, chk, n) < 0 || memcmp(chk, in, n) != 0) { rc = 0; goto done; }
        *out = tb; *out_n = tn; *side = sd; *side_n = sdn;
        tb = NULL; sd = NULL;
        rc = 0;
    }
done:
    free(d.e); free(d.tab); free(fs); free(ord); free(all); free(tb); free(chk); free(dtext); free(tmp); free(sd);
    return rc;
}

int wrt_encode(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **side, size_t *side_n) {
    *out = NULL; *side = NULL; *out_n = *side_n = 0;
    if (n < ((size_t)1 << 15) || n >= 0xFFFFFFF0u / 2) return 0;
    return wrt_try(in, n, out, out_n, side, side_n);
}

int wrt_possible(const uint8_t *in, size_t n) {
    unsigned freeb[256];
    return n >= ((size_t)1 << 15) && n < 0xFFFFFFF0u / 2 && wrt_screen(in, n, freeb) >= 0;
}
