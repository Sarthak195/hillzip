/* csvt.c: typed delimited text (see csvt.h).
 *
 * Column forms (form byte, then parameters in the meta):
 *   0 text: the fields, each followed by '\n', one stream.
 *   1 dict: varint card, byte w (1 or 2); streams: the distinct fields ('\n' terminated, first appearance order), then
 *           the index plane(s) (w bytes per row, plane 0 first).
 *   2 num:  byte flags (1 class stream, 2 scale stream, 4 strings stream), byte S (decimals of the stored mantissa),
 *           byte mode (0 absolute, 1 delta to the previous number of the column, 2 delta to the number of an earlier
 *           column, a key: then a varint key column), varint Rn (numbers), byte w; streams: w planes of Rn bytes of the
 *           zigzag values, then the class stream (one byte per row: 0 number, 1 empty, 2 string), the scale stream (per
 *           number the count of trailing zeros of the mantissa that the field does not show), the strings ('\n'
 *           terminated, one per class 2 row). A number is -?(0|[1-9][0-9]*)(\.[0-9]{1,9})? of at most 18 digits, not -0.
 * Arithmetic on the values wraps (uint64), so any 64-bit sequence round-trips. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "csvt.h"
#include "hz.h"

#ifdef CSVT_DEBUG
#include <stdio.h>
#endif

enum { F_TEXT = 0, F_DICT = 1, F_NUM = 2 };
enum { M_ABS = 0, M_DELTA = 1, M_KEY = 2 };
enum { CL_NUM = 0, CL_EMPTY = 1, CL_STR = 2 };

static const uint64_t P10[19] = { 1ull, 10ull, 100ull, 1000ull, 10000ull, 100000ull, 1000000ull, 10000000ull, 100000000ull, 1000000000ull,
    10000000000ull, 100000000000ull, 1000000000000ull, 10000000000000ull, 100000000000000ull, 1000000000000000ull,
    10000000000000000ull, 100000000000000000ull, 1000000000000000000ull };

/* ---- buffers ---- */
typedef struct { uint8_t *p; size_t n, cap; int fail; } bufw;
static void bw_put(bufw *b, const void *s, size_t n) {
    if (b->fail) return;
    if (b->n + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 256;
        while (nc < b->n + n) nc *= 2;
        uint8_t *q = (uint8_t *)realloc(b->p, nc);
        if (!q) { b->fail = 1; return; }
        b->p = q; b->cap = nc;
    }
    if (n) memcpy(b->p + b->n, s, n);
    b->n += n;
}
static void bw_byte(bufw *b, unsigned c) { uint8_t x = (uint8_t)c; bw_put(b, &x, 1); }
static void bw_var(bufw *b, uint64_t v) { while (v >= 128) { bw_byte(b, (unsigned)(v & 127) | 128); v >>= 7; } bw_byte(b, (unsigned)v); }

typedef struct { const uint8_t *p; size_t n, o; int bad; } rdr;
static unsigned rd_byte(rdr *r) { if (r->o >= r->n) { r->bad = 1; return 0; } return r->p[r->o++]; }
static uint64_t rd_var(rdr *r) {
    uint64_t v = 0;
    for (int s = 0; s < 64; s += 7) {
        unsigned c = rd_byte(r);
        if (r->bad) return 0;
        v |= (uint64_t)(c & 127) << s;
        if (!(c & 128)) return v;
    }
    r->bad = 1;
    return 0;
}

static inline uint64_t zz_enc(uint64_t cur, uint64_t pred) { int64_t d = (int64_t)(cur - pred); return ((uint64_t)d << 1) ^ (uint64_t)(d >> 63); }
static inline uint64_t zz_dec(uint64_t z, uint64_t pred) { return pred + ((z >> 1) ^ (0 - (z & 1))); }

/* ---- number format ---- */
/* Writes the field of mantissa m (at scale S) with t trailing zeros dropped: -?digits[.digits]. Returns the length. */
static size_t fmt_num(uint8_t *out, int64_t m, unsigned S, unsigned t) {
    uint64_t a = m < 0 ? 0 - (uint64_t)m : (uint64_t)m;
    unsigned s = S - t;
    a /= P10[t];
    uint8_t tmp[24];
    unsigned nd = 0;
    do { tmp[nd++] = (uint8_t)('0' + a % 10); a /= 10; } while (a || nd < s + 1);
    size_t o = 0;
    if (m < 0) out[o++] = '-';
    for (unsigned i = nd; i > 0; i--) {
        out[o++] = tmp[i - 1];
        if (i - 1 == s && s) out[o++] = '.';
    }
    return o;
}

static int classify(const uint8_t *p, size_t len, int64_t *m, unsigned *sc) {
    if (!len) return CL_EMPTY;
    size_t i = 0;
    int neg = p[0] == '-';
    i = (size_t)neg;
    size_t d0 = i;
    uint64_t v = 0;
    while (i < len && p[i] >= '0' && p[i] <= '9') { v = v * 10 + (uint64_t)(p[i] - '0'); i++; if (i - d0 > 18) return CL_STR; }
    size_t id = i - d0;
    if (!id || (id > 1 && p[d0] == '0')) return CL_STR;
    unsigned s = 0;
    if (i < len) {
        if (p[i] != '.') return CL_STR;
        i++;
        size_t f0 = i;
        while (i < len && p[i] >= '0' && p[i] <= '9') { v = v * 10 + (uint64_t)(p[i] - '0'); i++; if (i - f0 > 9) return CL_STR; }
        size_t fd = i - f0;
        if (!fd || i != len || id + fd > 18) return CL_STR;
        s = (unsigned)fd;
    }
    if (neg && v == 0) return CL_STR;
    *m = neg ? -(int64_t)v : (int64_t)v;
    *sc = s;
    return CL_NUM;
}

/* ---- parsing the lines ---- */
typedef struct {
    const uint8_t *in; size_t n;
    unsigned delim, C;
    size_t R, E, hl, tl;
    uint32_t *fst; /* R rows of C + 1 offsets: the start of each field, then the offset after the line's newline */
    size_t *eo, *el, *eg; /* exceptions: line start, length (without newline), regular rows since the previous one */
} cx_t;

/* Fields of in[s..e) (a line without its newline) split at delim; quoted fields ("...", "" inside) may hold delimiters.
 * Returns the field count (at most maxf) and the field starts, or 0 when the line is malformed or has more fields. */
static unsigned split_line(const uint8_t *p, size_t s, size_t e, unsigned delim, uint32_t *st, unsigned maxf) {
    size_t i = s;
    unsigned f = 0;
    for (;;) {
        if (f >= maxf) return 0;
        if (st) st[f] = (uint32_t)i;
        f++;
        if (i < e && p[i] == '"') {
            i++;
            for (;;) {
                if (i >= e) return 0;
                if (p[i] == '"') { if (i + 1 < e && p[i + 1] == '"') { i += 2; continue; } i++; break; }
                i++;
            }
            if (i < e && p[i] != delim) return 0;
        } else {
            const uint8_t *q = memchr(p + i, (int)delim, e - i);
            i = q ? (size_t)(q - p) : e;
        }
        if (i >= e) break;
        i++;
    }
    return f;
}

#define FS(cx, r, j) ((cx)->fst[(size_t)(r) * ((cx)->C + 1) + (j)])
#define FE(cx, r, j) ((cx)->fst[(size_t)(r) * ((cx)->C + 1) + (j) + 1] - 1)

static void cx_free(cx_t *cx) { free(cx->fst); free(cx->eo); free(cx->el); free(cx->eg); memset(cx, 0, sizeof *cx); }

/* 1: tabular, 0: not, -1: out of memory */
static int parse_text(cx_t *cx) {
    const uint8_t *p = cx->in;
    size_t n = cx->n;
    const uint8_t *f = memchr(p, '\n', n);
    if (!f) return 0;
    size_t b0 = (size_t)(f - p) + 1, e = n;
    while (e > b0 && p[e - 1] != '\n') e--;
    if (e <= b0) return 0;
    cx->hl = b0; cx->tl = n - e;
    size_t L = 0;
    for (size_t i = b0; i < e;) { const uint8_t *q = memchr(p + i, '\n', e - i); i = (size_t)(q - p) + 1; L++; }
    if (L < 64) return 0;
    static const uint8_t dl[] = { ',', '\t', ';', '|' };
    unsigned bestd = 0, bestc = 0, bestm = 0;
    for (unsigned d = 0; d < sizeof dl; d++) {
        size_t i = b0;
        unsigned c0 = 0, m = 0, ns = 0;
        while (i < e && ns < 256) {
            const uint8_t *q = memchr(p + i, '\n', e - i);
            size_t le = (size_t)(q - p);
            unsigned c = split_line(p, i, le, dl[d], NULL, CSVT_MAXC);
            if (ns == 0) c0 = c;
            if (c && c == c0) m++;
            ns++; i = le + 1;
        }
        if (c0 < 2 || m * 10 < ns * 9) continue;
        if (m > bestm || (m == bestm && c0 > bestc)) { bestd = dl[d]; bestc = c0; bestm = m; }
    }
    if (!bestd) return 0;
    cx->delim = bestd; cx->C = bestc;
    if ((double)L * (bestc + 1) * 4.0 > 1.5e9) return 0;
    cx->fst = (uint32_t *)malloc(L * (bestc + 1) * sizeof(uint32_t));
    cx->eo = (size_t *)malloc(L * sizeof(size_t)); cx->el = (size_t *)malloc(L * sizeof(size_t)); cx->eg = (size_t *)malloc(L * sizeof(size_t));
    if (!cx->fst || !cx->eo || !cx->el || !cx->eg) return -1;
    size_t R = 0, E = 0, gap = 0, excb = 0;
    for (size_t i = b0; i < e;) {
        const uint8_t *q = memchr(p + i, '\n', e - i);
        size_t le = (size_t)(q - p);
        uint32_t *st = cx->fst + R * (bestc + 1);
        unsigned c = split_line(p, i, le, bestd, st, bestc);
        if (c == bestc) { st[bestc] = (uint32_t)(le + 1); R++; gap++; }
        else { cx->eo[E] = i; cx->el[E] = le - i; cx->eg[E] = gap; E++; gap = 0; excb += le - i + 1; }
        i = le + 1;
    }
    cx->R = R; cx->E = E;
    if (R < 48 || E * 16 > R || excb > n / 4) return 0;
    return 1;
}

/* ---- column analysis ---- */
typedef struct {
    uint8_t *cls, *sc;  /* per row */
    int64_t *mv;        /* mantissa at the column's scale S */
    unsigned S;
    size_t nnum, nempty;
} col_t;

static void col_analyse(const cx_t *cx, unsigned j, col_t *c) {
    size_t R = cx->R;
    unsigned S = 0;
    c->nnum = c->nempty = 0;
    for (size_t r = 0; r < R; r++) {
        uint32_t a = FS(cx, r, j), b = FE(cx, r, j);
        int64_t m = 0; unsigned s = 0;
        int k = classify(cx->in + a, b - a, &m, &s);
        c->cls[r] = (uint8_t)k;
        if (k == CL_NUM) { c->mv[r] = m; c->sc[r] = (uint8_t)s; if (s > S) S = s; c->nnum++; }
        else if (k == CL_EMPTY) c->nempty++;
    }
    c->S = S;
    for (size_t r = 0; r < R; r++) {
        if (c->cls[r] != CL_NUM || c->sc[r] == S) continue;
        unsigned d = S - c->sc[r];
        int64_t m = c->mv[r];
        uint64_t a = m < 0 ? 0 - (uint64_t)m : (uint64_t)m;
        if (a > 999999999999999999ull / P10[d]) { c->cls[r] = CL_STR; c->nnum--; continue; }
        c->mv[r] = m * (int64_t)P10[d];
    }
}

/* ---- stream builders ---- */
static void text_build(const cx_t *cx, unsigned j, size_t rs, bufw *o) {
    for (size_t r = 0; r < rs; r++) { bw_put(o, cx->in + FS(cx, r, j), FE(cx, r, j) - FS(cx, r, j)); bw_byte(o, '\n'); }
}

typedef struct { bufw val, cls, scl, strs; unsigned w, flags; size_t rn; } numst;
static void numst_free(numst *o) { free(o->val.p); free(o->cls.p); free(o->scl.p); free(o->strs.p); memset(o, 0, sizeof *o); }

/* the zigzag values of the numbers of rows [0, rs) */
static uint64_t *num_values(const col_t *c, size_t rs, int mode, const col_t *key, size_t *cnt) {
    size_t m = 0;
    for (size_t r = 0; r < rs; r++) m += c->cls[r] == CL_NUM;
    uint64_t *z = (uint64_t *)malloc((m ? m : 1) * sizeof *z);
    if (!z) return NULL;
    uint64_t prev = 0;
    size_t i = 0;
    for (size_t r = 0; r < rs; r++) {
        if (c->cls[r] != CL_NUM) continue;
        uint64_t v = (uint64_t)c->mv[r], pred = 0;
        if (mode == M_DELTA) pred = prev;
        else if (mode == M_KEY) pred = key->cls[r] == CL_NUM ? (uint64_t)key->mv[r] : prev;
        z[i++] = zz_enc(v, pred);
        prev = v;
    }
    *cnt = m;
    return z;
}

static unsigned width_of(const uint64_t *z, size_t m) {
    uint64_t mx = 0;
    for (size_t i = 0; i < m; i++) mx |= z[i];
    unsigned w = 1;
    while (w < 8 && (mx >> (8 * w))) w++;
    return w;
}

/* order-0 cost in bits of the byte planes of z */
static double planes_bits(const uint64_t *z, size_t m, unsigned *wout) {
    unsigned w = width_of(z, m);
    uint32_t *h = (uint32_t *)calloc(256, sizeof *h);
    double bits = 0;
    if (!h) { *wout = w; return 1e30; }
    for (unsigned p = 0; p < w; p++) {
        memset(h, 0, 256 * sizeof *h);
        for (size_t i = 0; i < m; i++) h[(z[i] >> (8 * p)) & 255]++;
        for (unsigned b = 0; b < 256; b++) if (h[b]) bits -= h[b] * log2((double)h[b] / (double)m);
    }
    free(h);
    *wout = w;
    return bits;
}

static int num_build(const cx_t *cx, unsigned j, const col_t *c, size_t rs, int mode, const col_t *key, numst *o) {
    size_t m;
    uint64_t *z = num_values(c, rs, mode, key, &m);
    if (!z) return -1;
    unsigned w = width_of(z, m);
    o->w = w; o->rn = m; o->flags = 0;
    for (unsigned p = 0; p < w; p++) for (size_t i = 0; i < m; i++) bw_byte(&o->val, (unsigned)(z[i] >> (8 * p)) & 255);
    free(z);
    int anycls = 0, anyscl = 0;
    for (size_t r = 0; r < rs; r++) {
        anycls |= c->cls[r] != CL_NUM;
        anyscl |= c->cls[r] == CL_NUM && c->sc[r] != c->S;
    }
    if (anycls) {
        o->flags |= 1;
        bw_put(&o->cls, c->cls, rs);
        int anystr = 0;
        for (size_t r = 0; r < rs; r++) {
            if (c->cls[r] != CL_STR) continue;
            anystr = 1;
            bw_put(&o->strs, cx->in + FS(cx, r, j), FE(cx, r, j) - FS(cx, r, j)); bw_byte(&o->strs, '\n');
        }
        if (anystr) o->flags |= 4;
    }
    if (anyscl) {
        o->flags |= 2;
        for (size_t r = 0; r < rs; r++) if (c->cls[r] == CL_NUM) bw_byte(&o->scl, c->S - c->sc[r]);
    }
    return o->val.fail | o->cls.fail | o->scl.fail | o->strs.fail ? -1 : 0;
}

typedef struct { bufw dict, idx; unsigned card, w; } dictst;
static void dictst_free(dictst *o) { free(o->dict.p); free(o->idx.p); memset(o, 0, sizeof *o); }

/* 1 built, 0 more than 65536 distinct fields, -1 out of memory */
static int dict_build(const cx_t *cx, unsigned j, size_t rs, dictst *o) {
    size_t tsz = 1;
    while (tsz < 4 * (rs < 65537 ? rs : 65537)) tsz <<= 1;
    uint32_t *tab = (uint32_t *)calloc(tsz, sizeof *tab);
    uint32_t *eo = (uint32_t *)malloc(65536 * sizeof *eo), *el = (uint32_t *)malloc(65536 * sizeof *el);
    uint16_t *ids = (uint16_t *)malloc((rs ? rs : 1) * sizeof *ids);
    if (!tab || !eo || !el || !ids) { free(tab); free(eo); free(el); free(ids); return -1; }
    unsigned card = 0;
    int rc = 1;
    for (size_t r = 0; r < rs; r++) {
        const uint8_t *s = cx->in + FS(cx, r, j);
        size_t len = FE(cx, r, j) - FS(cx, r, j);
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < len; i++) h = (h ^ s[i]) * 1099511628211ull;
        h ^= h >> 29;
        size_t k = (size_t)h & (tsz - 1);
        for (;;) {
            uint32_t t = tab[k];
            if (!t) {
                if (card >= 65536) { rc = 0; goto done; }
                tab[k] = card + 1; eo[card] = FS(cx, r, j); el[card] = (uint32_t)len; ids[r] = (uint16_t)card; card++;
                bw_put(&o->dict, s, len); bw_byte(&o->dict, '\n');
                break;
            }
            if (el[t - 1] == len && !memcmp(cx->in + eo[t - 1], s, len)) { ids[r] = (uint16_t)(t - 1); break; }
            k = (k + 1) & (tsz - 1);
        }
    }
    o->card = card; o->w = card > 256 ? 2 : 1;
    for (unsigned p = 0; p < o->w; p++) for (size_t r = 0; r < rs; r++) bw_byte(&o->idx, (unsigned)(ids[r] >> (8 * p)) & 255);
    if (o->dict.fail || o->idx.fail) rc = -1;
done:
    free(tab); free(eo); free(el); free(ids);
    return rc;
}

/* size of a quick LZ pass: the proxy that a representation pays */
static size_t trial_sz(const uint8_t *s, size_t n) {
    if (!n) return 0;
    hz_params p = hz_params_default();
    p.chain_depth = 4; p.nice_len = 24; p.hash_bits = 16;
    uint8_t *o; size_t on;
    if (lz_compress(s, n, &p, &o, &on) < 0) return (size_t)-1 / 4;
    free(o);
    return on + 12;
}

#define SAMPLE_BYTES 16384
static size_t sample_rows(const cx_t *cx, unsigned j) {
    size_t t = 0, r = 0;
    while (r < cx->R && (t < SAMPLE_BYTES || r < 64)) { t += FE(cx, r, j) - FS(cx, r, j) + 1; r++; }
    return r;
}

/* ---- encoder ---- */
typedef struct { csvt_stream *v; unsigned n, cap; int fail; } slist;
static void sl_add(slist *l, bufw *b, int bin) { /* takes the buffer */
    if (l->n == l->cap) {
        unsigned nc = l->cap ? l->cap * 2 : 64;
        csvt_stream *q = (csvt_stream *)realloc(l->v, nc * sizeof *q);
        if (!q) { l->fail = 1; return; }
        l->v = q; l->cap = nc;
    }
    if (b->fail) l->fail = 1;
    if (!b->p) { b->p = (uint8_t *)malloc(1); if (!b->p) { l->fail = 1; return; } }
    l->v[l->n].p = b->p; l->v[l->n].n = b->n; l->v[l->n].bin = bin; l->n++;
    memset(b, 0, sizeof *b);
}

static int force_mode(void) {
#ifdef CSVT_DEBUG
    const char *e = getenv("HZ_CSVT");
    if (e) return e[0] == 't' ? 1 : e[0] == 'x' ? 2 : 3; /* typed forced, text forced */
#endif
    return 0;
}

int csvt_encode(const uint8_t *in, size_t n, csvt_out *o) {
    memset(o, 0, sizeof *o);
    if (n < 4096 || n >= 0xFFFFFFF0u) return 0;
    cx_t cx;
    memset(&cx, 0, sizeof cx);
    cx.in = in; cx.n = n;
    int pr = parse_text(&cx);
    if (pr <= 0) { cx_free(&cx); return pr; }
    size_t R = cx.R;
    unsigned C = cx.C;
    int rc = -1;
    slist sl; memset(&sl, 0, sizeof sl);
    bufw meta, mt; memset(&meta, 0, sizeof meta); memset(&mt, 0, sizeof mt); /* mt: the per-column part of the meta */
    col_t cols[8]; /* the last numbers columns: keys */
    unsigned ncol = 0;
    memset(cols, 0, sizeof cols);
    for (unsigned k = 0; k < 8; k++) {
        cols[k].cls = (uint8_t *)malloc(R); cols[k].sc = (uint8_t *)malloc(R); cols[k].mv = (int64_t *)malloc(R * sizeof(int64_t));
        if (!cols[k].cls || !cols[k].sc || !cols[k].mv) goto done;
    }
    unsigned colid[8]; /* column index of each ring slot, 255 = none (numeric columns only) */
    memset(colid, 0xFF, sizeof colid);
    /* stream 0: misc */
    {
        bufw ms; memset(&ms, 0, sizeof ms);
        bw_put(&ms, in, cx.hl);
        bw_put(&ms, in + n - cx.tl, cx.tl);
        for (size_t e = 0; e < cx.E; e++) { bw_var(&ms, cx.eg[e]); bw_put(&ms, in + cx.eo[e], cx.el[e]); bw_byte(&ms, '\n'); }
        sl_add(&sl, &ms, 0);
    }
    bw_byte(&mt, cx.delim); bw_var(&mt, C); bw_var(&mt, R); bw_var(&mt, cx.E); bw_var(&mt, cx.hl); bw_var(&mt, cx.tl);
    for (unsigned j = 0; j < C; j++) {
        col_t *c = &cols[ncol & 7];
        col_analyse(&cx, j, c);
        size_t tl = 0;
        for (size_t r = 0; r < R; r++) tl += FE(&cx, r, j) - FS(&cx, r, j) + 1;
        int fm = force_mode();
        size_t rs = sample_rows(&cx, j);
        int isnum = c->nnum >= 8 && c->nnum * 10 >= 9 * (R - c->nempty);
        int form = F_TEXT, mode = M_ABS, keyslot = -1;
        if (isnum) {
            /* mode by order-0 cost of the planes: absolute, delta, delta to one of the earlier numeric columns */
            size_t m;
            unsigned w;
            uint64_t *z = num_values(c, R, M_ABS, NULL, &m);
            if (!z) goto done;
            double best = planes_bits(z, m, &w);
            free(z);
            z = num_values(c, R, M_DELTA, NULL, &m);
            if (!z) goto done;
            double bd = planes_bits(z, m, &w);
            free(z);
            if (bd < best * 0.97) { best = bd; mode = M_DELTA; }
            for (unsigned q = 1; q <= 7 && q <= ncol; q++) {
                unsigned s = (ncol - q) & 7;
                if (colid[s] == 255 || cols[s].S != c->S) continue;
                z = num_values(c, R, M_KEY, &cols[s], &m);
                if (!z) goto done;
                double bk = planes_bits(z, m, &w);
                free(z);
                if (bk < best * 0.9) { best = bk; mode = M_KEY; keyslot = (int)s; }
            }
            /* typed against text on a sample */
            numst ns; memset(&ns, 0, sizeof ns);
            bufw tx; memset(&tx, 0, sizeof tx);
            form = F_NUM;
            if (fm == 0 || fm == 1) {
                if (num_build(&cx, j, c, rs, mode, keyslot >= 0 ? &cols[keyslot] : NULL, &ns) < 0) { numst_free(&ns); goto done; }
                text_build(&cx, j, rs, &tx);
                size_t st = trial_sz(ns.val.p ? ns.val.p : (uint8_t *)"", ns.val.n) + trial_sz(ns.cls.p ? ns.cls.p : (uint8_t *)"", ns.cls.n) + trial_sz(ns.scl.p ? ns.scl.p : (uint8_t *)"", ns.scl.n) + trial_sz(ns.strs.p ? ns.strs.p : (uint8_t *)"", ns.strs.n);
                size_t tt = trial_sz(tx.p, tx.n);
#ifdef CSVT_DEBUG
                if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u num mode %d S %u nnum %zu/%zu sample typed %zu text %zu\n", j, mode, c->S, c->nnum, R, st, tt);
#endif
                if (fm == 0 && st >= tt) form = F_TEXT;
            }
            if (fm == 3) form = F_TEXT;
            numst_free(&ns); free(tx.p);
        } else if (fm != 3) {
            dictst ds; memset(&ds, 0, sizeof ds);
            int dr = dict_build(&cx, j, rs, &ds);
            if (dr < 0) { dictst_free(&ds); goto done; }
            if (dr == 1 && (fm == 1 || ds.card * 2 <= rs)) {
                bufw tx; memset(&tx, 0, sizeof tx);
                text_build(&cx, j, rs, &tx);
                size_t st = trial_sz(ds.dict.p, ds.dict.n) + trial_sz(ds.idx.p, ds.idx.n), tt = trial_sz(tx.p, tx.n);
#ifdef CSVT_DEBUG
                if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u dict card %u sample typed %zu text %zu\n", j, ds.card, st, tt);
#endif
                if (fm == 1 || st < tt) form = F_DICT;
                free(tx.p);
            }
            dictst_free(&ds);
        }
        bw_var(&mt, tl);
        if (form == F_TEXT) {
            bufw tx; memset(&tx, 0, sizeof tx);
            text_build(&cx, j, R, &tx);
            bw_byte(&mt, F_TEXT);
            sl_add(&sl, &tx, 0);
        } else if (form == F_DICT) {
            dictst ds; memset(&ds, 0, sizeof ds);
            int dr = dict_build(&cx, j, R, &ds);
            if (dr < 0) { dictst_free(&ds); goto done; }
            if (dr == 0) { /* the full column has too many distinct fields: text */
                bufw tx; memset(&tx, 0, sizeof tx);
                text_build(&cx, j, R, &tx);
                bw_byte(&mt, F_TEXT);
                sl_add(&sl, &tx, 0);
            } else {
                bw_byte(&mt, F_DICT); bw_var(&mt, ds.card); bw_byte(&mt, ds.w);
                sl_add(&sl, &ds.dict, 0); sl_add(&sl, &ds.idx, 1);
            }
            dictst_free(&ds);
        } else {
            numst ns; memset(&ns, 0, sizeof ns);
            if (num_build(&cx, j, c, R, mode, mode == M_KEY ? &cols[keyslot] : NULL, &ns) < 0) { numst_free(&ns); goto done; }
            bw_byte(&mt, F_NUM); bw_byte(&mt, ns.flags); bw_byte(&mt, c->S); bw_byte(&mt, mode);
            if (mode == M_KEY) bw_var(&mt, colid[keyslot]);
            bw_var(&mt, ns.rn); bw_byte(&mt, ns.w);
            sl_add(&sl, &ns.val, 1);
            if (ns.flags & 1) sl_add(&sl, &ns.cls, 1);
            if (ns.flags & 2) sl_add(&sl, &ns.scl, 1);
            if (ns.flags & 4) sl_add(&sl, &ns.strs, 0);
            numst_free(&ns);
        }
        if (form == F_NUM) { colid[ncol & 7] = j; ncol++; }
        else colid[ncol & 7] = 255;
        if (sl.fail || mt.fail || sl.n > CSVT_MAXST) goto done;
    }
    /* meta: stream table, then the rest */
    bw_var(&meta, sl.n);
    for (unsigned i = 0; i < sl.n; i++) bw_var(&meta, sl.v[i].n);
    bw_put(&meta, mt.p, mt.n);
    if (meta.fail) goto done;
    o->meta = meta.p; o->meta_n = meta.n; o->st = sl.v; o->nst = sl.n;
    meta.p = NULL; sl.v = NULL;
    rc = 1;
    {   /* the decoder must reproduce the input */
        const uint8_t **sp = (const uint8_t **)malloc(o->nst * sizeof *sp);
        size_t *sn = (size_t *)malloc(o->nst * sizeof *sn);
        uint8_t *chk = (uint8_t *)malloc(n);
        if (!sp || !sn || !chk) { free(sp); free(sn); free(chk); rc = -1; goto done; }
        for (unsigned i = 0; i < o->nst; i++) { sp[i] = o->st[i].p; sn[i] = o->st[i].n; }
        int dr = csvt_decode(o->meta, o->meta_n, sp, sn, chk, n);
        int same = dr == 0 && !memcmp(chk, in, n);
        free(sp); free(sn); free(chk);
        if (!same) {
#ifdef CSVT_DEBUG
            fprintf(stderr, "csvt: verification failed (decode %d)\n", dr);
#endif
            rc = 0;
        }
    }
done:
    if (rc != 1) csvt_free(o);
    for (unsigned k = 0; k < 8; k++) { free(cols[k].cls); free(cols[k].sc); free(cols[k].mv); }
    if (sl.v) { for (unsigned i = 0; i < sl.n; i++) free(sl.v[i].p); free(sl.v); }
    free(meta.p); free(mt.p);
    cx_free(&cx);
    return rc;
}

void csvt_free(csvt_out *o) {
    if (o->st) for (unsigned i = 0; i < o->nst; i++) free(o->st[i].p);
    free(o->st); free(o->meta);
    memset(o, 0, sizeof *o);
}

/* ---- decoder ---- */
int csvt_streams(const uint8_t *meta, size_t meta_n, unsigned *nst, size_t *rawlen) {
    rdr r = { meta, meta_n, 0, 0 };
    uint64_t k = rd_var(&r);
    if (r.bad || k < 1 || k > CSVT_MAXST) return -1;
    for (uint64_t i = 0; i < k; i++) { uint64_t v = rd_var(&r); if (r.bad || v > 0xFFFFFFF0u) return -1; rawlen[i] = (size_t)v; }
    *nst = (unsigned)k;
    return 0;
}

typedef struct { uint8_t *p; size_t n; } tbuf; /* a column's fields, each with its '\n' */

int csvt_decode(const uint8_t *meta, size_t meta_n, const uint8_t *const *st, const size_t *stn, uint8_t *out, size_t n) {
    unsigned nst;
    size_t rawlen[CSVT_MAXST];
    if (csvt_streams(meta, meta_n, &nst, rawlen) < 0) return -1;
    for (unsigned i = 0; i < nst; i++) if (stn[i] != rawlen[i]) return -1;
    rdr r = { meta, meta_n, 0, 0 };
    rd_var(&r);
    for (unsigned i = 0; i < nst; i++) rd_var(&r);
    unsigned delim = rd_byte(&r);
    uint64_t C = rd_var(&r), R = rd_var(&r), E = rd_var(&r), hl = rd_var(&r), tl = rd_var(&r);
    if (r.bad || C < 2 || C > CSVT_MAXC || R < 1 || R > n || E > n || hl > n || tl > n) return -1;
    const uint8_t *misc = st[0];
    size_t mn = stn[0];
    if (hl + tl > mn) return -1;
    tbuf col[CSVT_MAXC];
    uint8_t own[CSVT_MAXC];
    int64_t *keyv[CSVT_MAXC]; /* values of numeric columns used as keys (found out lazily: all numeric columns keep theirs when a later column keys on it) */
    uint8_t *keyc[CSVT_MAXC];
    memset(own, 1, sizeof own); memset(col, 0, sizeof col); memset(keyv, 0, sizeof keyv); memset(keyc, 0, sizeof keyc);
    size_t *eo = NULL, *el = NULL, *eg = NULL;
    int rc = -1;
    size_t sumtl = 0;
    unsigned si = 1;
    /* exceptions */
    eo = (size_t *)malloc((E + 1) * sizeof *eo); el = (size_t *)malloc((E + 1) * sizeof *el); eg = (size_t *)malloc((E + 1) * sizeof *eg);
    if (!eo || !el || !eg) goto done;
    {
        rdr mr = { misc, mn, hl + tl, 0 };
        size_t excb = 0, sg = 0;
        for (uint64_t e = 0; e < E; e++) {
            uint64_t g = rd_var(&mr);
            if (mr.bad) goto done;
            const uint8_t *q = memchr(misc + mr.o, '\n', mn - mr.o);
            if (!q) goto done;
            eg[e] = (size_t)g; eo[e] = mr.o; el[e] = (size_t)(q - misc) - mr.o;
            mr.o = (size_t)(q - misc) + 1;
            excb += el[e] + 1; sg += (size_t)g;
            if (g > R || sg > R) goto done;
        }
        if (mr.o != mn) goto done;
        if (hl + tl + excb > n) goto done;
    }
    for (unsigned j = 0; j < C; j++) {
        uint64_t tlen = rd_var(&r);
        unsigned form = rd_byte(&r);
        if (r.bad || tlen > n) goto done;
        sumtl += (size_t)tlen;
        if (sumtl > n) goto done;
        if (form == F_TEXT) {
            if (si >= nst || stn[si] != tlen) goto done;
            const uint8_t *tp = st[si];
            si++;
            size_t cnt = 0; /* exactly R fields */
            for (size_t i = 0; i < tlen; i++) cnt += tp[i] == '\n';
            if (cnt != R || tp[tlen - 1] != '\n') goto done;
            col[j].p = (uint8_t *)tp; own[j] = 0; /* read only: not freed */
        } else if (form == F_DICT) {
            uint64_t card = rd_var(&r);
            unsigned w = rd_byte(&r);
            if (r.bad || card < 1 || card > 65536 || w != (card > 256 ? 2u : 1u) || si + 2 > nst) goto done;
            const uint8_t *dp = st[si]; size_t dn = stn[si];
            const uint8_t *ip = st[si + 1];
            if (stn[si + 1] != R * w) goto done;
            si += 2;
            uint32_t *eo2 = (uint32_t *)malloc(card * sizeof *eo2), *el2 = (uint32_t *)malloc(card * sizeof *el2);
            if (!eo2 || !el2) { free(eo2); free(el2); goto done; }
            size_t pos = 0; uint64_t k = 0;
            while (pos < dn && k < card) {
                const uint8_t *q = memchr(dp + pos, '\n', dn - pos);
                if (!q) break;
                eo2[k] = (uint32_t)pos; el2[k] = (uint32_t)((size_t)(q - dp) - pos); pos = (size_t)(q - dp) + 1; k++;
            }
            if (k != card || pos != dn) { free(eo2); free(el2); goto done; }
            col[j].p = (uint8_t *)malloc((size_t)tlen + 1);
            if (!col[j].p) { free(eo2); free(el2); goto done; }
            size_t o2 = 0;
            for (size_t i = 0; i < R; i++) {
                unsigned id = ip[i] | (w == 2 ? (unsigned)ip[R + i] << 8 : 0u);
                if (id >= card || o2 + el2[id] + 1 > tlen) { free(eo2); free(el2); goto done; }
                memcpy(col[j].p + o2, dp + eo2[id], el2[id]); o2 += el2[id]; col[j].p[o2++] = '\n';
            }
            free(eo2); free(el2);
            if (o2 != tlen) goto done;
        } else if (form == F_NUM) {
            unsigned flags = rd_byte(&r), S = rd_byte(&r), mode = rd_byte(&r);
            uint64_t key = 0;
            if (mode == M_KEY) key = rd_var(&r);
            uint64_t rn = rd_var(&r);
            unsigned w = rd_byte(&r);
            if (r.bad || flags > 7 || S > 9 || mode > M_KEY || w < 1 || w > 8 || rn > R) goto done;
            if (mode == M_KEY && (key >= j || !keyv[key])) goto done;
            if (si >= nst) goto done;
            const uint8_t *vp = st[si];
            if (stn[si] != rn * w) goto done;
            si++;
            const uint8_t *cp = NULL, *sp = NULL, *strp = NULL; size_t strn = 0;
            if (flags & 1) { if (si >= nst || stn[si] != R) goto done; cp = st[si++]; }
            else if (rn != R) goto done;
            if (flags & 2) { if (si >= nst || stn[si] != rn) goto done; sp = st[si++]; }
            if (flags & 4) { if (si >= nst) goto done; strp = st[si]; strn = stn[si]; si++; }
            col[j].p = (uint8_t *)malloc((size_t)tlen + 32);
            if (!col[j].p) goto done;
            /* does a later column key on this one? the meta is parsed in order, so keep the values of every numeric column
             * when the encoder can use them: it records nothing, so keep them for the 8 most recent numeric columns */
            int64_t *kv = (int64_t *)malloc(R * sizeof(int64_t));
            uint8_t *kc = (uint8_t *)malloc(R);
            if (!kv || !kc) { free(kv); free(kc); goto done; }
            size_t o2 = 0, ri = 0, strpos = 0;
            uint64_t prev = 0;
            for (size_t i = 0; i < R; i++) {
                unsigned c = cp ? cp[i] : CL_NUM;
                kc[i] = (uint8_t)c;
                if (c == CL_NUM) {
                    if (ri >= rn) { free(kv); free(kc); goto done; }
                    uint64_t z = 0;
                    for (unsigned p = 0; p < w; p++) z |= (uint64_t)vp[p * rn + ri] << (8 * p);
                    uint64_t pred = mode == M_DELTA ? prev : mode == M_KEY ? (keyc[key][i] == CL_NUM ? (uint64_t)keyv[key][i] : prev) : 0;
                    uint64_t v = zz_dec(z, pred);
                    prev = v;
                    kv[i] = (int64_t)v;
                    unsigned t = sp ? sp[ri] : 0;
                    if (t > S) { free(kv); free(kc); goto done; }
                    ri++;
                    if (o2 + 24 > tlen + 32) { free(kv); free(kc); goto done; }
                    o2 += fmt_num(col[j].p + o2, (int64_t)v, S, t);
                    col[j].p[o2++] = '\n';
                } else if (c == CL_EMPTY) {
                    if (o2 + 1 > tlen + 32) { free(kv); free(kc); goto done; }
                    col[j].p[o2++] = '\n';
                } else if (c == CL_STR) {
                    const uint8_t *q = strp && strpos < strn ? memchr(strp + strpos, '\n', strn - strpos) : NULL;
                    if (!q) { free(kv); free(kc); goto done; }
                    size_t sl2 = (size_t)(q - strp) - strpos + 1;
                    if (o2 + sl2 > tlen + 32) { free(kv); free(kc); goto done; }
                    memcpy(col[j].p + o2, strp + strpos, sl2); o2 += sl2; strpos += sl2;
                } else { free(kv); free(kc); goto done; }
            }
            if (ri != rn || strpos != strn || o2 != tlen) { free(kv); free(kc); goto done; }
            keyv[j] = kv; keyc[j] = kc;
            /* free keys that fell out of the ring of 8 numeric columns */
            {
                unsigned cnt = 0;
                for (unsigned q = j + 1; q-- > 0;) if (keyv[q]) { if (++cnt > 8) { free(keyv[q]); free(keyc[q]); keyv[q] = NULL; keyc[q] = NULL; } }
            }
        } else goto done;
        col[j].n = (size_t)tlen;
    }
    if (si != nst) goto done;
    /* the output: head, rows (with the exceptions in place), tail */
    if (hl + tl + sumtl > n) goto done;
    {
        size_t excb = 0;
        for (uint64_t e = 0; e < E; e++) excb += el[e] + 1;
        if (hl + tl + excb + sumtl != n) goto done;
        size_t o = 0;
        memcpy(out, misc, hl); o = hl;
        const uint8_t *cur[CSVT_MAXC];
        for (unsigned j = 0; j < C; j++) cur[j] = col[j].p;
        size_t rowsdone = 0;
        for (uint64_t e = 0; e <= E; e++) {
            size_t rows = e < E ? eg[e] : (size_t)R - rowsdone;
            for (size_t i = 0; i < rows; i++) {
                for (unsigned j = 0; j < C; j++) {
                    const uint8_t *q = cur[j];
                    uint8_t c;
                    while ((c = *q++) != '\n') out[o++] = c;
                    cur[j] = q;
                    out[o++] = j + 1 < C ? (uint8_t)delim : (uint8_t)'\n';
                }
            }
            rowsdone += rows;
            if (e < E) { memcpy(out + o, misc + eo[e], el[e]); o += el[e]; out[o++] = '\n'; }
        }
        if (rowsdone != R) goto done;
        memcpy(out + o, misc + hl, tl); o += tl;
        if (o != n) goto done;
    }
    rc = 0;
done:
    for (unsigned j = 0; j < C && j < CSVT_MAXC; j++) { if (own[j]) free(col[j].p); free(keyv[j]); free(keyc[j]); }
    free(eo); free(el); free(eg);
    return rc;
}
