/* lits.c: literals section. One Huffman table per block (4 interleaved streams), or K tables (2..8) chosen per
 * literal by a context derived from the previous output byte (one bitstream, decoded inside the sequence loop,
 * see lc_run in hf.h). The encoder clusters the contexts of each of a few fixed context functions and keeps
 * the cheapest plan. Every table entry stores the offset of the next table, so within a run of literals the
 * context costs no extra lookup on the dependency chain. */
#include <math.h>
#include <stdlib.h>
#include "hf.h"

#define LC_NMODES 32 /* bits 0-1: context function; bit 2: separate contexts for the first literal of a run; bit 3: those
                        also see the top 2 bits of the byte before the previous; bit 4: those are (p1 >> 4, p2 >> 4) instead */
#define LC_BASE 64
#ifndef LC_TLEN
#define LC_TLEN 9 /* longest code of a context table: smaller tables stay in L1 and decode faster */
#endif
#ifndef LC_KCAP
#define LC_KCAP 4 /* most tables a plan may use */
#endif
#ifndef LC_MINGAIN
#define LC_MINGAIN 15 /* per mille */
#endif

/* ctx = f(previous literal), always < LC_NCTX. */
static void lc_map(int mode, uint8_t *m) {
    for (int c = 0; c < 256; c++) {
        int v;
        switch (mode & 3) {
        case 0: /* text classes */
            if (c == '\n') v = 0;
            else if (c == '\t' || c == '\r') v = 1;
            else if (c < 32 || c == 127) v = 2;
            else if (c == ' ') v = 3;
            else if (c >= '0' && c <= '9') v = 4;
            else if (c >= 'a' && c <= 'z') v = 12 + (c - 'a');
            else if (c >= 'A' && c <= 'M') v = 38;
            else if (c >= 'N' && c <= 'Z') v = 39;
            else if (c >= 0xE0) v = 42;
            else if (c >= 0xC0) v = 41;
            else if (c >= 0x80) v = 40;
            else if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?') v = 5;
            else if (c == '"' || c == '\'' || c == '`') v = 6;
            else if (c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}') v = 7;
            else if (c == '<' || c == '>' || c == '/' || c == '\\' || c == '|') v = 8;
            else if (c == '-' || c == '_') v = 9;
            else v = 10;
            break;
        case 1: v = c >> 2; break;
        case 2: v = c & 63; break;
        default: v = c >> 4; break;
        }
        m[c] = (uint8_t)v;
    }
}
static int lc_nctx(int mode) { return mode & 24 ? LC_BASE + 256 : mode & 4 ? 2 * LC_BASE : LC_BASE; }
static int lc_modeok(int mode) { return mode < LC_NMODES && (!(mode & 24) || ((mode & 4) && (mode & 24) != 24)); }
/* x = p1 | (p2 >> 4) << 8 | first << 16 */
static inline unsigned lc_ctx(int mode, const uint8_t *cm, unsigned x) {
    unsigned p1 = x & 255, q = (x >> 8) & 15;
    if (!((x >> 16) && (mode & 4))) return cm[p1];
    if (mode & 8) return LC_BASE + cm[p1] + 64 * (q >> 2);
    if (mode & 16) return LC_BASE + ((p1 >> 4) << 4 | q);
    return LC_BASE + cm[p1];
}
static int lc_bpe(int k) { return k <= 2 ? 1 : k <= 4 ? 2 : 3; }

/* ---- decoder ---- */
/* Reads K table headers at *pp and fills tab (K tables of 1 << T entries). nexto[sym] = index of the table
 * following sym (NULL: always table 0). Returns -1 on a malformed header. */
static int read_tables(const uint8_t **pp, const uint8_t *end, int K, hl_t *tab, int *Tp, const uint8_t *nexto) {
    uint8_t lens[LC_MAXK][HF_LIT_ALPHA];
    int single[LC_MAXK], tl[LC_MAXK], T = 0;
    for (int k = 0; k < K; k++) {
        if (huff_read_lens(pp, end, lens[k], HF_LIT_ALPHA, HF_LIT_MAXLEN, &single[k], &tl[k])) return -1;
        if (tl[k] > T) T = tl[k];
    }
    for (int k = 0; k < K; k++) {
        hl_t *t = tab + ((size_t)k << T);
        const unsigned nent = 1u << T;
        if (single[k] >= 0) {
            const uint32_t e = (uint32_t)single[k] | (nexto ? (uint32_t)((unsigned)nexto[single[k]] << T) << 16 : 0u);
            for (unsigned i = 0; i < nent; i++) memcpy(&t[i], &e, 4);
        } else {
            uint16_t codes[HF_LIT_ALPHA];
            huff_codes(lens[k], HF_LIT_ALPHA, codes);
            for (int s = 0; s < HF_LIT_ALPHA; s++) {
                unsigned l = lens[k][s];
                if (!l) continue;
                /* hl_t is {sym, len, next}: one 32-bit store per entry (little-endian) */
                const uint32_t e = (uint32_t)s | (uint32_t)l << 8 | (nexto ? (uint32_t)((unsigned)nexto[s] << T) << 16 : 0u);
                for (unsigned i = codes[s]; i < nent; i += 1u << l) memcpy(&t[i], &e, 4);
            }
        }
    }
    *Tp = T;
    return 0;
}

int lits_ctx_init(lctx_t *lc, const uint8_t **pp, const uint8_t *end, uint32_t n, int reuse) {
    const uint8_t *p = *pp;
    uint8_t cmap[LC_NCTX], cm[256], nexto[256];
    if (n == 0) return -1;
    if (reuse) {
        if (!lc->valid) return -1;
        goto stream;
    }
    if (p >= end) return -1;
    int cmode = (*p & 15) | (*p >> 7) << 4, K = ((*p >> 4) & 7) + 1;
    p++;
    if (K < 2 || !lc_modeok(cmode)) return -1;
    int bpe = lc_bpe(K), nb = lc_nctx(cmode) * bpe / 8;
    if (end - p < nb) return -1;
    uint64_t acc = 0; int have = 0;
    const uint8_t *q = p;
    for (int i = 0; i < lc_nctx(cmode); i++) {
        if (have < bpe) { acc |= (uint64_t)*q++ << have; have += 8; }
        cmap[i] = (uint8_t)(acc & ((1u << bpe) - 1)); acc >>= bpe; have -= bpe;
        if (cmap[i] >= K) return -1;
    }
    p += nb;
    lc_map(cmode, cm);
    for (int s = 0; s < 256; s++) nexto[s] = cmap[cm[s]];
    int T;
    if (read_tables(&p, end, K, lc->tab, &T, nexto)) return -1;
    /* first[q][s]: table offset for a run's first literal, by the byte before the previous (top 4 bits, q) and the previous byte (s); see lc_ctx */
    if (cmode & 8) {
        for (int q4 = 0; q4 < 4; q4++) {
            for (int s = 0; s < 256; s++) lc->first[q4 * 4][s] = (uint16_t)((unsigned)cmap[LC_BASE + cm[s] + 64 * q4] << T);
            for (int q = 1; q < 4; q++) memcpy(lc->first[q4 * 4 + q], lc->first[q4 * 4], sizeof lc->first[0]);
        }
    } else if (cmode & 16) {
        for (int q = 0; q < 16; q++) for (int s = 0; s < 256; s++) lc->first[q][s] = (uint16_t)((unsigned)cmap[LC_BASE + ((s >> 4) << 4 | q)] << T);
    } else {
        const int off = (cmode & 4) ? LC_BASE : 0;
        for (int s = 0; s < 256; s++) lc->first[0][s] = (uint16_t)((unsigned)cmap[off + cm[s]] << T);
        for (int q = 1; q < 16; q++) memcpy(lc->first[q], lc->first[0], sizeof lc->first[0]);
    }
    lc->mask = (1u << T) - 1;
    lc->valid = 1;
stream:;
    uint32_t sz;
    if (get_varint(&p, end, &sz) || sz > (size_t)(end - p)) return -1;
    br_init(&lc->b, p, sz);
    *pp = p + sz;
    return 0;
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
    hl_t tab[1 << HF_LIT_MAXLEN];
    int T;
    if (read_tables(&p, end, 1, tab, &T, NULL)) return -1;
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
    const uint32_t mask = (1u << T) - 1;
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

/* ---- encoder ---- */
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

typedef lc_plan_t lplan; /* mode < 0: single table, no context */

static double *nlogn;
static int lc_init(void) {
    if (nlogn) return 0;
    nlogn = (double *)malloc(sizeof(double) * (HF_BLOCK + 1));
    if (!nlogn) return -1;
    nlogn[0] = 0;
    for (uint32_t i = 1; i <= HF_BLOCK; i++) nlogn[i] = (double)i * log2((double)i);
    return 0;
}
static double hcost(const uint32_t *h, uint32_t tot) {
    double c = nlogn[tot];
    for (int s = 0; s < HF_LIT_ALPHA; s++) c -= nlogn[h[s]];
    return c;
}

/* A single-symbol table is coded with zero bits per literal (the length-1 code of huff_build is not emitted). */
static uint64_t lc_single_bits(const uint32_t *h) {
    uint64_t t = 0;
    for (int s = 0; s < HF_LIT_ALPHA; s++) t += h[s];
    return t;
}

/* Cost of coding with K tables built from the clusters in hist[ids[0..K)]. Fills pl on success. */
static int plan_eval(lplan *pl, const uint32_t (*hist)[HF_LIT_ALPHA], const int *ids, const uint16_t *asg, int K, int mode, uint64_t best, uint64_t *seen) {
    uint64_t bits = 0, hdr = 1 + (uint64_t)lc_nctx(mode) * lc_bpe(K) / 8;
    lplan t;
    t.mode = mode; t.K = K;
    for (int k = 0; k < K; k++) {
        huff_build(hist[ids[k]], HF_LIT_ALPHA, LC_TLEN, t.lens[k]);
        int used = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) { bits += (uint64_t)hist[ids[k]][s] * t.lens[k][s]; used += t.lens[k][s] != 0; }
        if (used == 1) bits -= lc_single_bits(hist[ids[k]]);
        buf_t hb = { 0, 0, 0 };
        if (huff_write_lens(&hb, t.lens[k], HF_LIT_ALPHA)) { free(hb.p); return -1; }
        hdr += hb.n; free(hb.p);
    }
    t.cost = bits / 8 + hdr + 4;
    if (t.cost < *seen) *seen = t.cost;
    if (t.cost >= best) return 0;
    for (int c = 0; c < lc_nctx(mode); c++) {
        t.cmap[c] = 0;
        for (int k = 0; k < K; k++) if (ids[k] == asg[c]) t.cmap[c] = (uint8_t)k;
    }
    *pl = t;
    return 1;
}

static int plan_search(const uint8_t *lit, const uint32_t *px, uint32_t n, lplan *best) {
    if (lc_init()) return -1;
    uint32_t (*hist)[HF_LIT_ALPHA] = (uint32_t (*)[HF_LIT_ALPHA])malloc(sizeof(uint32_t) * LC_NCTX * HF_LIT_ALPHA);
    double (*delta)[LC_NCTX] = (double (*)[LC_NCTX])malloc(sizeof(double) * LC_NCTX * LC_NCTX);
    if (!hist || !delta) { free(hist); free(delta); return -1; }
    int rc = 0, list[8], nl = 0;
    uint64_t seen[LC_NMODES];
    for (int m = 0; m < LC_NMODES; m++) seen[m] = UINT64_MAX;
    /* stage 1: the four context functions with a separate first-literal context; stage 2: variants of the best one */
    for (int stage = 0; stage < 2 && !rc; stage++) {
    if (stage == 0) { for (int f = 0; f < 4; f++) list[nl++] = f | 4; }
    else {
        int bf = 0;
        for (int f = 1; f < 4; f++) if (seen[f | 4] < seen[bf | 4]) bf = f;
        nl = 0; list[nl++] = bf; list[nl++] = bf | 12; list[nl++] = bf | 20;
    }
    for (int li = 0; li < nl && !rc; li++) {
        const int mode = list[li];
        uint8_t cm[256];
        uint16_t asg[LC_NCTX];
        uint32_t cnt[LC_NCTX] = { 0 };
        double cost[LC_NCTX];
        int act[LC_NCTX], nact = 0;
        lc_map(mode, cm);
        const int nctx = LC_NCTX;
        memset(hist, 0, sizeof(uint32_t) * LC_NCTX * HF_LIT_ALPHA);
        for (uint32_t i = 0; i < n; i++) { unsigned c = lc_ctx(mode, cm, px[i]); hist[c][lit[i]]++; cnt[c]++; }
        for (int c = 0; c < nctx; c++) { asg[c] = (uint16_t)c; if (cnt[c]) { act[nact++] = c; cost[c] = hcost(hist[c], cnt[c]); } }
        for (int a = 0; a < nact; a++) for (int b = a + 1; b < nact; b++) {
            int i = act[a], j = act[b];
            uint32_t m[HF_LIT_ALPHA];
            for (int s = 0; s < HF_LIT_ALPHA; s++) m[s] = hist[i][s] + hist[j][s];
            delta[i][j] = hcost(m, cnt[i] + cnt[j]) - cost[i] - cost[j];
        }
        while (nact >= 2) {
            if (nact <= LC_KCAP) {
                int r = plan_eval(best, (const uint32_t (*)[HF_LIT_ALPHA])hist, act, asg, nact, mode, best->cost, &seen[mode]);
                if (r < 0) { rc = -1; break; }
            }
            if (nact == 2) break;
            int bi = 0, bj = 1; double bd = 1e300;
            for (int a = 0; a < nact; a++) for (int b = a + 1; b < nact; b++) {
                int i = act[a], j = act[b];
                double d = i < j ? delta[i][j] : delta[j][i];
                if (d < bd) { bd = d; bi = a; bj = b; }
            }
            int i = act[bi], j = act[bj];
            for (int s = 0; s < HF_LIT_ALPHA; s++) hist[i][s] += hist[j][s];
            cnt[i] += cnt[j];
            cost[i] = hcost(hist[i], cnt[i]);
            for (int c = 0; c < nctx; c++) if (asg[c] == j) asg[c] = (uint16_t)i;
            act[bj] = act[--nact];
            for (int a = 0; a < nact; a++) {
                int o = act[a];
                if (o == i) continue;
                uint32_t m[HF_LIT_ALPHA];
                for (int s = 0; s < HF_LIT_ALPHA; s++) m[s] = hist[i][s] + hist[o][s];
                double d = hcost(m, cnt[i] + cnt[o]) - cost[i] - cost[o];
                if (i < o) delta[i][o] = d; else delta[o][i] = d;
            }
        }
    }
    }
    free(hist); free(delta);
    return rc;
}

/* Cheap alternative to plan_search: keep the context function and clustering of h, refit only the code lengths. */
static int plan_refit(const uint8_t *lit, const uint32_t *px, uint32_t n, const lplan *h, lplan *best) {
    if (lc_init()) return -1;
    uint32_t (*hist)[HF_LIT_ALPHA] = (uint32_t (*)[HF_LIT_ALPHA])calloc((size_t)h->K * HF_LIT_ALPHA, sizeof(uint32_t));
    if (!hist) return -1;
    uint8_t cm[256];
    uint16_t asg[LC_NCTX];
    int ids[LC_MAXK];
    uint64_t seen = UINT64_MAX;
    lc_map(h->mode, cm);
    for (uint32_t i = 0; i < n; i++) hist[h->cmap[lc_ctx(h->mode, cm, px[i])]][lit[i]]++;
    for (int k = 0; k < h->K; k++) {
        uint64_t t = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) t += hist[k][s];
        if (!t) hist[k][0] = 1; /* unused table: a one-symbol stub */
        ids[k] = k;
    }
    for (int c = 0; c < lc_nctx(h->mode); c++) asg[c] = h->cmap[c];
    int r = plan_eval(best, (const uint32_t (*)[HF_LIT_ALPHA])hist, ids, asg, h->K, h->mode, best->cost, &seen);
    free(hist);
    return r < 0 ? -1 : 0;
}

/* Table index of every (first-of-run, top 4 bits of the byte before the previous, previous byte) for the parser's prices. */
void lits_ctx_table(const lc_plan_t *pl, uint8_t *tab) {
    uint8_t cm[256];
    lc_map(pl->mode, cm);
    for (unsigned f = 0; f < 2; f++) for (unsigned q = 0; q < 16; q++) for (unsigned p = 0; p < 256; p++)
        tab[f << 12 | q << 8 | p] = pl->cmap[lc_ctx(pl->mode, cm, p | q << 8 | f << 16)];
}

/* K = 1 section: 4 interleaved streams. Returns 0 and sets *mode, or leaves *mode = LM_RAW when not smaller. */
static int encode_one(buf_t *out, const uint8_t *lit, uint32_t n, const lplan *pl, unsigned *mode) {
    uint16_t codes[HF_LIT_ALPHA];
    huff_codes(pl->lens[0], HF_LIT_ALPHA, codes);
    buf_t t = { 0, 0, 0 }, streams[4] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
    int rc = huff_write_lens(&t, pl->lens[0], HF_LIT_ALPHA);
    uint32_t seg = (n + 3) / 4;
    for (int i = 0; i < 4 && !rc; i++) {
        uint32_t a = i * seg, e = i == 3 ? n : (i + 1) * seg;
        bw_t w = { 0, 0, &streams[i] };
        for (uint32_t k = a; k < e && !rc; k++) rc = bw_put(&w, codes[lit[k]], pl->lens[0][lit[k]]);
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
    return rc ? -1 : 0;
}

/* K >= 2 section: one stream, tables picked by the previous output byte pv[i]. */
static int encode_ctx(buf_t *out, const uint8_t *lit, const uint32_t *px, uint32_t n, const lplan *pl, int reuse, unsigned *mode) {
    uint16_t codes[LC_MAXK][HF_LIT_ALPHA];
    uint8_t wl[LC_MAXK][HF_LIT_ALPHA], cm[256];
    for (int k = 0; k < pl->K; k++) {
        int used = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) used += pl->lens[k][s] != 0;
        huff_codes(pl->lens[k], HF_LIT_ALPHA, codes[k]);
        for (int s = 0; s < HF_LIT_ALPHA; s++) wl[k][s] = used == 1 ? 0 : pl->lens[k][s]; /* single symbol: no bits */
    }
    lc_map(pl->mode, cm);
    buf_t t = { 0, 0, 0 }, str = { 0, 0, 0 };
    int bpe = lc_bpe(pl->K);
    int rc = 0;
    if (!reuse) rc = buf_byte(&t, ((unsigned)pl->mode & 15) | (unsigned)(pl->K - 1) << 4 | ((unsigned)pl->mode >> 4) << 7);
    uint64_t acc = 0; int have = 0;
    for (int i = 0; i < lc_nctx(pl->mode) && !rc && !reuse; i++) {
        acc |= (uint64_t)pl->cmap[i] << have; have += bpe;
        while (have >= 8 && !rc) { rc = buf_byte(&t, (unsigned)(acc & 255)); acc >>= 8; have -= 8; }
    }
    for (int k = 0; k < pl->K && !rc && !reuse; k++) rc = huff_write_lens(&t, pl->lens[k], HF_LIT_ALPHA);
    bw_t w = { 0, 0, &str };
    for (uint32_t i = 0; i < n && !rc; i++) {
        unsigned c = pl->cmap[lc_ctx(pl->mode, cm, px[i])], s = lit[i];
        rc = bw_put(&w, codes[c][s], wl[c][s]);
    }
    if (!rc) rc = bw_flush(&w);
    if (!rc && t.n + str.n + 5 < n) {
        *mode = LM_CTX | (reuse ? 8u : 0u);
        rc = buf_put(out, t.p, t.n);
        if (!rc) rc = buf_varint(out, (uint32_t)str.n);
        if (!rc) rc = buf_put(out, str.p, str.n);
    }
    free(t.p); free(str.p);
    return rc ? -1 : 0;
}

int lits_encode(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode, const uint8_t *blk, size_t bpos, const hf_seq *seqs, uint32_t nseq, lc_plan_t *last, const lc_plan_t *hint, int level, lc_plan_t *used) {
    *mode = LM_RAW;
    memset(used, 0, sizeof *used); used->mode = -1; used->K = 1;
    if (n == 0) return 0;
    uint32_t freq[HF_LIT_ALPHA] = { 0 };
    for (uint32_t i = 0; i < n; i++) freq[lit[i]]++;
    if (freq[lit[0]] == n) { *mode = LM_RLE; return buf_byte(out, lit[0]); }
    if (n < 16) return buf_put(out, lit, n);
    lplan pl;
    memset(&pl, 0, sizeof pl);
    pl.mode = -1; pl.K = 1;
    huff_build(freq, HF_LIT_ALPHA, HF_LIT_MAXLEN, pl.lens[0]);
    {
        uint64_t bits = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) bits += (uint64_t)freq[s] * pl.lens[0][s];
        buf_t hb = { 0, 0, 0 };
        if (huff_write_lens(&hb, pl.lens[0], HF_LIT_ALPHA)) { free(hb.p); return -1; }
        pl.cost = bits / 8 + hb.n + 10; free(hb.p);
    }
    uint32_t *px = NULL;
    if (n >= 256) {
        px = (uint32_t *)malloc(4 * (size_t)n);
        if (!px) return -1;
        uint32_t li = 0;
        size_t q = 0;
        for (uint32_t j = 0; j <= nseq; j++) {
            uint32_t ll = j < nseq ? seqs[j].ll : n - li;
            for (uint32_t k = 0; k < ll; k++, q++) {
                size_t g = bpos + q; /* position in the whole input */
                unsigned p1 = g >= 1 ? blk[(ptrdiff_t)q - 1] : 0, p2 = g >= 2 ? blk[(ptrdiff_t)q - 2] : 0;
                px[li++] = p1 | (p2 >> 4) << 8 | (k == 0 ? 1u << 16 : 0);
            }
            if (j < nseq) q += (size_t)seqs[j].ml + HF_MINMATCH;
        }
        lplan base = pl;
        pl.cost = pl.cost - pl.cost * LC_MINGAIN / 1000; /* a context plan must beat one table clearly: it decodes slower */
        if (level == 0 ? (hint && hint->K >= 2 && plan_refit(lit, px, n, hint, &pl)) : plan_search(lit, px, n, &pl)) { free(px); return -1; }
        if (pl.mode < 0) pl = base;
    }
    int rc = 0, reuse = 0;
    if (px && last->K >= 2) { /* can the previous block's tables code this one, and is that cheaper than a new header? */
        uint8_t cm[256];
        uint64_t bits = 0;
        lc_map(last->mode, cm);
        for (uint32_t i = 0; i < n && bits != UINT64_MAX; i++) {
            unsigned c = last->cmap[lc_ctx(last->mode, cm, px[i])], s = lit[i];
            if (!last->lens[c][s]) bits = UINT64_MAX;
            else bits += last->lens[c][s];
        }
        if (bits != UINT64_MAX && bits / 8 + 6 <= pl.cost) { pl = *last; reuse = 1; }
    }
    if (pl.cost >= n && !reuse) rc = 0;
    else if (pl.mode >= 0) {
        rc = encode_ctx(out, lit, px, n, &pl, reuse, mode);
        if (!rc && (*mode & 3) == LM_CTX && !reuse) *last = pl;
    } else rc = encode_one(out, lit, n, &pl, mode);
    free(px);
    if (rc) return -1;
    if ((*mode & 3) == LM_CTX) *used = pl;
    if (*mode != LM_RAW) return 0;
    return buf_put(out, lit, n);
}
