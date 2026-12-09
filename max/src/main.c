/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HZ", version, u64 size, u32 CRC32C) and I/O.
 * Everything after the 15-byte header is one "container" (compress_container, decode_container): a u32 LE filter side length
 * and the side bytes, a u32 LE word-transform side length and its bytes (0: no transform), then (for a non-empty input) a mode
 * byte and the body (mode numbers as in the ultra track):
 *   0: one LZ stream of the (transformed) input;
 *   3: typed delimited text (csvt.h), only with empty side descriptions: a u32 LE meta length, the meta, then per stream
 *      a varint container length and the container of that stream (nested containers never use mode 3);
 *   4: byte planes (only as a stream of mode 3): a plane count (1 to 8), then one static back end stream (sbe.h) per plane;
 *   5: numeric array (num.h), only with empty side descriptions: a u32 LE payload length, the payload (a region of 16-bit
 *      image samples or of floats, coded with predictors and the static back end), then the container of the rest buffer. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"
#include "hzmem.h"
#include "csvt.h"
#include "sbe.h"
#include "num.h"
#include <time.h>

static int read_all(FILE *f, uint8_t **buf, size_t *len) {
    size_t cap = (size_t)1 << 20, n = 0;
    struct stat st;
    if (fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && (uint64_t)st.st_size < (uint64_t)SIZE_MAX / 4) cap = (size_t)st.st_size + 1;
    uint8_t *b = (uint8_t *)malloc(cap);
    if (!b) return -1;
    for (;;) {
        if (n == cap) {
            if (cap > SIZE_MAX / 2) { free(b); return -1; }
            uint8_t *nb = (uint8_t *)realloc(b, cap * 2);
            if (!nb) { free(b); return -1; }
            b = nb; cap *= 2;
        }
        size_t r = fread(b + n, 1, cap - n, f);
        n += r;
        if (r == 0) {
            if (ferror(f)) { free(b); return -1; }
            break;
        }
    }
    *buf = b; *len = n;
    return 0;
}

static int write_all(const void *p, size_t n) {
    return n == 0 || fwrite(p, 1, n, stdout) == n ? 0 : -1;
}

/* Numeric-array coding (mode 5) is tried when the slice trial says it looks better than the generic coder: tried in full when
 * its coding of a slice is below this multiple of the generic coder's on the same slice. */
#ifndef NUM_TRIAL_RATIO
#define NUM_TRIAL_RATIO 1.05
#endif
#ifndef NUM_REPR_RATIO
#define NUM_REPR_RATIO 1.10 /* the numeric coding of the whole region may cost this much more per byte than of the slice */
#endif
#ifndef NUM_SURE_RATIO
#define NUM_SURE_RATIO 0.95
#endif

static void put32(uint8_t *p, size_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static int compress_container(uint8_t *in, size_t n, int allow_csv, uint8_t **cout, size_t *coutn);

/* The generic coding of in[0..n) as a mode 0 container (word transform and filters, one LZ stream). */
static int compress_plain(uint8_t *in, size_t n, uint8_t **cout, size_t *coutn) {
    hz_params p = hz_params_default();
    p.tune = 1; /* per-file model tuning (lc/lp/pb and adaptation ladders) */
    uint8_t *side, *body, *tb = NULL, *wside = NULL; size_t sn, bn, tn = 0, wsn = 0;
    if (wrt_encode(in, n, &tb, &tn, &wside, &wsn) < 0) return -1;
    uint8_t *lzin = tb ? tb : in; size_t lzn = tb ? tn : n; /* the word transform leaves in untouched; the filters rewrite lzin in place */
    if (filter_encode(lzin, lzn, &side, &sn) < 0) return -1;
    if (lz_compress(lzin, lzn, &p, &body, &bn) < 0) return -1;
    size_t cn = 4 + sn + 4 + wsn + (lzn ? 1 : 0) + bn;
    uint8_t *c = (uint8_t *)malloc(cn);
    if (!c) return -1;
    size_t o = 0;
    put32(c, sn); o = 4; if (sn) memcpy(c + o, side, sn);
    o += sn;
    put32(c + o, wsn); o += 4; if (wsn) memcpy(c + o, wside, wsn); o += wsn;
    if (lzn) c[o++] = 0;
    if (bn) memcpy(c + o, body, bn);
    free(tb); free(wside); free(side); free(body);
    *cout = c; *coutn = cn;
    return 0;
}

/* Streams of byte planes (numbers, indices, class bytes): the planes coded with the static back end (container mode 4: a
 * byte plane count, then one sbe stream per plane) or as one LZ stream with the literal context fixed to the top 3
 * bits of the previous byte (which the menu picks for nearly every such stream), whichever is smaller. Static tables
 * beat the adaptive models on near-uniform planes; the LZ stream wins when the planes have structure. */
static size_t quick_lz(const uint8_t *s, size_t n) {
    hz_params p = hz_params_default();
    p.chain_depth = 4; p.nice_len = 24; p.hash_bits = 16; p.no_litctx = 1; p.lc = 3; p.lp = 0;
    uint8_t *o; size_t on;
    if (lz_compress(s, n, &p, &o, &on) < 0) return (size_t)-1;
    free(o);
    return on;
}

static int compress_light(uint8_t *in, size_t n, unsigned planes, uint8_t **cout, size_t *coutn) {
    uint8_t *sb = NULL; size_t sbn = 0, m = planes && n % planes == 0 ? n / planes : 0;
    if (m && planes <= 8) { /* the static planes */
        uint16_t *sym = (uint16_t *)malloc(m * sizeof *sym);
        size_t cap = planes * sbe_bound(m), o = 10;
        sb = (uint8_t *)malloc(cap + 16);
        if (!sym || !sb) { free(sym); free(sb); return -1; }
        memset(sb, 0, 9); sb[8] = 4; sb[9] = (uint8_t)planes; /* mode 4, plane count */
        for (unsigned k = 0; k < planes && sb; k++) {
            size_t got;
            for (size_t i = 0; i < m; i++) sym[i] = in[k * m + i];
            if (sbe_encode(sym, m, 256, sb + o, cap - (o - 10), &got) < 0) { free(sb); sb = NULL; }
            else o += got;
        }
        free(sym);
        sbn = sb ? o : 0;
    }
    int try_lz = !sb || (double)sbn > 0.97 * (double)quick_lz(in, n);
    if (!try_lz) { *cout = sb; *coutn = sbn; return 0; }
    hz_params p = hz_params_default();
    p.no_litctx = 1; p.lc = 3; p.lp = 0;
    uint8_t *body; size_t bn;
    if (lz_compress(in, n, &p, &body, &bn) < 0) { free(sb); return -1; }
    if (sb && sbn <= 9 + bn) { free(body); *cout = sb; *coutn = sbn; return 0; }
    free(sb);
    uint8_t *c = (uint8_t *)malloc(9 + bn);
    if (!c) { free(body); return -1; }
    memset(c, 0, 8); c[8] = 0;
    memcpy(c + 9, body, bn);
    free(body);
    *cout = c; *coutn = 9 + bn;
    return 0;
}

/* Mode 3: typed columns of delimited text (csvt.h). Codes the streams of co (freed) as containers: returns 0 and the
 * container, -1 when out of memory. */
static int csv_compress(csvt_out *co, uint8_t **rc, size_t *rcn) {
    uint8_t **cs = (uint8_t **)calloc(co->nst, sizeof *cs);
    size_t *cl = (size_t *)calloc(co->nst, sizeof *cl), tot = 9 + 4 + co->meta_n + 5 * (size_t)co->nst;
    if (!cs || !cl) return -1;
    for (unsigned i = 0; i < co->nst; i++) {
        if (co->st[i].n && (co->st[i].bin ? compress_light(co->st[i].p, co->st[i].n, (unsigned)co->st[i].bin, &cs[i], &cl[i]) : compress_container(co->st[i].p, co->st[i].n, 0, &cs[i], &cl[i])) < 0) return -1;
        tot += cl[i];
    }
    uint8_t *c = (uint8_t *)malloc(tot);
    if (!c) return -1;
    memset(c, 0, 8); c[8] = 3; put32(c + 9, co->meta_n);
    size_t o = 13;
    memcpy(c + o, co->meta, co->meta_n); o += co->meta_n;
    for (unsigned i = 0; i < co->nst; i++) {
        size_t v = cl[i];
        while (v >= 128) { c[o++] = (uint8_t)(v | 128); v >>= 7; }
        c[o++] = (uint8_t)v;
        if (cl[i]) memcpy(c + o, cs[i], cl[i]);
        o += cl[i];
        free(cs[i]);
        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: csv stream %u: %zu -> %zu\n", i, co->st[i].n, cl[i]);
    }
    free(cs); free(cl);
    csvt_free(co);
    *rc = c; *rcn = o;
    return 0;
}

/* A slice of whole lines from the middle of the input, about CSV_SLICE bytes (*len 0: none). */
#define CSV_SLICE ((size_t)192 << 10)
#define CSV_NONE_RATIO 0.985
#define CSV_SURE_RATIO 0.88 /* estimated typed over plain text of the columns, judged on samples: below this the generic coder is not tried */
static size_t csv_slice(const uint8_t *in, size_t n, size_t *len) {
    size_t a = n / 2, b;
    const uint8_t *q = memchr(in + a, '\n', n - a);
    *len = 0;
    if (!q) return 0;
    a = (size_t)(q - in) + 1;
    b = a + CSV_SLICE < n ? a + CSV_SLICE : n;
    while (b > a && in[b - 1] != '\n') b--;
    if (b - a >= 4096) *len = b - a;
    return a;
}

/* The numeric-array coding of in[0..n) (num.h) as a mode 5 container, or *nc NULL when there is none or it does not look better than
 * the generic coder on a slice. *sure: so clearly better that the generic coder is not run on the whole input. */
static int try_num(uint8_t *in, size_t n, uint8_t **nc, size_t *ncn, int *sure) {
    num_plan *np = NULL;
    int r = num_plan_make(in, n, &np);
    if (r < 0) return -1;
    if (r == 0) return 0;
    size_t sl = 0, nbytes = 0;
    if (num_plan_wants_trial(np)) {
        size_t so, ls = 0;
        nbytes = num_plan_slice_bytes(np, in);
        num_plan_trial(np, &so, &sl);
        uint8_t *sc = (uint8_t *)malloc(sl), *sb = NULL;
        if (sc) { memcpy(sc, in + so, sl); if (compress_container(sc, sl, 0, &sb, &ls) < 0) ls = 0; free(sb); free(sc); }
        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: numeric slice %zu bytes, generic on the slice %zu\n", nbytes, ls);
        if (!nbytes || !ls || (double)nbytes > NUM_TRIAL_RATIO * (double)ls) { num_plan_free(np); return 0; }
        *sure = (double)nbytes < NUM_SURE_RATIO * (double)ls;
    }
    uint8_t *pay, *rest; size_t pn, rn;
    int er = num_plan_encode(np, in, n, &pay, &pn, &rest, &rn);
    num_plan_free(np);
    if (er < 0) { *sure = 0; return 0; } /* out of memory for the numeric path: the generic path may still fit */
    /* the slice must stand for the whole region: when the region codes much worse per byte than the slice did, the generic coder runs too */
    if (*sure && (double)pn / (double)(n - rn) > NUM_REPR_RATIO * (double)nbytes / (double)sl) *sure = 0;
    uint8_t *ic = NULL; size_t icn = 0;
    if (rn && compress_container(rest, rn, 0, &ic, &icn) < 0) return -1;
    size_t cn = 4 + 4 + 1 + 4 + pn + icn;
    uint8_t *c = (uint8_t *)malloc(cn);
    if (!c) return -1;
    memset(c, 0, 8); c[8] = 5; put32(c + 9, pn);
    memcpy(c + 13, pay, pn); if (icn) memcpy(c + 13 + pn, ic, icn);
    free(ic); free(pay); free(rest);
    *nc = c; *ncn = cn;
    return 0;
}

static int compress_container(uint8_t *in, size_t n, int allow_csv, uint8_t **cout, size_t *coutn) {
    uint8_t *rc = NULL; size_t rcn = 0; int sure = 0;
    if (allow_csv && n >= 4096) {
        csvt_out co;
        clock_t t0 = clock();
        int tr = csvt_encode(in, n, &co);
        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: csvt_encode %.3f s (%d) ratio %.3f\n", (double)(clock() - t0) / CLOCKS_PER_SEC, tr, tr == 1 ? co.ratio : 0.0);
        if (tr < 0) return -1;
        if (tr == 1) {
            int want = 2; /* 1 typed columns only, 2 both are coded in full and the smaller one is kept, 0 the generic coder only */
            if (co.ratio >= CSV_NONE_RATIO) want = 0; /* columns left as text: only the transposition is left to gain, and the generic coder does that too */
            else if (co.ratio < CSV_SURE_RATIO) want = 1;
            else if (n > 2 * CSV_SLICE) { /* both ways on a slice decide */
                size_t sl, so = csv_slice(in, n, &sl);
                if (sl) {
                    csvt_out so_co;
                    uint8_t *tc = NULL, *pc = NULL, *cp = (uint8_t *)malloc(sl); size_t tn = 0, pn = 0;
                    if (!cp) return -1;
                    int sr = csvt_encode(in + so, sl, &so_co);
                    if (sr < 0) return -1;
                    if (sr == 0) want = 0;
                    else {
                        unsigned nsl = so_co.nst;
                        if (csv_compress(&so_co, &tc, &tn) < 0) return -1;
                        memcpy(cp, in + so, sl);
                        if (compress_container(cp, sl, 0, &pc, &pn) < 0) return -1;
                        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: csv slice typed %zu, plain %zu\n", tn, pn);
                        double te = (double)tn - 24.0 * nsl; /* the per-stream overhead does not grow with the data */
                        want = te < 0.97 * (double)pn ? 1 : te > 1.03 * (double)pn ? 0 : 2;
                    }
                    free(cp); free(tc); free(pc);
                }
            }
            if (want && csv_compress(&co, &rc, &rcn) < 0) return -1;
            if (!want) csvt_free(&co);
            sure = want == 1;
        }
    }
    if (allow_csv && n >= 131072 && !(rc && sure)) { /* a numeric array (images, floats), mode 5: kept when smaller than the typed columns */
        uint8_t *nc = NULL; size_t ncn = 0; int nsure = 0;
        if (try_num(in, n, &nc, &ncn, &nsure) < 0) { free(rc); return -1; }
        if (nc && (!rc || ncn < rcn)) { free(rc); rc = nc; rcn = ncn; sure = nsure; }
        else free(nc);
    }
    if (rc && sure) { *cout = rc; *coutn = rcn; return 0; }
    uint8_t *pc = NULL; size_t pcn = 0;
    if (compress_plain(in, n, &pc, &pcn) < 0) { free(rc); return -1; }
    if (rc && rcn < pcn) { free(pc); *cout = rc; *coutn = rcn; }
    else { free(rc); *cout = pc; *coutn = pcn; }
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: plain %zu, typed %zu\n", pcn, rcn);
    return 0;
}

static int do_compress(void) {
    uint8_t *in; size_t n;
    if (read_all(stdin, &in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n >= 0xFFFFFFF0u) { fprintf(stderr, "hz: input too large (limit is just under 4 GiB)\n"); return 1; } /* lz_compress match positions are 32-bit */
    uint32_t crc = hz_crc32c(in, n); /* of the original data: the transforms rewrite the data */
    uint8_t *c; size_t cn;
    if (compress_container(in, n, 1, &c, &cn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    uint8_t hdr[HZ_HEADER_SIZE] = { HZ_MAGIC0, HZ_MAGIC1, HZ_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    if (write_all(hdr, sizeof hdr) < 0 || write_all(c, cn) < 0 || fflush(stdout) != 0) {
        fprintf(stderr, "hz: write error\n"); return 1;
    }
    free(c); free(in);
    return 0;
}

static int decode_container(const uint8_t *in, size_t n, uint8_t *out, size_t size, int depth);

/* Mode 3: u32 LE meta length, the meta (csvt.h), then per stream a varint container length and the container. */
static int decode_csv(const uint8_t *in, size_t in_n, uint8_t *out, size_t n, int depth) {
    if (depth > 0 || in_n < 4) return -1;
    size_t mn = 0;
    for (int i = 0; i < 4; i++) mn |= (size_t)in[i] << (8 * i);
    if (mn > in_n - 4) return -1;
    const uint8_t *meta = in + 4;
    unsigned nst;
    size_t rawlen[CSVT_MAXST], tot = 0;
    if (csvt_streams(meta, mn, &nst, rawlen) < 0) return -1;
    for (unsigned i = 0; i < nst; i++) { tot += rawlen[i]; if (tot > 8 * n + 4096) return -1; }
    uint8_t **sb = (uint8_t **)calloc(nst, sizeof *sb);
    if (!sb) return -1;
    int rc = -1;
    size_t ip = 4 + mn;
    for (unsigned i = 0; i < nst; i++) {
        size_t len = 0; int sh = 0;
        for (;;) {
            if (ip >= in_n || sh > 35) goto done;
            unsigned c = in[ip++];
            len |= (size_t)(c & 127) << sh; sh += 7;
            if (!(c & 128)) break;
        }
        if (len > in_n - ip) goto done;
        sb[i] = (uint8_t *)hz_big_alloc(rawlen[i]);
        if (!sb[i]) goto done;
        if (rawlen[i] == 0) { if (len) goto done; }
        else if (decode_container(in + ip, len, sb[i], rawlen[i], depth + 1) < 0) goto done;
        ip += len;
    }
    if (ip != in_n) goto done;
    rc = csvt_decode(meta, mn, (const uint8_t *const *)sb, rawlen, out, n);
done:
    for (unsigned i = 0; i < nst; i++) hz_big_free(sb[i], rawlen[i]);
    free(sb);
    return rc;
}

/* Mode 4: a plane count, then one sbe stream per plane (size divisible by the count). */
static int decode_planes(const uint8_t *in, size_t in_n, uint8_t *out, size_t n) {
    if (in_n < 1) return -1;
    size_t np = in[0], ip = 1;
    if (np < 1 || np > 8 || n % np) return -1;
    size_t m = n / np;
    uint16_t *sym = (uint16_t *)hz_big_alloc(m * sizeof *sym);
    if (!sym) return -1;
    int rc = -1;
    for (size_t k = 0; k < np; k++) {
        size_t used;
        if (sbe_decode(in + ip, in_n - ip, sym, m, 256, &used) < 0) goto done;
        ip += used;
        for (size_t i = 0; i < m; i++) out[k * m + i] = (uint8_t)sym[i];
    }
    rc = ip == in_n ? 0 : -1;
done:
    hz_big_free(sym, m * sizeof *sym);
    return rc;
}

/* Mode 5: u32 LE payload length, the payload, then the container of the rest buffer (none when that is empty). */
static int decode_num(const uint8_t *in, size_t in_n, uint8_t *out, size_t n, int depth) {
    if (depth > 0 || in_n < 4) return -1;
    size_t pn = 0;
    for (int i = 0; i < 4; i++) pn |= (size_t)in[i] << (8 * i);
    if (pn > in_n - 4) return -1;
    const uint8_t *pay = in + 4, *ic = pay + pn;
    size_t icn = in_n - 4 - pn, rn = num_rest_size(pay, pn, n);
    if (rn == (size_t)-1 || rn > n || (rn == 0) != (icn == 0)) return -1;
    uint8_t *rest = (uint8_t *)hz_big_alloc(rn);
    if (!rest) return -1;
    int rc = -1;
    if (rn == 0 || decode_container(ic, icn, rest, rn, depth + 1) == 0) rc = num_decode(pay, pn, rest, rn, out, n);
    hz_big_free(rest, rn);
    return rc;
}

/* Decodes a container (see compress_container) of an input of `size` bytes (size >= 1) into out. */
static int decode_container(const uint8_t *in, size_t n, uint8_t *out, size_t size, int depth) {
    hz_params p = hz_params_default();
    if (n < 4) return -1;
    size_t sn = 0;
    for (int i = 0; i < 4; i++) sn |= (size_t)in[i] << (8 * i);
    size_t used = 4;
    if (sn > n - used) return -1;
    const uint8_t *side = in + used;
    used += sn;
    if (n - used < 4) return -1;
    size_t wsn = 0;
    for (int i = 0; i < 4; i++) wsn |= (size_t)in[used + i] << (8 * i);
    used += 4;
    if (wsn > n - used) return -1;
    const uint8_t *wside = in + used;
    used += wsn;
    if (used >= n) return -1;
    if (in[used] == 4) { /* byte planes, static back end */
        if (sn || wsn) return -1;
        return decode_planes(in + used + 1, n - used - 1, out, size);
    }
    if (in[used] == 5) { /* numeric array */
        if (sn || wsn) return -1;
        return decode_num(in + used + 1, n - used - 1, out, size, depth);
    }
    if (in[used] == 3) { /* typed columns */
        if (sn || wsn) return -1;
        return decode_csv(in + used + 1, n - used - 1, out, size, depth);
    }
    if (in[used] != 0) return -1;
    if (wsn == 0) return lz_decompress(in + used + 1, n - used - 1, out, size, &p) < 0 || filter_decode(out, size, side, sn) < 0 ? -1 : 0;
    size_t tn = wrt_side_tlen(wside, wsn);
    uint8_t *tb = tn >= 1 && tn <= size + size / 4 + 4096 ? (uint8_t *)hz_big_alloc(tn) : NULL; /* the encoder never expands by more */
    if (!tb) return -1;
    int rc = lz_decompress(in + used + 1, n - used - 1, tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, size) < 0 ? -1 : 0;
    hz_big_free(tb, tn);
    return rc;
}

static int do_decompress(void) {
    uint8_t *in; size_t n;
    if (read_all(stdin, &in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n < HZ_HEADER_SIZE || in[0] != HZ_MAGIC0 || in[1] != HZ_MAGIC1) {
        fprintf(stderr, "hz: not a hz stream (bad magic or truncated header)\n"); return 1;
    }
    if (in[2] != HZ_VERSION) { fprintf(stderr, "hz: unsupported version %u\n", in[2]); return 1; }
    uint32_t want = 0;
    for (int i = 0; i < 4; i++) want |= (uint32_t)in[11 + i] << (8 * i);
    uint64_t size = 0;
    for (int i = 0; i < 8; i++) size |= (uint64_t)in[3 + i] << (8 * i);
    if (size > (uint64_t)SIZE_MAX / 2) { fprintf(stderr, "hz: declared size too large\n"); return 1; }
    if (size == 0) {
        if (n != HZ_HEADER_SIZE + 8) { fprintf(stderr, "hz: trailing data after empty stream\n"); return 1; }
        if (in[HZ_HEADER_SIZE] | in[HZ_HEADER_SIZE + 1] | in[HZ_HEADER_SIZE + 2] | in[HZ_HEADER_SIZE + 3] | in[HZ_HEADER_SIZE + 4] | in[HZ_HEADER_SIZE + 5] | in[HZ_HEADER_SIZE + 6] | in[HZ_HEADER_SIZE + 7]) { fprintf(stderr, "hz: corrupt empty stream\n"); return 1; }
        if (want != hz_crc32c(NULL, 0)) { fprintf(stderr, "hz: checksum mismatch\n"); return 1; }
        free(in);
        return fflush(stdout) != 0;
    }
    uint8_t *out = (uint8_t *)hz_big_alloc((size_t)size);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (decode_container(in + HZ_HEADER_SIZE, n - HZ_HEADER_SIZE, out, (size_t)size, 0) < 0) {
        fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
    }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    if (write_all(out, (size_t)size) < 0 || fflush(stdout) != 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    hz_big_free(out, (size_t)size); free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress();
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c|d  (stdin -> stdout)\n");
    return 2;
}
