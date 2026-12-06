/* wrt.c: word-level transform for text.
 * Words are runs of ASCII letters, in three case forms (lower, Capitalized, UPPER) that share one dictionary
 * entry; other case patterns and overlong runs stay literal. The most useful words (by a gain estimate) become
 * short codes built from byte values the input does not use, so no escape is needed and any input is safe:
 * with too few unused values the transform is simply off. A code is a lead byte of tier 1 (the lead byte is the
 * whole code), tier 2 (lead + 1 byte) or tier 3 (lead + 2 bytes). Flag bytes CAP and UP precede a code to give
 * the case form. With "elide" the code includes the byte that usually follows the word (its default follower, stored
 * in the dictionary), and a NOSP byte after the code says the default did not follow. The dictionary (lowercase words in rank order, each followed by its default follower byte, a space without "elide") is stored as the
 * head of the transformed buffer, so the LZ coder compresses it too.
 * Side description (little endian): u8 flags (bit 0 elide), u32 tlen, u32 dictlen, u32 nwords, u8 k1 k2 k3,
 * u8 cap up nosp, then the k1 + k2 + k3 lead bytes (tier 1 first). */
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
static inline int is_let(unsigned c) { return (c | 32) - 'a' < 26u; }

/* case form of the letter run s[0..l): 0 lower, 1 Capitalized, 2 UPPER, -1 other */
static inline int word_form(const uint8_t *s, size_t l) {
    if (is_lo(s[0])) {
        for (size_t i = 1; i < l; i++) if (!is_lo(s[i])) return -1;
        return 0;
    }
    int up = 1, lo = 1;
    for (size_t i = 1; i < l; i++) {
        if (is_lo(s[i])) up = 0; else lo = 0;
    }
    if (lo) return 1;
    return up && l >= 2 ? 2 : -1;
}

static inline uint32_t word_hash(const uint8_t *s, size_t l) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < l; i++) h = (h ^ (s[i] | 32)) * 16777619u;
    return h;
}

typedef struct { uint32_t off, cnt, votes; int32_t rank; uint8_t len, fol; } went; /* fol: likely byte after the word (majority vote) */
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
            while (j < l && (t[j] | 32) == (s[j] | 32)) j++;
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
    w->off = pos; w->len = (uint8_t)l; w->cnt = 0; w->votes = 0; w->fol = ' '; w->rank = -1;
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

enum { C_LIT = 0, C_CAP = 1, C_UP = 2, C_NOSP = 3, C_T1 = 4, C_T2 = 5, C_T3 = 6 };

typedef struct {
    uint8_t cls[256], idx[256];
    uint8_t lead[256];
    unsigned elide, k1, k2, k3, cap, up, nosp;
    unsigned spf; /* encoder only: every default follower is a space */
} wplan;

static int plan_from_side(wplan *pl, const uint8_t *side, size_t side_n) {
    if (side_n < W_HDR) return -1;
    pl->elide = side[0] & 1;
    pl->k1 = side[13]; pl->k2 = side[14]; pl->k3 = side[15];
    pl->cap = side[16]; pl->up = side[17]; pl->nosp = side[18];
    size_t nl = (size_t)pl->k1 + pl->k2 + pl->k3;
    if (nl > 256 || side_n != W_HDR + nl) return -1;
    memset(pl->cls, C_LIT, sizeof pl->cls); memset(pl->idx, 0, sizeof pl->idx);
    memcpy(pl->lead, side + W_HDR, nl);
    pl->cls[pl->cap] = C_CAP; pl->cls[pl->up] = C_UP; pl->cls[pl->nosp] = C_NOSP;
    for (size_t i = 0; i < nl; i++) {
        unsigned b = side[W_HDR + i];
        if (pl->cls[b] != C_LIT) return -1; /* a byte value used twice */
        if (i < pl->k1) { pl->cls[b] = C_T1; pl->idx[b] = (uint8_t)i; }
        else if (i < pl->k1 + pl->k2) { pl->cls[b] = C_T2; pl->idx[b] = (uint8_t)(i - pl->k1); }
        else { pl->cls[b] = C_T3; pl->idx[b] = (uint8_t)(i - pl->k1 - pl->k2); }
    }
    return 0;
}

size_t wrt_side_tlen(const uint8_t *side, size_t side_n) { return side_n < W_HDR ? 0 : rd32(side + 1); }

int wrt_decode(const uint8_t *t, size_t tn, const uint8_t *side, size_t side_n, uint8_t *out, size_t on) {
    wplan pl;
    if (plan_from_side(&pl, side, side_n) < 0 || rd32(side + 1) != tn) return -1;
    size_t dl = rd32(side + 5), nw = rd32(side + 9);
    if (dl > tn || nw > dl) return -1;
    uint32_t *wo = (uint32_t *)malloc((nw ? nw : 1) * sizeof *wo);
    uint8_t *wl = (uint8_t *)malloc(nw ? nw : 1), *wf = (uint8_t *)malloc(nw ? nw : 1);
    if (!wo || !wl || !wf) { free(wo); free(wl); free(wf); return -1; }
    int rc = -1;
    size_t p = 0;
    for (size_t k = 0; k < nw; k++) {
        size_t s = p;
        while (p < dl && is_let(t[p])) p++;
        if (p >= dl || p - s > 255) goto done;
        wo[k] = (uint32_t)s; wl[k] = (uint8_t)(p - s); wf[k] = t[p]; /* the byte after the letters is the default follower */
        p++;
    }
    if (p != dl) goto done;
    {
        size_t i = dl, o = 0;
        unsigned flag = 0;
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
            if (c == C_NOSP) goto done;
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
            size_t l = wl[rank];
            if (on - o < l) goto done;
            const uint8_t *w = t + wo[rank];
            if (flag == C_UP) {
                for (size_t j = 0; j < l; j++) out[o + j] = (uint8_t)(is_lo(w[j]) ? w[j] - 32 : w[j]);
            } else {
                memcpy(out + o, w, l);
                if (flag == C_CAP && l && is_lo(w[0])) out[o] = (uint8_t)(w[0] - 32);
            }
            o += l; flag = 0;
            if (pl.elide) {
                if (i < tn && t[i] == pl.nosp) i++;
                else { if (o >= on) goto done; out[o++] = wf[rank]; }
            }
        }
        rc = (o == on && !flag) ? 0 : -1;
    }
done:
    free(wo); free(wl); free(wf);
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
            if (i < b && in[i] == (pl->spf ? ' ' : d->e[k].fol)) i++;
            else o[q++] = (uint8_t)pl->nosp;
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


static int wrt_try(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **side, size_t *side_n) {
    *out = NULL; *side = NULL; *out_n = *side_n = 0;
    size_t hist[256] = { 0 }, letters = 0;
    for (size_t i = 0; i < n; i++) hist[in[i]]++;
    for (int c = 0; c < 256; c++) if (is_let((unsigned)c)) letters += hist[c];
    unsigned freeb[256], nf = 0;
    for (int c = 255; c >= 0; c--) if (!hist[c]) freeb[nf++] = (unsigned)c;
    if (nf < W_MINFREE || letters * 10 < n * 3) return 0;
    wdict d = { NULL, 0, 0, NULL, 0, in, 0 };
    d.tsz = 1 << 16;
    d.tab = (int32_t *)malloc(d.tsz * sizeof *d.tab);
    uint32_t *ord = NULL, *all = NULL;
    uint8_t *tb = NULL, *chk = NULL, *dtext = NULL, *tmp = NULL, *sd = NULL;
    int rc = -1;
    if (!d.tab) goto done;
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
            if (j < n) {
                went *w = &d.e[k];
                if (w->votes == 0) { w->fol = in[j]; w->votes = 1; }
                else if (w->fol == in[j]) w->votes++;
                else w->votes--;
            }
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
    if (nf < 3 + 1) { rc = 0; goto done; }
    unsigned nfree = nf - 3;
    size_t S = n < W_SAMPLE ? n : W_SAMPLE, sa = (n - S) / 2;
    size_t tcap = n + n / 4 + 4096;
    tb = (uint8_t *)malloc(tcap + 64);
    tmp = (uint8_t *)malloc(S + S / 4 + 4096 + 64);
    if (!tb || !tmp) goto done;
    size_t rawS = trial_size(in + sa, S);
    int bestel = -1; double bestscore = 0; wplan bpl; size_t bN = 0, bdl = 0;
    unsigned k[3]; size_t N = 0;
    size_t ne = build_order(&d, all, ord);
    if (ne == 0) { rc = 0; goto done; }
    if (choose_plan(d.e, d.total, ord, ne, nfree, k, &N) < 0) goto done;
    if (N == 0) { rc = 0; goto done; }
    for (unsigned el = 0; el < 3; el++) { /* 0: no elision, 1: default follower per word, 2: the space is the follower of every word */
        wplan pl; memset(&pl, 0, sizeof pl);
        pl.elide = el > 0; pl.spf = el == 2; pl.k1 = k[0]; pl.k2 = k[1]; pl.k3 = k[2];
        pl.cap = freeb[0]; pl.up = freeb[1]; pl.nosp = freeb[2];
        for (unsigned i = 0; i < k[0] + k[1] + k[2]; i++) pl.lead[i] = (uint8_t)freeb[3 + i];
        /* dictionary text */
        size_t dl = 0;
        for (size_t r = 0; r < N; r++) dl += d.e[ord[r]].len + 1;
        free(dtext); dtext = (uint8_t *)malloc(dl + 64);
        if (!dtext) goto done;
        size_t q = 0;
        for (size_t r = 0; r < N; r++) {
            const went *w = &d.e[ord[r]];
            for (size_t j = 0; j < w->len; j++) dtext[q++] = (uint8_t)(in[w->off + j] | 32);
            dtext[q++] = el == 1 ? w->fol : ' ';
        }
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
        /* rebuild the ranks and dictionary text for the winner and transform everything */
        free(dtext); dtext = (uint8_t *)malloc(bdl + 64);
        if (!dtext) goto done;
        size_t q = 0;
        for (size_t r = 0; r < bN; r++) {
            const went *w = &d.e[ord[r]];
            for (size_t j = 0; j < w->len; j++) dtext[q++] = (uint8_t)(in[w->off + j] | 32);
            dtext[q++] = bpl.elide && !bpl.spf ? w->fol : ' ';
        }
        size_t body = wrt_emit(&d, &bpl, bN, in, 0, n, tb + bdl, tcap - bdl);
        if (body == (size_t)-1) { rc = 0; goto done; }
        memcpy(tb, dtext, bdl);
        size_t tn = bdl + body;
        size_t nl = (size_t)bpl.k1 + bpl.k2 + bpl.k3;
        sd = (uint8_t *)malloc(W_HDR + nl);
        if (!sd) goto done;
        sd[0] = (uint8_t)bpl.elide;
        wr32(sd + 1, (uint32_t)tn); wr32(sd + 5, (uint32_t)bdl); wr32(sd + 9, (uint32_t)bN);
        sd[13] = (uint8_t)bpl.k1; sd[14] = (uint8_t)bpl.k2; sd[15] = (uint8_t)bpl.k3;
        sd[16] = (uint8_t)bpl.cap; sd[17] = (uint8_t)bpl.up; sd[18] = (uint8_t)bpl.nosp;
        memcpy(sd + W_HDR, bpl.lead, nl);
        /* safety net: the decoder must give the input back */
        chk = (uint8_t *)malloc(n ? n : 1);
        if (!chk) goto done;
        if (wrt_decode(tb, tn, sd, W_HDR + nl, chk, n) < 0 || memcmp(chk, in, n) != 0) { rc = 0; goto done; }
        *out = tb; *out_n = tn; *side = sd; *side_n = W_HDR + nl;
        tb = NULL; sd = NULL;
        rc = 0;
    }
done:
    free(d.e); free(d.tab); free(ord); free(all); free(tb); free(chk); free(dtext); free(tmp); free(sd);
    return rc;
}

int wrt_encode(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **side, size_t *side_n) {
    *out = NULL; *side = NULL; *out_n = *side_n = 0;
    if (n < ((size_t)1 << 15) || n >= 0xFFFFFFF0u / 2) return 0;
    return wrt_try(in, n, out, out_n, side, side_n);
}
