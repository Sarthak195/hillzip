/* csvt.c: typed delimited text (see csvt.h).
 *
 * Column forms (form byte, then parameters in the meta; bit 7 of the form byte: the column is predicted, see below):
 *   0 text: the fields, each followed by '\n', one stream.
 *   1 dict: varint card, byte w (1 or 2); streams: the distinct fields ('\n' terminated, first appearance order), then
 *           the index plane(s) (w bytes per row, plane 0 first).
 *   2 num:  byte flags (1 class stream, 2 scale stream, 4 strings stream), byte S | kind << 4 (S: decimals of the stored
 *           mantissa; kind 0 decimals, 1 to 14 date and time formats, 15 prefix + digits + suffix), byte mode, kind 15:
 *           byte prefix length, prefix, byte suffix length, suffix, byte zero-padding width; mode 0 absolute (then a varint
 *           zigzag of the smallest value; the values are the distance from it), 1 delta to the previous number of the
 *           column, 2 delta to the number of an earlier column (varint column), 3 to 5 the value predicted from two
 *           earlier columns of the row: product, sum, difference (varint columns, byte scale of each); varint Rn
 *           (numbers), byte w; streams: w planes of Rn bytes of the (zigzag) values, then the class stream (one byte per
 *           row: 0 number, 1 empty, 2 string), the scale stream (per number the count of trailing zeros of the mantissa
 *           that the field does not show), the strings ('\n' terminated, one per class 2 row). A decimal is
 *           -?(0|[1-9][0-9]*)(\.[0-9]{1,9})? of at most 18 digits, not -0.
 *   3 hex:  fields of one template (hex digits at some positions, a literal elsewhere), the digits packed 4 bits each:
 *           byte flags (1 class, 4 strings), byte L, L template bytes (0: digit, else the literal), byte upper, varint Rn;
 *           streams: the packed digits, the class bytes, the strings.
 * A predicted column (bit 7): varint key column, varint Rr, varint reduced text length, byte (0, or 1 + the scale of the
 * column's numbers, kept for the columns that predict from them), then the form's own parameters for the Rr rows whose
 * field is not the field this column had the last time the key column showed the same field; a stream of one byte per
 * row (1: the predicted field) comes first.
 * Arithmetic on the values wraps (uint64), so any 64-bit sequence round-trips. The encoder checks its own output with
 * the decoder before it hands it over. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "csvt.h"
#include "hz.h"

#ifdef CSVT_DEBUG
#include <stdio.h>
#endif

enum { F_TEXT = 0, F_DICT = 1, F_NUM = 2, F_HEX = 3 };
enum { M_ABS = 0, M_DELTA = 1, M_KEY = 2, M_PROD = 3, M_SUM = 4, M_DIFF = 5 }; /* PROD, SUM, DIFF: the prediction is made from two earlier columns of the row */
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

/* prediction of a value at scale S from two numbers a (scale s1) and b (scale s2) of the same row */
static uint64_t pair_pred(int mode, int64_t a, int64_t b, unsigned s1, unsigned s2, unsigned S) {
    if (mode == M_SUM) return (uint64_t)a + (uint64_t)b;
    if (mode == M_DIFF) return (uint64_t)a - (uint64_t)b;
    __int128 p = (__int128)a * (__int128)b;
    unsigned sh = s1 + s2;
    if (sh > S) {
        __int128 dv = (__int128)P10[sh - S];
        p = (p >= 0 ? p + dv / 2 : p - dv / 2) / dv;
    } else p *= (__int128)P10[S - sh];
    return (uint64_t)(int64_t)p;
}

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

/* ---- dates ----
 * Kinds: 1 YYYY-MM-DD (the value is the day number), 2 YYYY-MM-DD HH:MM:SS, 3 YYYY-MM-DDTHH:MM:SS, 4 YYYY-MM-DDTHH:MM:SSZ
 * (the value is seconds since 1970-01-01; years 1 to 9999, only valid dates and times). */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
static void civil_from_days(int64_t z, int64_t *y, unsigned *m, unsigned *d) {
    z += 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y0 = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = y0 + (*m <= 2);
}
/* Formats of the date kinds: Y year (4 digits), M month, D day, h hour, m minute, s second (2 digits each); other characters
 * are literals. The value is the day number (dates), the seconds since 1970-01-01 (date and time), or the seconds of the
 * day (times). Years 1 to 9999, valid dates and times only. */
#define DT_NKIND 14
static const char *const DT_FMT[DT_NKIND + 1] = { "", "YYYY-MM-DD", "YYYY-MM-DD hh:mm:ss", "YYYY-MM-DDThh:mm:ss", "YYYY-MM-DDThh:mm:ssZ",
    "YYYY-MM-DD hh:mm", "MM/DD/YYYY", "DD/MM/YYYY", "YYYY/MM/DD", "DD-MM-YYYY", "YYYYMMDD", "hh:mm:ss", "hh:mm", "MM/DD/YYYY hh:mm:ss", "DD/MM/YYYY hh:mm:ss" };
static unsigned DT_LEN[DT_NKIND + 1];
static int dt_init_done;
static void dt_init(void) {
    if (dt_init_done) return;
    for (unsigned k = 1; k <= DT_NKIND; k++) DT_LEN[k] = (unsigned)strlen(DT_FMT[k]);
    dt_init_done = 1;
}
static int dig2(const uint8_t *p, unsigned *v) { if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9') return 0; *v = (unsigned)(p[0] - '0') * 10 + (unsigned)(p[1] - '0'); return 1; }
static int classify_dt(const uint8_t *p, size_t len, unsigned kind, int64_t *val) {
    if (!len) return CL_EMPTY;
    dt_init();
    if (len != DT_LEN[kind]) return CL_STR;
    const char *f = DT_FMT[kind];
    unsigned y = 0, mo = 1, d = 1, hh = 0, mi = 0, ss = 0, t;
    int hasd = 0, hast = 0;
    for (size_t i = 0; i < len;) {
        switch (f[i]) {
        case 'Y': { unsigned a, b; if (!dig2(p + i, &a) || !dig2(p + i + 2, &b)) return CL_STR; y = a * 100 + b; i += 4; hasd = 1; break; }
        case 'M': if (!dig2(p + i, &mo)) return CL_STR; i += 2; break;
        case 'D': if (!dig2(p + i, &d)) return CL_STR; i += 2; break;
        case 'h': if (!dig2(p + i, &hh)) return CL_STR; i += 2; hast = 1; break;
        case 'm': if (!dig2(p + i, &mi)) return CL_STR; i += 2; break;
        case 's': if (!dig2(p + i, &ss)) return CL_STR; i += 2; break;
        default: if (p[i] != (uint8_t)f[i]) return CL_STR; i++; break;
        }
    }
    (void)t;
    if (hh > 23 || mi > 59 || ss > 59) return CL_STR;
    if (hasd) {
        static const unsigned dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (y < 1 || mo < 1 || mo > 12 || d < 1) return CL_STR;
        unsigned md = dim[mo - 1] + (mo == 2 && (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)));
        if (d > md) return CL_STR;
        int64_t days = days_from_civil(y, mo, d);
        *val = hast ? days * 86400 + (int64_t)(hh * 3600 + mi * 60 + ss) : days;
    } else *val = (int64_t)(hh * 3600 + mi * 60 + ss);
    return CL_NUM;
}
/* writes the field of value v; returns its length, or 0 when v is not a valid value of that kind */
static size_t fmt_dt(uint8_t *out, int64_t v, unsigned kind) {
    dt_init();
    const char *f = DT_FMT[kind];
    int hasd = 0, hast = 0;
    for (const char *q = f; *q; q++) { hasd |= *q == 'Y'; hast |= *q == 'h'; }
    int64_t days = 0, y = 0;
    unsigned sod = 0, m = 1, d = 1;
    if (hasd) {
        days = v;
        if (hast) { days = v >= 0 ? v / 86400 : -((-v + 86399) / 86400); sod = (unsigned)(v - days * 86400); }
        if (days < -719162 || days > 2932896) return 0; /* years 1 to 9999 */
        civil_from_days(days, &y, &m, &d);
        if (y < 1 || y > 9999) return 0;
    } else {
        if (v < 0 || v > 86399) return 0;
        sod = (unsigned)v;
    }
    unsigned hh = sod / 3600, mi = sod / 60 % 60, ss = sod % 60;
    size_t o = 0;
    for (const char *q = f; *q;) {
        switch (*q) {
        case 'Y': out[o] = (uint8_t)('0' + y / 1000); out[o + 1] = (uint8_t)('0' + y / 100 % 10); out[o + 2] = (uint8_t)('0' + y / 10 % 10); out[o + 3] = (uint8_t)('0' + y % 10); o += 4; q += 4; break;
        case 'M': out[o] = (uint8_t)('0' + m / 10); out[o + 1] = (uint8_t)('0' + m % 10); o += 2; q += 2; break;
        case 'D': out[o] = (uint8_t)('0' + d / 10); out[o + 1] = (uint8_t)('0' + d % 10); o += 2; q += 2; break;
        case 'h': out[o] = (uint8_t)('0' + hh / 10); out[o + 1] = (uint8_t)('0' + hh % 10); o += 2; q += 2; break;
        case 'm': out[o] = (uint8_t)('0' + mi / 10); out[o + 1] = (uint8_t)('0' + mi % 10); o += 2; q += 2; break;
        case 's': out[o] = (uint8_t)('0' + ss / 10); out[o + 1] = (uint8_t)('0' + ss % 10); o += 2; q += 2; break;
        default: out[o++] = (uint8_t)*q++; break;
        }
    }
    return o;
}

/* ---- numbers with a fixed prefix and suffix (kind 15): prefix, digits (zero padded to at least W), suffix ---- */
typedef struct { uint8_t pre[24], suf[24]; unsigned prel, sufl, W; } affix;
#define KIND_AFFIX 15
static unsigned ndigits(uint64_t v) { unsigned n = 1; while (v >= 10) { v /= 10; n++; } return n; }
static int classify_af(const uint8_t *p, size_t len, const affix *af, int64_t *val) {
    if (!len) return CL_EMPTY;
    if (len < af->prel + af->sufl + 1 || len - af->prel - af->sufl > 18) return CL_STR;
    if (memcmp(p, af->pre, af->prel) || memcmp(p + len - af->sufl, af->suf, af->sufl)) return CL_STR;
    size_t L = len - af->prel - af->sufl;
    uint64_t v = 0;
    for (size_t i = 0; i < L; i++) { unsigned d = (unsigned)(p[af->prel + i] - '0'); if (d > 9) return CL_STR; v = v * 10 + d; }
    unsigned nd = ndigits(v);
    if (L != (af->W > nd ? af->W : nd)) return CL_STR;
    *val = (int64_t)v;
    return CL_NUM;
}
static size_t fmt_af(uint8_t *out, int64_t v, const affix *af) {
    if (v < 0) return 0;
    uint64_t a = (uint64_t)v;
    unsigned nd = ndigits(a), L = af->W > nd ? af->W : nd;
    size_t o = 0;
    memcpy(out, af->pre, af->prel); o = af->prel;
    for (unsigned i = L; i > 0; i--) { out[o + i - 1] = (uint8_t)('0' + a % 10); a /= 10; }
    o += L;
    memcpy(out + o, af->suf, af->sufl);
    return o + af->sufl;
}
/* the shape of the first non-empty field (around its last or its first digit run); the candidate that fits more of the
 * first fields wins. Returns 1 with af filled. */
static int sniff_af(const uint8_t *in, const uint32_t *fs, const uint32_t *fe, size_t R, affix *af) {
    size_t i0 = 0;
    while (i0 < R && fs[i0] == fe[i0]) i0++;
    if (i0 == R) return 0;
    const uint8_t *f = in + fs[i0];
    size_t len = fe[i0] - fs[i0];
    int bestn = -1;
    for (int pass = 0; pass < 2; pass++) {
        size_t a = len, b = len;
        if (pass == 0) { /* last digit run */
            size_t e = len;
            while (e > 0 && !(f[e - 1] >= '0' && f[e - 1] <= '9')) e--;
            if (!e) continue;
            size_t s = e;
            while (s > 0 && f[s - 1] >= '0' && f[s - 1] <= '9') s--;
            a = s; b = e;
        } else { /* first digit run */
            size_t s = 0;
            while (s < len && !(f[s] >= '0' && f[s] <= '9')) s++;
            if (s == len) continue;
            size_t e = s;
            while (e < len && f[e] >= '0' && f[e] <= '9') e++;
            a = s; b = e;
        }
        if (a > 24 || len - b > 24 || b - a > 18) continue;
        affix t;
        t.prel = (unsigned)a; t.sufl = (unsigned)(len - b);
        memcpy(t.pre, f, a); memcpy(t.suf, f + b, len - b);
        t.W = b - a > 1 && f[a] == '0' ? (unsigned)(b - a) : 0;
        int cnt = 0;
        for (size_t i = i0; i < R && i < i0 + 64; i++) { int64_t x; cnt += classify_af(in + fs[i], fe[i] - fs[i], &t, &x) == CL_NUM; }
        if (cnt > bestn) { bestn = cnt; *af = t; }
    }
    return bestn >= 8;
}

/* ---- parsing the lines ---- */
typedef struct {
    const uint8_t *in; size_t n;
    unsigned delim, C, crlf, sp; /* crlf: every line ends with CR LF; the CR is not part of the last field. sp: a space follows every delimiter, and is not part of the field */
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
#define FE(cx, r, j) ((cx)->fst[(size_t)(r) * ((cx)->C + 1) + (j) + 1] - 1 - ((j) + 1 < (cx)->C ? (cx)->sp : 0))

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
    {   /* CRLF line ends: the first lines all have one */
        size_t i = b0; unsigned k = 0, nc = 0;
        while (i < e && k < 32) {
            const uint8_t *q = memchr(p + i, '\n', e - i);
            size_t le = (size_t)(q - p);
            nc += le > i && p[le - 1] == '\r';
            k++; i = le + 1;
        }
        cx->crlf = nc == k;
    }
    static const uint8_t dl[] = { ',', '\t', ';', '|' };
    unsigned bestd = 0, bestc = 0, bestm = 0;
    for (unsigned d = 0; d < sizeof dl; d++) {
        size_t i = b0;
        unsigned c0 = 0, m = 0, ns = 0;
        while (i < e && ns < 256) {
            const uint8_t *q = memchr(p + i, '\n', e - i);
            size_t le = (size_t)(q - p);
            int okl = !cx->crlf || (le > i && p[le - 1] == '\r');
            unsigned c = okl ? split_line(p, i, le - cx->crlf, dl[d], NULL, CSVT_MAXC) : 0;
            if (ns == 0) c0 = c;
            if (c && c == c0) m++;
            ns++; i = le + 1;
        }
        if (c0 < 2 || m * 10 < ns * 9) continue;
        if (m > bestm || (m == bestm && c0 > bestc)) { bestd = dl[d]; bestc = c0; bestm = m; }
    }
    if (!bestd) return 0;
    cx->delim = bestd; cx->C = bestc;
    {   /* a space after every delimiter, in the first lines */
        size_t i = b0; unsigned k = 0, ok = 0;
        uint32_t st[CSVT_MAXC + 1];
        while (i < e && k < 32) {
            const uint8_t *q = memchr(p + i, '\n', e - i);
            size_t le = (size_t)(q - p);
            int okl = !cx->crlf || (le > i && p[le - 1] == '\r');
            unsigned cc = okl ? split_line(p, i, le - cx->crlf, bestd, st, bestc) : 0;
            int all = cc == bestc;
            for (unsigned j = 1; all && j < bestc; j++) all = p[st[j]] == ' ';
            ok += all; k++; i = le + 1;
        }
        cx->sp = ok == k && k > 0;
    }
    if (L > 4000000 || (double)L * (bestc + 1) * 4.0 > 8e8) return 0; /* memory: the field offsets and the column analyses */
    cx->fst = (uint32_t *)malloc(L * (bestc + 1) * sizeof(uint32_t));
    cx->eo = (size_t *)malloc(L * sizeof(size_t)); cx->el = (size_t *)malloc(L * sizeof(size_t)); cx->eg = (size_t *)malloc(L * sizeof(size_t));
    if (!cx->fst || !cx->eo || !cx->el || !cx->eg) return -1;
    size_t R = 0, E = 0, gap = 0, excb = 0;
    for (size_t i = b0; i < e;) {
        const uint8_t *q = memchr(p + i, '\n', e - i);
        size_t le = (size_t)(q - p);
        uint32_t *st = cx->fst + R * (bestc + 1);
        int okl = !cx->crlf || (le > i && p[le - 1] == '\r');
        unsigned c = okl ? split_line(p, i, le - cx->crlf, bestd, st, bestc) : 0;
        if (c == bestc && cx->sp) { /* every field after the first starts with the space */
            for (unsigned j = 1; j < bestc; j++) if (p[st[j]] != ' ') { c = 0; break; }
            for (unsigned j = 1; c == bestc && j < bestc; j++) st[j]++;
        }
        if (c == bestc) { st[bestc] = (uint32_t)(le + 1 - cx->crlf); R++; gap++; }
        else { cx->eo[E] = i; cx->el[E] = le - i; cx->eg[E] = gap; E++; gap = 0; excb += le - i + 1; }
        i = le + 1;
    }
    cx->R = R; cx->E = E;
    if (R < 48 || E * 16 > R || excb > n / 4) return 0;
    return 1;
}

/* ---- column views ----
 * A view is a column of the table seen through a list of rows (the rows a column's predictor missed), or all rows. */
typedef struct { const cx_t *cx; unsigned j; size_t n; const uint32_t *rows; } cview;
static inline uint32_t vs(const cview *v, size_t i) { return FS(v->cx, v->rows ? v->rows[i] : i, v->j); }
static inline uint32_t ve(const cview *v, size_t i) { return FE(v->cx, v->rows ? v->rows[i] : i, v->j); }

/* ---- column analysis ---- */
typedef struct {
    uint8_t *cls, *sc;  /* per view row */
    int64_t *mv;        /* mantissa at the column's scale S */
    unsigned S, dt;     /* dt: date kind (csvt dates), KIND_AFFIX, 0 for decimals */
    affix af;
    size_t nnum, nempty;
} col_t;

static void col_analyse(const cview *v, col_t *c, unsigned dt) {
    size_t R = v->n;
    unsigned S = 0;
    c->nnum = c->nempty = 0; c->dt = dt;
    for (size_t r = 0; r < R; r++) {
        uint32_t a = vs(v, r), b = ve(v, r);
        int64_t m = 0; unsigned s = 0;
        int k = dt == KIND_AFFIX ? classify_af(v->cx->in + a, b - a, &c->af, &m) : dt ? classify_dt(v->cx->in + a, b - a, dt, &m) : classify(v->cx->in + a, b - a, &m, &s);
        c->cls[r] = (uint8_t)k;
        if (k == CL_NUM) { c->mv[r] = m; c->sc[r] = (uint8_t)s; if (s > S) S = s; c->nnum++; }
        else if (k == CL_EMPTY) c->nempty++;
    }
    c->S = S;
    for (size_t r = 0; r < R && !dt; r++) {
        if (c->cls[r] != CL_NUM || c->sc[r] == S) continue;
        unsigned d = S - c->sc[r];
        int64_t m = c->mv[r];
        uint64_t a = m < 0 ? 0 - (uint64_t)m : (uint64_t)m;
        if (a > 999999999999999999ull / P10[d]) { c->cls[r] = CL_STR; c->nnum--; continue; }
        c->mv[r] = m * (int64_t)P10[d];
    }
}

/* ---- stream builders (rows [0, rs) of a view) ---- */
static void text_build(const cview *v, size_t rs, bufw *o) {
    for (size_t r = 0; r < rs; r++) { bw_put(o, v->cx->in + vs(v, r), ve(v, r) - vs(v, r)); bw_byte(o, '\n'); }
}

typedef struct { bufw val, cls, scl, strs; unsigned w, flags; size_t rn; uint64_t base; } numst;
static void numst_free(numst *o) { free(o->val.p); free(o->cls.p); free(o->scl.p); free(o->strs.p); memset(o, 0, sizeof *o); }

/* the zigzag values of the numbers of rows [0, rs) */
static uint64_t *num_values(const col_t *c, size_t rs, int mode, const col_t *key, const col_t *key2, size_t *cnt, uint64_t *basep) {
    size_t m = 0;
    for (size_t r = 0; r < rs; r++) m += c->cls[r] == CL_NUM;
    uint64_t *z = (uint64_t *)malloc((m ? m : 1) * sizeof *z);
    if (!z) return NULL;
    uint64_t prev = 0, base = 0;
    size_t i = 0;
    if (mode == M_ABS && m) { /* absolute values are coded as the distance from the column's smallest */
        int64_t mn = INT64_MAX;
        for (size_t r = 0; r < rs; r++) if (c->cls[r] == CL_NUM && c->mv[r] < mn) mn = c->mv[r];
        base = (uint64_t)mn;
    }
    if (basep) *basep = base;
    for (size_t r = 0; r < rs; r++) {
        if (c->cls[r] != CL_NUM) continue;
        uint64_t v = (uint64_t)c->mv[r], pred = 0;
        if (mode == M_ABS) { z[i++] = v - base; prev = v; continue; }
        if (mode == M_DELTA) pred = prev;
        else if (mode == M_KEY) pred = key->cls[r] == CL_NUM ? (uint64_t)key->mv[r] : prev;
        else if (mode >= M_PROD) pred = key->cls[r] == CL_NUM && key2->cls[r] == CL_NUM ? pair_pred(mode, key->mv[r], key2->mv[r], key->S, key2->S, c->S) : prev;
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

static int num_build(const cview *v, const col_t *c, size_t rs, int mode, const col_t *key, const col_t *key2, numst *o) {
    size_t m;
    uint64_t *z = num_values(c, rs, mode, key, key2, &m, &o->base);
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
            bw_put(&o->strs, v->cx->in + vs(v, r), ve(v, r) - vs(v, r)); bw_byte(&o->strs, '\n');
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

static uint64_t fnv(const uint8_t *s, size_t len) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < len; i++) h = (h ^ s[i]) * 1099511628211ull;
    return h ^ (h >> 29);
}

/* 1 built, 0 more than 65536 distinct fields, -1 out of memory */
static int dict_build(const cview *v, size_t rs, dictst *o) {
    size_t tsz = 1;
    while (tsz < 4 * (rs < 65537 ? rs : 65537)) tsz <<= 1;
    uint32_t *tab = (uint32_t *)calloc(tsz, sizeof *tab);
    uint32_t *eo = (uint32_t *)malloc(65536 * sizeof *eo), *el = (uint32_t *)malloc(65536 * sizeof *el);
    uint16_t *ids = (uint16_t *)malloc((rs ? rs : 1) * sizeof *ids);
    if (!tab || !eo || !el || !ids) { free(tab); free(eo); free(el); free(ids); return -1; }
    const uint8_t *in = v->cx->in;
    unsigned card = 0;
    int rc = 1;
    for (size_t r = 0; r < rs; r++) {
        const uint8_t *s = in + vs(v, r);
        size_t len = ve(v, r) - vs(v, r);
        size_t k = (size_t)fnv(s, len) & (tsz - 1);
        for (;;) {
            uint32_t t = tab[k];
            if (!t) {
                if (card >= 65536) { rc = 0; goto done; }
                tab[k] = card + 1; eo[card] = vs(v, r); el[card] = (uint32_t)len; ids[r] = (uint16_t)card; card++;
                bw_put(&o->dict, s, len); bw_byte(&o->dict, '\n');
                break;
            }
            if (el[t - 1] == len && !memcmp(in + eo[t - 1], s, len)) { ids[r] = (uint16_t)(t - 1); break; }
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
static size_t bsz(const bufw *b) { return b->n ? trial_sz(b->p, b->n) : 0; }
/* the cheaper of a quick LZ pass and the order-0 cost of each of the planes (what the static back end would pay) */
static size_t pcost(const bufw *b, unsigned planes) {
    if (!b->n) return 0;
    size_t lz = trial_sz(b->p, b->n);
    if (!planes || b->n % planes) return lz;
    size_t m = b->n / planes;
    uint32_t h[256];
    double bits = 0;
    for (unsigned p = 0; p < planes; p++) {
        memset(h, 0, sizeof h);
        for (size_t i = 0; i < m; i++) h[b->p[p * m + i]]++;
        for (unsigned s = 0; s < 256; s++) if (h[s]) bits -= h[s] * log2((double)h[s] / (double)m);
    }
    size_t est = (size_t)(bits / 8.0) + 24 * planes + 12;
    return est < lz ? est : lz;
}

#define SAMPLE_BYTES 16384
static size_t sample_rows(const cview *v) {
    size_t t = 0, r = 0;
    while (r < v->n && (t < SAMPLE_BYTES || r < 64)) { t += ve(v, r) - vs(v, r) + 1; r++; }
    return r;
}

/* ---- predictor: the value this column had the last time the key column showed the same field ---- */
typedef struct { const uint8_t *kp, *vp; uint32_t kl, vl; uint64_t h; } fde;
typedef struct { fde *t; size_t mask, cnt; } fdmap;
static int fdm_init(fdmap *m) { m->mask = 1023; m->cnt = 0; m->t = (fde *)calloc(m->mask + 1, sizeof(fde)); return m->t ? 0 : -1; }
static void fdm_free(fdmap *m) { free(m->t); m->t = NULL; }
static fde *fdm_find(fdmap *m, const uint8_t *k, size_t kl, uint64_t h) { /* the entry of key k, or the empty slot where it goes */
    size_t i = (size_t)h & m->mask;
    while (m->t[i].kp && !(m->t[i].h == h && m->t[i].kl == kl && !memcmp(m->t[i].kp, k, kl))) i = (i + 1) & m->mask;
    return &m->t[i];
}
static int fdm_set(fdmap *m, const uint8_t *k, size_t kl, uint64_t h, const uint8_t *vp, size_t vl) {
    fde *e = fdm_find(m, k, kl, h);
    if (!e->kp) {
        if ((m->cnt + 1) * 2 > m->mask + 1) { /* grow, then find again */
            fde *old = m->t; size_t on = m->mask + 1;
            m->t = (fde *)calloc(on * 2, sizeof(fde));
            if (!m->t) { m->t = old; return -1; }
            m->mask = on * 2 - 1;
            for (size_t i = 0; i < on; i++) if (old[i].kp) *fdm_find(m, old[i].kp, old[i].kl, old[i].h) = old[i];
            free(old);
            e = fdm_find(m, k, kl, h);
        }
        m->cnt++;
    }
    e->kp = k; e->kl = (uint32_t)kl; e->h = h; e->vp = vp; e->vl = (uint32_t)vl;
    return 0;
}

/* Over the first n rows: how often column j repeats the value it last had with the same field of column k. Fills flags
 * (1 = repeated) and the rows that missed, when given. Returns the hits, or -1 when out of memory. */
static long fd_scan(const cx_t *cx, unsigned j, unsigned k, size_t n, uint8_t *flags, uint32_t *miss, size_t *nmiss) {
    fdmap m;
    if (fdm_init(&m) < 0) return -1;
    long hits = 0;
    size_t nm = 0;
    for (size_t r = 0; r < n; r++) {
        const uint8_t *kp = cx->in + FS(cx, r, k), *vp = cx->in + FS(cx, r, j);
        size_t kl = FE(cx, r, k) - FS(cx, r, k), vl = FE(cx, r, j) - FS(cx, r, j);
        uint64_t h = fnv(kp, kl);
        fde *e = fdm_find(&m, kp, kl, h);
        int hit = e->kp && e->vl == vl && !memcmp(e->vp, vp, vl);
        hits += hit;
        if (flags) flags[r] = (uint8_t)hit;
        if (!hit && miss) miss[nm] = (uint32_t)r;
        nm += !hit;
        if (fdm_set(&m, kp, kl, h, vp, vl) < 0) { fdm_free(&m); return -1; }
    }
    if (nmiss) *nmiss = nm;
    fdm_free(&m);
    return hits;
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

/* ---- hexadecimal identifiers (form 3) ----
 * Fields of one template: a hex digit at some positions (4 bits each, packed, the digits of a row in K = ceil(H / 2) bytes)
 * and a fixed literal elsewhere (the dashes of a UUID). Meta: byte flags (1 class stream, 4 strings stream), byte L,
 * L template bytes (0: hex digit, else the literal), byte upper (letters are capitals), varint Rn. Streams: the packed
 * digits of the rows that fit, the class bytes, the strings. */
typedef struct { unsigned L, H, K, upper; uint8_t t[64]; } hexfmt;
static int hx_nib(unsigned c, unsigned upper) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (!upper && c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (upper && c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}
static int classify_hx(const uint8_t *p, size_t len, const hexfmt *hf, uint8_t *out) {
    if (!len) return CL_EMPTY;
    if (len != hf->L) return CL_STR;
    memset(out, 0, hf->K);
    unsigned nib = 0;
    for (unsigned i = 0; i < hf->L; i++) {
        if (hf->t[i] == 0) {
            int v = hx_nib(p[i], hf->upper);
            if (v < 0) return CL_STR;
            out[nib >> 1] = (uint8_t)(out[nib >> 1] | (unsigned)v << (4 * (nib & 1)));
            nib++;
        } else if (p[i] != hf->t[i]) return CL_STR;
    }
    return CL_NUM;
}
static void fmt_hx(uint8_t *out, const uint8_t *data, const hexfmt *hf) {
    unsigned nib = 0;
    for (unsigned i = 0; i < hf->L; i++) {
        if (hf->t[i]) { out[i] = hf->t[i]; continue; }
        unsigned v = (data[nib >> 1] >> (4 * (nib & 1))) & 15;
        out[i] = (uint8_t)(v < 10 ? '0' + v : (hf->upper ? 'A' : 'a') + v - 10);
        nib++;
    }
}
/* the template of the first non-empty field of the view; 1 when at least 90% of the first 64 fields fit it */
static int sniff_hx(const cview *v, hexfmt *hf) {
    size_t i0 = 0;
    while (i0 < v->n && ve(v, i0) == vs(v, i0)) i0++;
    if (i0 == v->n) return 0;
    const uint8_t *f = v->cx->in + vs(v, i0);
    size_t len = ve(v, i0) - vs(v, i0);
    if (len < 8 || len > 64) return 0;
    unsigned up = 0, lo = 0, H = 0;
    for (size_t i = 0; i < len; i++) {
        up += f[i] >= 'A' && f[i] <= 'F'; lo += f[i] >= 'a' && f[i] <= 'f';
        H += (f[i] >= '0' && f[i] <= '9') || (f[i] >= 'A' && f[i] <= 'F') || (f[i] >= 'a' && f[i] <= 'f');
    }
    if ((up && lo) || H * 10 < len * 6 || H < 6) return 0;
    hf->L = (unsigned)len; hf->upper = up != 0; hf->H = 0;
    for (size_t i = 0; i < len; i++) {
        int isx = (f[i] >= '0' && f[i] <= '9') || (hf->upper ? (f[i] >= 'A' && f[i] <= 'F') : (f[i] >= 'a' && f[i] <= 'f'));
        hf->t[i] = isx ? 0 : f[i];
        if (!f[i]) return 0;
        hf->H += isx;
    }
    hf->K = (hf->H + 1) / 2;
    unsigned ok = 0, tot = 0;
    uint8_t tmp[32];
    for (size_t i = i0; i < v->n && tot < 64; i++) {
        size_t l2 = ve(v, i) - vs(v, i);
        if (!l2) continue;
        tot++;
        ok += classify_hx(v->cx->in + vs(v, i), l2, hf, tmp) == CL_NUM;
    }
    return ok * 10 >= tot * 9 && ok >= 8;
}
typedef struct { bufw data, cls, strs; unsigned flags; size_t rn; } hexst;
static void hexst_free(hexst *o) { free(o->data.p); free(o->cls.p); free(o->strs.p); memset(o, 0, sizeof *o); }
static int hex_build(const cview *v, const hexfmt *hf, size_t rs, hexst *o) {
    uint8_t tmp[32];
    bufw cl; memset(&cl, 0, sizeof cl);
    int anycls = 0;
    for (size_t r = 0; r < rs; r++) {
        size_t len = ve(v, r) - vs(v, r);
        int k = classify_hx(v->cx->in + vs(v, r), len, hf, tmp);
        bw_byte(&cl, (unsigned)k);
        if (k == CL_NUM) { bw_put(&o->data, tmp, hf->K); o->rn++; }
        else { anycls = 1; if (k == CL_STR) { bw_put(&o->strs, v->cx->in + vs(v, r), len); bw_byte(&o->strs, '\n'); } }
    }
    o->flags = 0;
    if (anycls) { o->flags |= 1; o->cls = cl; if (o->strs.n) o->flags |= 4; }
    else free(cl.p);
    return o->data.fail | o->cls.fail | o->strs.fail ? -1 : 0;
}

typedef struct { int form, mode, keyslot, keyslot2, isnum; size_t cost, tcost, rows; hexfmt hf; } fdec; /* cost: trial bytes of the sample of `rows` rows */

typedef struct { col_t ring[8]; unsigned colid[8], ncol; } keyring; /* the last numeric columns: delta keys */

/* The form of a column view: text, dictionary or number (with its mode and key), judged on a sample. */
static int choose_form(const cview *v, col_t *c, const keyring *kr, int allow_key, fdec *d) {
    col_analyse(v, c, 0);
    size_t R = v->n, rs = sample_rows(v);
    int fm = force_mode();
    int isnum = c->nnum >= 8 && c->nnum * 10 >= 9 * (R - c->nempty);
    if (!isnum) { /* dates: the kind that fits most of the first fields */
        dt_init();
        unsigned bestk = 0, bestn = 0;
        for (unsigned k = 1; k <= DT_NKIND; k++) {
            unsigned okn = 0, seen = 0;
            for (size_t i = 0; i < R && seen < 32; i++) {
                size_t len = ve(v, i) - vs(v, i);
                if (!len) continue;
                seen++;
                int64_t x;
                okn += len == DT_LEN[k] && classify_dt(v->cx->in + vs(v, i), len, k, &x) == CL_NUM;
            }
            if (okn > bestn) { bestn = okn; bestk = k; }
        }
        if (bestk && bestn >= 4) {
            col_analyse(v, c, bestk);
            isnum = c->nnum >= 8 && c->nnum * 10 >= 9 * (R - c->nempty);
        }
    }
    if ((!isnum || (c->dt == 0 && c->S == 0 && c->nnum * 100 < 99 * (R - c->nempty))) && R >= 8) { /* numbers with a prefix, suffix or zero padding */
        uint32_t *fs = (uint32_t *)malloc(R * sizeof *fs), *fe = (uint32_t *)malloc(R * sizeof *fe);
        if (!fs || !fe) { free(fs); free(fe); return -1; }
        for (size_t i = 0; i < R; i++) { fs[i] = vs(v, i); fe[i] = ve(v, i); }
        affix af;
        int ok = sniff_af(v->cx->in, fs, fe, R, &af);
        free(fs); free(fe);
        if (ok) {
            col_t save = *c;
            int wasnum = isnum;
            c->af = af;
            col_analyse(v, c, KIND_AFFIX);
            isnum = c->nnum >= 8 && c->nnum * 10 >= 9 * (R - c->nempty);
            if (!isnum || (wasnum && c->nnum <= save.nnum)) { /* the plain numbers fit as well or better */
                *c = save; isnum = wasnum;
                col_analyse(v, c, wasnum ? 0 : c->dt); /* the arrays hold the affix analysis */
            }
        }
    }
    d->form = F_TEXT; d->mode = M_ABS; d->keyslot = d->keyslot2 = -1; d->rows = rs; d->isnum = isnum;
    bufw tx; memset(&tx, 0, sizeof tx);
    text_build(v, rs, &tx);
    size_t tt = bsz(&tx);
    free(tx.p);
    d->cost = d->tcost = tt;
    if (fm == 3) return 0;
    if (isnum) {
        /* candidates: absolute, delta, delta to the earlier numeric column that suits best by the planes' order-0 cost */
        size_t m = 0;
        unsigned w;
        uint64_t *z = num_values(c, R, M_ABS, NULL, NULL, &m, NULL);
        if (!z) return -1;
        double hbest = planes_bits(z, m, &w);
        free(z);
        z = num_values(c, R, M_DELTA, NULL, NULL, &m, NULL);
        if (!z) return -1;
        double hd = planes_bits(z, m, &w);
        free(z);
        if (hd < hbest) hbest = hd;
        int keyslot = -1;
        double hk = hbest * 0.9;
        for (unsigned q = 1; allow_key && q <= 7 && q <= kr->ncol; q++) {
            unsigned s = (kr->ncol - q) & 7;
            if (kr->colid[s] == 255 || kr->ring[s].S != c->S || kr->ring[s].dt != c->dt) continue;
            z = num_values(c, R, M_KEY, &kr->ring[s], NULL, &m, NULL);
            if (!z) return -1;
            double bk = planes_bits(z, m, &w);
            free(z);
            if (bk < hk) { hk = bk; keyslot = (int)s; }
        }
        /* two earlier columns that predict this one (product, sum, difference), judged on the first rows */
        int pmode = -1, pa = -1, pb = -1;
        if (allow_key && c->dt == 0 && kr->ncol >= 2) {
            size_t rsm = R < 4096 ? R : 4096;
            double hp = hbest * 0.5;
            for (unsigned qa = 1; qa <= 7 && qa <= kr->ncol; qa++) for (unsigned qb = qa + 1; qb <= 7 && qb <= kr->ncol; qb++) {
                unsigned sa = (kr->ncol - qa) & 7, sb = (kr->ncol - qb) & 7;
                if (kr->colid[sa] == 255 || kr->colid[sb] == 255 || kr->ring[sa].dt || kr->ring[sb].dt) continue;
                for (int md = M_PROD; md <= M_DIFF; md++) {
                    if (md != M_PROD && (kr->ring[sa].S != c->S || kr->ring[sb].S != c->S)) continue;
                    if (md == M_PROD && kr->ring[sa].S + kr->ring[sb].S > c->S + 18) continue;
                    z = num_values(c, rsm, md, &kr->ring[sa], &kr->ring[sb], &m, NULL);
                    if (!z) return -1;
                    double bp = planes_bits(z, m, &w);
                    free(z);
                    if (bp < hp) { hp = bp; pmode = md; pa = (int)sa; pb = (int)sb; }
                }
            }
        }
        int cm[4] = { M_ABS, M_DELTA, keyslot >= 0 ? M_KEY : -1, pmode };
        size_t bestst = (size_t)-1; int bestmode = M_ABS;
        for (int q = 0; q < 4; q++) {
            if (cm[q] < 0) continue;
            numst ns; memset(&ns, 0, sizeof ns);
            if (num_build(v, c, rs, cm[q], cm[q] == M_KEY ? &kr->ring[keyslot] : cm[q] >= M_PROD ? &kr->ring[pa] : NULL, cm[q] >= M_PROD ? &kr->ring[pb] : NULL, &ns) < 0) { numst_free(&ns); return -1; }
            size_t st = pcost(&ns.val, ns.w) + pcost(&ns.cls, 1) + pcost(&ns.scl, 1) + bsz(&ns.strs);
            numst_free(&ns);
#ifdef CSVT_DEBUG
            if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u num mode %d S %u nnum %zu/%zu sample typed %zu text %zu\n", v->j, cm[q], c->S, c->nnum, R, st, tt);
#endif
            if (st < bestst) { bestst = st; bestmode = cm[q]; }
        }
        if (fm == 1 || bestst < tt) {
            d->form = F_NUM; d->mode = bestmode; d->cost = bestst;
            d->keyslot = bestmode == M_KEY ? keyslot : bestmode >= M_PROD ? pa : -1;
            d->keyslot2 = bestmode >= M_PROD ? pb : -1;
        }
    }
    {   /* hexadecimal identifiers */
        hexfmt hf;
        if (!isnum && R >= 8 && sniff_hx(v, &hf)) {
            hexst hs; memset(&hs, 0, sizeof hs);
            if (hex_build(v, &hf, rs, &hs) < 0) { hexst_free(&hs); return -1; }
            size_t st = pcost(&hs.data, 1) + pcost(&hs.cls, 1) + bsz(&hs.strs);
            hexst_free(&hs);
#ifdef CSVT_DEBUG
            if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u hex L %u H %u sample typed %zu text %zu\n", v->j, hf.L, hf.H, st, tt);
#endif
            if (fm == 1 || st < tt) { d->form = F_HEX; d->hf = hf; d->cost = st; return 0; }
        }
    }
    dictst ds; memset(&ds, 0, sizeof ds);
    int dr = dict_build(v, rs, &ds);
    if (dr < 0) { dictst_free(&ds); return -1; }
    if (dr == 1 && (fm == 1 || ds.card * 2 <= rs)) {
        size_t st = bsz(&ds.dict) + pcost(&ds.idx, ds.w);
#ifdef CSVT_DEBUG
        if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u dict card %u sample typed %zu text %zu\n", v->j, ds.card, st, tt);
#endif
        if (fm == 1 || st < d->cost) { d->form = F_DICT; d->cost = st; }
    }
    dictst_free(&ds);
    return 0;
}

/* Builds the streams of a column view in its chosen form and writes the form's meta. Returns 0, -1 when out of memory;
 * a dictionary of too many distinct fields falls back to text. */
static int emit_form(const cview *v, const col_t *c, const fdec *d, const keyring *kr, bufw *mt, slist *sl, int *isnum) {
    size_t R = v->n;
    int form = d->form;
    *isnum = 0;
    if (form == F_DICT) {
        dictst ds; memset(&ds, 0, sizeof ds);
        int dr = dict_build(v, R, &ds);
        if (dr < 0) { dictst_free(&ds); return -1; }
        if (dr == 1) {
            bw_byte(mt, F_DICT); bw_var(mt, ds.card); bw_byte(mt, ds.w);
            sl_add(sl, &ds.dict, 0); sl_add(sl, &ds.idx, ds.w);
            dictst_free(&ds);
            return 0;
        }
        dictst_free(&ds);
        form = F_TEXT;
    }
    if (form == F_TEXT) {
        bufw tx; memset(&tx, 0, sizeof tx);
        text_build(v, R, &tx);
        bw_byte(mt, F_TEXT);
        sl_add(sl, &tx, 0);
        return 0;
    }
    if (form == F_HEX) {
        hexst hs; memset(&hs, 0, sizeof hs);
        if (hex_build(v, &d->hf, R, &hs) < 0) { hexst_free(&hs); return -1; }
        bw_byte(mt, F_HEX); bw_byte(mt, hs.flags); bw_byte(mt, d->hf.L); bw_put(mt, d->hf.t, d->hf.L); bw_byte(mt, d->hf.upper); bw_var(mt, hs.rn);
        sl_add(sl, &hs.data, 1);
        if (hs.flags & 1) sl_add(sl, &hs.cls, 1);
        if (hs.flags & 4) sl_add(sl, &hs.strs, 0);
        hexst_free(&hs);
        return 0;
    }
    numst ns; memset(&ns, 0, sizeof ns);
    if (num_build(v, c, R, d->mode, d->mode >= M_KEY ? &kr->ring[d->keyslot] : NULL, d->mode >= M_PROD ? &kr->ring[d->keyslot2] : NULL, &ns) < 0) { numst_free(&ns); return -1; }
    bw_byte(mt, F_NUM); bw_byte(mt, ns.flags); bw_byte(mt, c->S | c->dt << 4); bw_byte(mt, d->mode);
    if (c->dt == KIND_AFFIX) { bw_byte(mt, c->af.prel); bw_put(mt, c->af.pre, c->af.prel); bw_byte(mt, c->af.sufl); bw_put(mt, c->af.suf, c->af.sufl); bw_byte(mt, c->af.W); }
    if (d->mode >= M_KEY) bw_var(mt, kr->colid[d->keyslot]);
    if (d->mode >= M_PROD) { bw_var(mt, kr->colid[d->keyslot2]); bw_byte(mt, kr->ring[d->keyslot].S); bw_byte(mt, kr->ring[d->keyslot2].S); }
    if (d->mode == M_ABS) bw_var(mt, zz_enc(ns.base, 0));
    bw_var(mt, ns.rn); bw_byte(mt, ns.w);
    sl_add(sl, &ns.val, ns.w);
    if (ns.flags & 1) sl_add(sl, &ns.cls, 1);
    if (ns.flags & 2) sl_add(sl, &ns.scl, 1);
    if (ns.flags & 4) sl_add(sl, &ns.strs, 0);
    numst_free(&ns);
    *isnum = 1;
    return 0;
}

#define FD_SAMPLE 4096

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
    keyring kr;
    memset(&kr, 0, sizeof kr);
    memset(kr.colid, 0xFF, sizeof kr.colid);
    col_t tmpc; memset(&tmpc, 0, sizeof tmpc); /* the columns' analysis of the predictor's view */
    uint8_t *flags = (uint8_t *)malloc(R);
    uint32_t *miss = (uint32_t *)malloc(R * sizeof *miss);
    unsigned *cardS = (unsigned *)calloc(C, sizeof *cardS);
    for (unsigned k = 0; k < 8; k++) {
        kr.ring[k].cls = (uint8_t *)malloc(R); kr.ring[k].sc = (uint8_t *)malloc(R); kr.ring[k].mv = (int64_t *)malloc(R * sizeof(int64_t));
        if (!kr.ring[k].cls || !kr.ring[k].sc || !kr.ring[k].mv) goto done;
    }
    tmpc.cls = (uint8_t *)malloc(R); tmpc.sc = (uint8_t *)malloc(R); tmpc.mv = (int64_t *)malloc(R * sizeof(int64_t));
    if (!flags || !miss || !cardS || !tmpc.cls || !tmpc.sc || !tmpc.mv) goto done;
    /* stream 0: misc */
    {
        bufw ms; memset(&ms, 0, sizeof ms);
        bw_put(&ms, in, cx.hl);
        bw_put(&ms, in + n - cx.tl, cx.tl);
        for (size_t e = 0; e < cx.E; e++) { bw_var(&ms, cx.eg[e]); bw_put(&ms, in + cx.eo[e], cx.el[e]); bw_byte(&ms, '\n'); }
        sl_add(&sl, &ms, 0);
    }
    bw_byte(&mt, (cx.delim == ',' ? 0u : cx.delim == '\t' ? 1u : cx.delim == ';' ? 2u : 3u) | cx.crlf << 4 | cx.sp << 5); bw_var(&mt, C); bw_var(&mt, R); bw_var(&mt, cx.E); bw_var(&mt, cx.hl); bw_var(&mt, cx.tl);
    const size_t NS = R < FD_SAMPLE ? R : FD_SAMPLE;
    double est_text = 0, est_typed = 0;
    for (unsigned j = 0; j < C; j++) {
        col_t *c = &kr.ring[kr.ncol & 7];
        cview v0 = { &cx, j, R, NULL };
        fdec d0;
        int cr = choose_form(&v0, c, &kr, 1, &d0);
        if (cr < 0) goto done;
        size_t tl = 0;
        for (size_t r = 0; r < R; r++) tl += FE(&cx, r, j) - FS(&cx, r, j) + 1;
        {   /* distinct fields in the first rows */
            size_t tsz = 1;
            while (tsz < 4 * NS) tsz <<= 1;
            uint32_t *tab = (uint32_t *)calloc(tsz, sizeof *tab);
            if (!tab) goto done;
            unsigned cnt = 0;
            for (size_t r = 0; r < NS; r++) {
                const uint8_t *s = in + FS(&cx, r, j);
                size_t len = FE(&cx, r, j) - FS(&cx, r, j);
                uint64_t h = fnv(s, len);
                size_t k = (size_t)h & (tsz - 1);
                for (;;) {
                    uint32_t t = tab[k];
                    if (!t) { tab[k] = (uint32_t)r + 1; cnt++; break; }
                    const uint8_t *s2 = in + FS(&cx, t - 1, j);
                    if (FE(&cx, t - 1, j) - FS(&cx, t - 1, j) == len && !memcmp(s2, s, len)) break;
                    k = (k + 1) & (tsz - 1);
                }
            }
            free(tab);
            cardS[j] = cnt;
#ifdef CSVT_DEBUG
            if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u distinct %u of %zu\n", j, cnt, NS);
#endif
        }
        /* a predictor: an earlier column whose field tells this column's field */
        int key = -1;
        long khits = 0;
        const size_t SCR = NS < 1024 ? NS : 1024; /* candidates are screened on the first rows */
        for (unsigned k = j, tried = 0; k-- > 0 && tried < 8 && cardS[j] >= 4;) {
            if (cardS[k] < 2 || cardS[k] * 10 > NS * 7) continue;
            tried++;
            long h = fd_scan(&cx, j, k, SCR, NULL, NULL, NULL);
            if (h < 0) goto done;
#ifdef CSVT_DEBUG
            if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u cand key %u card %u hits %ld/%zu\n", j, k, cardS[k], h, NS);
#endif
            if (h > khits) { khits = h; key = (int)k; }
        }
        int keyed = 0;
        double kper = 0;
        size_t rj = R, rtl = tl;
        cview vm = { &cx, j, R, NULL };
        fdec dm = d0;
        if (key >= 0 && khits * 10 >= (long)SCR * 4 && force_mode() == 0) {
            /* does coding only the misses (and a flag per row) pay? judged on the first rows */
            size_t nm;
            if (fd_scan(&cx, j, (unsigned)key, NS, flags, miss, &nm) < 0) goto done;
            size_t fcost = trial_sz(flags, NS);
            double per0 = (double)d0.cost / (double)d0.rows, per1 = 1e30;
            if (nm >= 16) {
                cview vs0 = { &cx, j, nm, miss };
                fdec d1;
                if (choose_form(&vs0, &tmpc, &kr, 0, &d1) < 0) goto done;
                per1 = ((double)fcost + (double)d1.cost * (double)nm / (double)d1.rows) / (double)NS;
            } else per1 = (double)fcost / (double)NS;
#ifdef CSVT_DEBUG
            if (getenv("HZ_CSVT_V")) fprintf(stderr, "col %u key %d hits %ld/%zu per-row plain %.3f keyed %.3f\n", j, key, khits, NS, per0, per1);
#endif
            if (per1 < 0.85 * per0) {
                kper = per1;
                size_t nmf;
                if (fd_scan(&cx, j, (unsigned)key, R, flags, miss, &nmf) < 0) goto done;
                vm.n = nmf; vm.rows = miss;
                if (nmf >= 1) { /* all rows hit is impossible: the first row has nothing to repeat */
                    if (choose_form(&vm, &tmpc, &kr, 0, &dm) < 0) goto done;
                    keyed = 1; rj = nmf;
                    rtl = 0;
                    for (size_t i = 0; i < nmf; i++) rtl += ve(&vm, i) - vs(&vm, i) + 1;
                }
            }
        }
        est_text += (double)d0.tcost / (double)d0.rows * (double)R;
        est_typed += (keyed ? kper : (double)d0.cost / (double)d0.rows) * (double)R;
        bw_var(&mt, tl);
        int isnum = 0, regring = 0;
        if (keyed) {
            bufw fb; memset(&fb, 0, sizeof fb);
            bw_put(&fb, flags, R);
            bufw sub; memset(&sub, 0, sizeof sub);
            slist ssl; memset(&ssl, 0, sizeof ssl);
            if (emit_form(&vm, &tmpc, &dm, &kr, &sub, &ssl, &isnum) < 0) { free(fb.p); free(sub.p); goto done; }
            /* meta: form byte | 0x80, key, rows, reduced text length, then the form's parameters */
            regring = d0.isnum && c->dt == 0; /* a numeric column keeps its values for the columns after it, also when its fields are predicted */
            bw_byte(&mt, sub.p[0] | 0x80); bw_var(&mt, (uint64_t)key); bw_var(&mt, rj); bw_var(&mt, rtl); bw_byte(&mt, regring ? 1 + c->S : 0);
            bw_put(&mt, sub.p + 1, sub.n - 1);
            free(sub.p);
            sl_add(&sl, &fb, 1);
            for (unsigned i = 0; i < ssl.n; i++) { bufw t; t.p = ssl.v[i].p; t.n = t.cap = ssl.v[i].n; t.fail = 0; sl_add(&sl, &t, ssl.v[i].bin); }
            free(ssl.v);
            isnum = regring;
        } else {
            if (emit_form(&v0, c, &d0, &kr, &mt, &sl, &isnum) < 0) goto done;
        }
        if (isnum) { kr.colid[kr.ncol & 7] = j; kr.ncol++; }
        else kr.colid[kr.ncol & 7] = 255;
        if (sl.fail || mt.fail || sl.n > CSVT_MAXST) goto done;
    }
    /* meta: stream table, then the rest */
    bw_var(&meta, sl.n);
    for (unsigned i = 0; i < sl.n; i++) bw_var(&meta, sl.v[i].n);
    bw_put(&meta, mt.p, mt.n);
    if (meta.fail) goto done;
    o->meta = meta.p; o->meta_n = meta.n; o->st = sl.v; o->nst = sl.n; o->ratio = est_text > 0 ? est_typed / est_text : 1.0;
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
    for (unsigned k = 0; k < 8; k++) { free(kr.ring[k].cls); free(kr.ring[k].sc); free(kr.ring[k].mv); }
    free(tmpc.cls); free(tmpc.sc); free(tmpc.mv); free(flags); free(miss); free(cardS);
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
    unsigned dbyte = rd_byte(&r), crlf = dbyte >> 4 & 1, sp = dbyte >> 5 & 1;
    unsigned delim = ",\t;|"[dbyte & 3];
    if (dbyte >> 6) return -1;
    uint64_t C = rd_var(&r), R = rd_var(&r), E = rd_var(&r), hl = rd_var(&r), tl = rd_var(&r);
    if (r.bad || C < 2 || C > CSVT_MAXC || R < 1 || R > n || E > n || hl > n || tl > n) return -1;
    const uint8_t *misc = st[0];
    size_t mn = stn[0];
    if (hl + tl > mn) return -1;
    tbuf col[CSVT_MAXC];
    uint8_t own[CSVT_MAXC];
    int64_t *keyv[CSVT_MAXC]; /* values of the 8 most recent numeric columns, for delta keys */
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
        int keyed = (form & 0x80) != 0;
        form &= 0x7F;
        uint64_t Rr = R, tlr = tlen, kcol = 0;
        unsigned kf = 0; /* 1 + the scale of a predicted column's values that later columns use */
        const uint8_t *flg = NULL;
        if (keyed) {
            kcol = rd_var(&r); Rr = rd_var(&r); tlr = rd_var(&r); kf = rd_byte(&r);
            if (r.bad || kf > 10 || kcol >= j || Rr < 1 || Rr > R || tlr > tlen || si >= nst || stn[si] != R) goto done;
            flg = st[si++];
            size_t zeros = 0;
            for (size_t i = 0; i < R; i++) { if (flg[i] > 1) goto done; zeros += flg[i] == 0; }
            if (zeros != Rr) goto done;
        }
        uint8_t *buf = NULL; /* the column's (reduced) fields */
        int bown = 1;
        if (form == F_TEXT) {
            if (si >= nst || stn[si] != tlr) goto done;
            const uint8_t *tp = st[si];
            si++;
            size_t cnt = 0; /* exactly Rr fields */
            for (size_t i = 0; i < tlr; i++) cnt += tp[i] == '\n';
            if (cnt != Rr || tp[tlr - 1] != '\n') goto done;
            buf = (uint8_t *)tp; bown = 0; /* read only: not freed */
        } else if (form == F_DICT) {
            uint64_t card = rd_var(&r);
            unsigned w = rd_byte(&r);
            if (r.bad || card < 1 || card > 65536 || w != (card > 256 ? 2u : 1u) || si + 2 > nst) goto done;
            const uint8_t *dp = st[si]; size_t dn = stn[si];
            const uint8_t *ip = st[si + 1];
            if (stn[si + 1] != Rr * w) goto done;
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
            buf = (uint8_t *)malloc((size_t)tlr + 1);
            if (!buf) { free(eo2); free(el2); goto done; }
            size_t o2 = 0;
            for (size_t i = 0; i < Rr; i++) {
                unsigned id = ip[i] | (w == 2 ? (unsigned)ip[Rr + i] << 8 : 0u);
                if (id >= card || o2 + el2[id] + 1 > tlr) { free(eo2); free(el2); free(buf); goto done; }
                memcpy(buf + o2, dp + eo2[id], el2[id]); o2 += el2[id]; buf[o2++] = '\n';
            }
            free(eo2); free(el2);
            if (o2 != tlr) { free(buf); goto done; }
        } else if (form == F_NUM) {
            unsigned flags = rd_byte(&r), S = rd_byte(&r), mode = rd_byte(&r), dt = S >> 4;
            S &= 15;
            affix af;
            memset(&af, 0, sizeof af);
            uint64_t key = 0, key2 = 0, base = 0;
            unsigned s1 = 0, s2 = 0;
            if (dt == KIND_AFFIX) {
                af.prel = rd_byte(&r);
                if (af.prel > 24) goto done;
                for (unsigned q = 0; q < af.prel; q++) af.pre[q] = (uint8_t)rd_byte(&r);
                af.sufl = rd_byte(&r);
                if (af.sufl > 24) goto done;
                for (unsigned q = 0; q < af.sufl; q++) af.suf[q] = (uint8_t)rd_byte(&r);
                af.W = rd_byte(&r);
                if (af.W > 18) goto done;
            }
            if (mode >= M_KEY) key = rd_var(&r);
            if (mode >= M_PROD) { key2 = rd_var(&r); s1 = rd_byte(&r); s2 = rd_byte(&r); }
            if (mode == M_ABS) base = zz_dec(rd_var(&r), 0);
            uint64_t rn = rd_var(&r);
            unsigned w = rd_byte(&r);
            if (r.bad || flags > 7 || S > 9 || (dt > DT_NKIND && dt != KIND_AFFIX) || (dt && S) || mode > M_DIFF || s1 > 9 || s2 > 9 || w < 1 || w > 8 || rn > Rr) goto done;
            if (mode >= M_KEY && (keyed || key >= j || !keyv[key])) goto done;
            if (mode >= M_PROD && (dt || key2 >= j || !keyv[key2])) goto done;
            if (si >= nst) goto done;
            const uint8_t *vp = st[si];
            if (stn[si] != rn * w) goto done;
            si++;
            const uint8_t *cp = NULL, *sp = NULL, *strp = NULL; size_t strn = 0;
            if (flags & 1) { if (si >= nst || stn[si] != Rr) goto done; cp = st[si++]; }
            else if (rn != Rr) goto done;
            if (flags & 2) { if (si >= nst || stn[si] != rn) goto done; sp = st[si++]; }
            if (flags & 4) { if (si >= nst) goto done; strp = st[si]; strn = stn[si]; si++; }
            buf = (uint8_t *)malloc((size_t)tlr + 80);
            if (!buf) goto done;
            int64_t *kv = keyed ? NULL : (int64_t *)malloc(R * sizeof(int64_t));
            uint8_t *kc = keyed ? NULL : (uint8_t *)malloc(R);
            if (!keyed && (!kv || !kc)) { free(kv); free(kc); free(buf); goto done; }
            size_t o2 = 0, ri = 0, strpos = 0;
            uint64_t prev = 0;
            for (size_t i = 0; i < Rr; i++) {
                unsigned c = cp ? cp[i] : CL_NUM;
                if (kc) kc[i] = (uint8_t)c;
                if (c == CL_NUM) {
                    if (ri >= rn) goto numbad;
                    uint64_t z = 0;
                    for (unsigned p = 0; p < w; p++) z |= (uint64_t)vp[p * rn + ri] << (8 * p);
                    uint64_t pred = mode == M_DELTA ? prev : mode == M_KEY ? (keyc[key][i] == CL_NUM ? (uint64_t)keyv[key][i] : prev) : mode >= M_PROD ? (keyc[key][i] == CL_NUM && keyc[key2][i] == CL_NUM ? pair_pred((int)mode, keyv[key][i], keyv[key2][i], s1, s2, S) : prev) : 0;
                    uint64_t v = mode == M_ABS ? z + base : zz_dec(z, pred);
                    prev = v;
                    if (kv) kv[i] = (int64_t)v;
                    unsigned t = sp ? sp[ri] : 0;
                    if (t > S) goto numbad;
                    ri++;
                    if (o2 + 72 > tlr + 80) goto numbad;
                    if (dt == KIND_AFFIX) { size_t fl = fmt_af(buf + o2, (int64_t)v, &af); if (!fl) goto numbad; o2 += fl; }
                    else if (dt) { size_t fl = fmt_dt(buf + o2, (int64_t)v, dt); if (!fl) goto numbad; o2 += fl; }
                    else o2 += fmt_num(buf + o2, (int64_t)v, S, t);
                    buf[o2++] = '\n';
                } else if (c == CL_EMPTY) {
                    if (o2 + 1 > tlr + 80) goto numbad;
                    buf[o2++] = '\n';
                } else if (c == CL_STR) {
                    const uint8_t *q = strp && strpos < strn ? memchr(strp + strpos, '\n', strn - strpos) : NULL;
                    if (!q) goto numbad;
                    size_t sl2 = (size_t)(q - strp) - strpos + 1;
                    if (o2 + sl2 > tlr + 80) goto numbad;
                    memcpy(buf + o2, strp + strpos, sl2); o2 += sl2; strpos += sl2;
                } else goto numbad;
            }
            if (ri != rn || strpos != strn || o2 != tlr) {
            numbad:
                free(kv); free(kc); free(buf);
                goto done;
            }
            if (!keyed) {
                keyv[j] = kv; keyc[j] = kc;
                unsigned cnt = 0; /* keep the values of the 8 most recent numeric columns */
                for (unsigned q = j + 1; q-- > 0;) if (keyv[q]) { if (++cnt > 8) { free(keyv[q]); free(keyc[q]); keyv[q] = NULL; keyc[q] = NULL; } }
            }
        } else if (form == F_HEX) {
            unsigned flags = rd_byte(&r), L = rd_byte(&r);
            hexfmt hf;
            memset(&hf, 0, sizeof hf);
            if (r.bad || flags > 5 || (flags & 2) || L < 1 || L > 64) goto done;
            hf.L = L;
            for (unsigned q = 0; q < L && q < sizeof hf.t; q++) { hf.t[q] = (uint8_t)rd_byte(&r); if (hf.t[q] == '\n') goto done; hf.H += hf.t[q] == 0; }
            hf.upper = rd_byte(&r);
            uint64_t rn = rd_var(&r);
            hf.K = (hf.H + 1) / 2;
            if (r.bad || hf.upper > 1 || rn > Rr || hf.K < 1 || si >= nst || stn[si] != rn * hf.K) goto done;
            const uint8_t *dp = st[si++], *cp = NULL, *strp = NULL; size_t strn = 0;
            if (flags & 1) { if (si >= nst || stn[si] != Rr) goto done; cp = st[si++]; }
            else if (rn != Rr) goto done;
            if (flags & 4) { if (si >= nst) goto done; strp = st[si]; strn = stn[si]; si++; }
            buf = (uint8_t *)malloc((size_t)tlr + 80);
            if (!buf) goto done;
            size_t o2 = 0, ri = 0, strpos = 0;
            for (size_t i = 0; i < Rr; i++) {
                unsigned c = cp ? cp[i] : CL_NUM;
                if (c == CL_NUM) {
                    if (ri >= rn || o2 + L + 1 > tlr) { free(buf); goto done; }
                    fmt_hx(buf + o2, dp + ri * hf.K, &hf);
                    ri++; o2 += L; buf[o2++] = '\n';
                } else if (c == CL_EMPTY) {
                    if (o2 + 1 > tlr) { free(buf); goto done; }
                    buf[o2++] = '\n';
                } else if (c == CL_STR) {
                    const uint8_t *q = strp && strpos < strn ? memchr(strp + strpos, '\n', strn - strpos) : NULL;
                    if (!q) { free(buf); goto done; }
                    size_t sl2 = (size_t)(q - strp) - strpos + 1;
                    if (o2 + sl2 > tlr) { free(buf); goto done; }
                    memcpy(buf + o2, strp + strpos, sl2); o2 += sl2; strpos += sl2;
                } else { free(buf); goto done; }
            }
            if (ri != rn || strpos != strn || o2 != tlr) { free(buf); goto done; }
        } else goto done;
        {   /* the fields: exactly Rr, each with its newline */
            size_t cnt = 0;
            for (size_t i = 0; i < tlr; i++) cnt += buf[i] == '\n';
            if (cnt != Rr || buf[tlr - 1] != '\n') { if (bown) free(buf); goto done; }
        }
        if (!keyed) { col[j].p = buf; own[j] = (uint8_t)bown; col[j].n = (size_t)tlen; continue; }
        /* a predicted column: each field is either the next of the reduced fields, or the field this column last had
         * with the same field of the key column */
        {
            uint8_t *fb = (uint8_t *)malloc((size_t)tlen + 1);
            fdmap m;
            if (!fb || fdm_init(&m) < 0) { free(fb); if (bown) free(buf); goto done; }
            const uint8_t *kp = col[kcol].p, *rp = buf;
            size_t o2 = 0, ro = 0;
            int bad = 0;
            for (size_t i = 0; i < R && !bad; i++) {
                const uint8_t *kq = kp < col[kcol].p + col[kcol].n ? memchr(kp, '\n', (size_t)(col[kcol].p + col[kcol].n - kp)) : NULL;
                if (!kq) { bad = 1; break; }
                size_t kl = (size_t)(kq - kp);
                uint64_t h = fnv(kp, kl);
                const uint8_t *vp; size_t vl;
                if (flg[i]) {
                    fde *e = fdm_find(&m, kp, kl, h);
                    if (!e->kp) { bad = 1; break; }
                    vp = e->vp; vl = e->vl;
                } else {
                    const uint8_t *q = memchr(rp, '\n', (size_t)(buf + tlr - rp));
                    if (!q) { bad = 1; break; }
                    vp = rp; vl = (size_t)(q - rp); rp = q + 1; ro++;
                }
                if (o2 + vl + 1 > tlen) { bad = 1; break; }
                memcpy(fb + o2, vp, vl);
                if (fdm_set(&m, kp, kl, h, fb + o2, vl) < 0) { bad = 1; break; }
                o2 += vl; fb[o2++] = '\n';
                kp = kq + 1;
            }
            fdm_free(&m);
            if (bown) free(buf);
            if (bad || o2 != tlen || ro != Rr || rp != buf + tlr) { free(fb); goto done; }
            col[j].p = fb; own[j] = 1; col[j].n = (size_t)tlen;
            if (kf) { /* the values of the numbers, for the columns that predict from this one */
                unsigned SF = kf - 1;
                int64_t *kv = (int64_t *)malloc(R * sizeof(int64_t));
                uint8_t *kc = (uint8_t *)malloc(R);
                if (!kv || !kc) { free(kv); free(kc); goto done; }
                const uint8_t *q = fb;
                for (size_t i = 0; i < R; i++) {
                    const uint8_t *e = memchr(q, '\n', (size_t)(fb + tlen - q));
                    int64_t m = 0; unsigned sc = 0;
                    int k = classify(q, (size_t)(e - q), &m, &sc);
                    q = e + 1;
                    kc[i] = (uint8_t)k; kv[i] = 0;
                    if (k != CL_NUM) continue;
                    if (sc > SF) { free(kv); free(kc); goto done; }
                    if (sc < SF) {
                        unsigned dd = SF - sc;
                        uint64_t a = m < 0 ? 0 - (uint64_t)m : (uint64_t)m;
                        if (a > 999999999999999999ull / P10[dd]) { kc[i] = CL_STR; continue; }
                        m *= (int64_t)P10[dd];
                    }
                    kv[i] = m;
                }
                keyv[j] = kv; keyc[j] = kc;
                unsigned cnt = 0;
                for (unsigned qq = j + 1; qq-- > 0;) if (keyv[qq]) { if (++cnt > 8) { free(keyv[qq]); free(keyc[qq]); keyv[qq] = NULL; keyc[qq] = NULL; } }
            }
        }
    }
    if (si != nst) goto done;
    /* the output: head, rows (with the exceptions in place), tail */
    if (hl + tl + sumtl + (crlf ? (size_t)R : 0) + (sp ? (size_t)R * (C - 1) : 0) > n) goto done;
    {
        size_t excb = 0;
        for (uint64_t e = 0; e < E; e++) excb += el[e] + 1;
        if (hl + tl + excb + sumtl + (crlf ? (size_t)R : 0) + (sp ? (size_t)R * (C - 1) : 0) != n) goto done;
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
                    if (j + 1 < C) { out[o++] = (uint8_t)delim; if (sp) out[o++] = ' '; }
                    else { if (crlf) out[o++] = '\r'; out[o++] = '\n'; }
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
