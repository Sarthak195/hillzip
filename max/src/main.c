/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HZ", version, u64 size, u32 CRC32C) and I/O.
 * After the 15-byte header comes one "container" (compress_container, decode_container): a u32 LE filter side length and
 * the side bytes, a u32 LE word-transform side length and its bytes (0: none), then (for a non-empty input) a mode byte and
 * the body. The mode numbers are ultra's, so the coders can be shared:
 *   0: one LZ stream of the (word-transformed, filtered) input;
 *   5: numeric array (num.h), only with empty side descriptions: a u32 LE payload length, the payload (a region of 16-bit
 *      image samples or of floats, coded with predictors and the static back end sbe.h), then the container of the rest
 *      buffer (the bytes around the region), coded by the generic path. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"
#include "num.h"

static int read_all(FILE *f, uint8_t **buf, size_t *len) {
    size_t cap = (size_t)1 << 20, n = 0;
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

static int compress_container(uint8_t *in, size_t n, int allow_num, uint8_t **cout, size_t *coutn);

/* The generic coding of in[0..n) as a mode 0 container. in is rewritten by the filters. */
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

/* allow_num: a numeric array (images, floats) is looked for (never inside a nested container). */
static int compress_container(uint8_t *in, size_t n, int allow_num, uint8_t **cout, size_t *coutn) {
    uint8_t *rc = NULL; size_t rcn = 0; int sure = 0;
    if (allow_num && n >= 131072) { /* mode 5: kept when smaller than the generic coding */
        if (try_num(in, n, &rc, &rcn, &sure) < 0) return -1;
    }
    if (rc && sure) { *cout = rc; *coutn = rcn; return 0; }
    uint8_t *pc = NULL; size_t pcn = 0;
    if (compress_plain(in, n, &pc, &pcn) < 0) { free(rc); return -1; }
    if (rc && rcn < pcn) { free(pc); *cout = rc; *coutn = rcn; }
    else { free(rc); *cout = pc; *coutn = pcn; }
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: plain %zu, numeric %zu\n", pcn, rcn);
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

/* Mode 5: u32 LE payload length, the payload, then the container of the rest buffer (none when that is empty). */
static int decode_num(const uint8_t *in, size_t in_n, uint8_t *out, size_t n, int depth) {
    if (depth > 0 || in_n < 4) return -1;
    size_t pn = 0;
    for (int i = 0; i < 4; i++) pn |= (size_t)in[i] << (8 * i);
    if (pn > in_n - 4) return -1;
    const uint8_t *pay = in + 4, *ic = pay + pn;
    size_t icn = in_n - 4 - pn, rn = num_rest_size(pay, pn, n);
    if (rn == (size_t)-1 || rn > n || (rn == 0) != (icn == 0)) return -1;
    uint8_t *rest = (uint8_t *)malloc(rn ? rn : 1);
    if (!rest) return -1;
    int rc = -1;
    if (rn == 0 || decode_container(ic, icn, rest, rn, depth + 1) == 0) rc = num_decode(pay, pn, rest, rn, out, n);
    free(rest);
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
    if (in[used] == 5) { /* numeric array: no filters, no word transform */
        if (sn || wsn) return -1;
        return decode_num(in + used + 1, n - used - 1, out, size, depth);
    }
    if (in[used] != 0) return -1;
    used++;
    if (wsn == 0) return lz_decompress(in + used, n - used, out, size, &p) < 0 || filter_decode(out, size, side, sn) < 0 ? -1 : 0;
    size_t tn = wrt_side_tlen(wside, wsn);
    uint8_t *tb = tn >= 1 && tn <= size + size / 4 + 4096 ? (uint8_t *)malloc(tn) : NULL; /* the encoder never expands by more */
    if (!tb) return -1;
    int rc = lz_decompress(in + used, n - used, tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, size) < 0 ? -1 : 0;
    free(tb);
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
    uint8_t *out = (uint8_t *)malloc((size_t)size);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (decode_container(in + HZ_HEADER_SIZE, n - HZ_HEADER_SIZE, out, (size_t)size, 0) < 0) {
        fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
    }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    if (write_all(out, (size_t)size) < 0 || fflush(stdout) != 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    free(out); free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress();
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c|d  (stdin -> stdout)\n");
    return 2;
}
