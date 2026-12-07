/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HU" for the ultra track, version, u64 size, u32 CRC32C) and I/O.
 * After the filter side bytes come a u32 LE word-transform side length and its bytes (0: no transform; the encoder
 * uses the transform only when no block is BWT, since BWT codes the raw text better);
 * the body then codes the transformed data (the input itself without a transform), nothing for an empty input: a mode byte, then
 *   0: one LZ stream of the whole input;
 *   1: blocks of BWT_MAX_BLOCK bytes (the last one shorter), each a type byte (0 LZ, 1 BWT), a u32 LE
 *      payload length and the payload;
 *   2: typed records (rec.h), only with empty side descriptions: a u32 LE payload length, the payload (the region of
 *      fixed-length records, coded field by field with the static back end sbe.h), then the container of the rest buffer
 *      (the bytes around the region and the pass-through fields), coded by the generic path.
 * Everything after the 15-byte header is one "container" (compress_container, decode_container). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"
#include "bwt.h"
#include "rec.h"

/* Block choice. A BWT block decodes slower than an LZ one, so BWT must pay for its decode time:
 * it is kept when it saves more than BWT_LAMBDA bytes per second of extra decode time, with decode
 * times modelled from the block size and the coded sizes (seconds per byte, measured on the bench
 * core). */
#ifndef BWT_LAMBDA
#define BWT_LAMBDA 1.5e6
#endif
#define T_LZ_RAW 1.41e-9
#define T_LZ_OUT 31.8e-9
#define T_BWT_RAW 9.47e-9
#define T_BWT_OUT 50e-9
/* typed records are tried in full when their estimated size is below this multiple of the generic coder's on a slice */
#ifndef REC_TRIAL_RATIO
#define REC_TRIAL_RATIO 1.05
#endif
#ifndef REC_SURE_RATIO
#define REC_SURE_RATIO 0.9
#endif
#define BWT_SAMPLE ((size_t)1 << 20)
#define LZ_QUICK_SCALE 0.985

static double bwt_excess(size_t n, double lz, double bw) {
    double dt = (T_BWT_RAW - T_LZ_RAW) * (double)n + T_BWT_OUT * bw - T_LZ_OUT * lz;
    return (lz - bw) - BWT_LAMBDA * dt; /* > 0: BWT pays */
}

typedef struct { int type; uint8_t *buf; size_t len; } blk_out;

static size_t lz_size(const uint8_t *in, size_t n, const hz_params *p) {
    uint8_t *b; size_t bn;
    if (lz_compress(in, n, p, &b, &bn) < 0) return (size_t)-1;
    free(b);
    return bn;
}
static size_t bwt_size(const uint8_t *in, size_t n) {
    uint8_t *b; size_t bn;
    if (bwt_encode_block(in, n, &b, &bn) < 0) return (size_t)-1;
    free(b);
    return bn;
}

/* Choose LZ or BWT for in[0..n): a trial of both on a sample from the middle, then BWT in full when
 * it looks able to pay; LZ in full only when the estimate is close. Fills o (buf NULL: LZ, not yet coded). */
static int choose_block(const uint8_t *in, size_t n, const hz_params *p, blk_out *o) {
    o->type = 0; o->buf = NULL; o->len = 0;
    if (n < 4096) return 0;
    if (n < 2 * BWT_SAMPLE) { /* the sample is the whole block: both trial streams are the real ones, so the winner is kept */
        uint8_t *lb, *bb; size_t ln, bn;
        if (lz_compress(in, n, p, &lb, &ln) < 0) return -1;
        if (bwt_encode_block(in, n, &bb, &bn) < 0) { free(lb); return -1; }
        if (bwt_excess(n, (double)ln, (double)bn) > 0) { free(lb); o->type = 1; o->buf = bb; o->len = bn; }
        else { free(bb); o->buf = lb; o->len = ln; }
        return 0;
    }
    /* a sample of the middle: LZ is priced with a quick pass (no per-file tune or literal menu, tree depth 32), scaled
     * by the average shortfall of that pass against the full encoder; its error only makes the clear-LZ test and the
     * close band below fire a little more often, since a close call is settled by the real LZ stream */
    size_t sn = BWT_SAMPLE, so = (n - sn) / 2;
    hz_params q = *p;
    q.tune = 0; q.chain_depth = 32; q.no_litctx = 1;
    size_t ls = lz_size(in + so, sn, &q), bs = bwt_size(in + so, sn);
    if (ls != (size_t)-1) ls = (size_t)((double)ls * LZ_QUICK_SCALE);
    if (ls == (size_t)-1 || bs == (size_t)-1) return -1;
    if (bwt_excess(sn, (double)ls, (double)bs) <= -0.02 * (double)ls) return 0; /* clearly LZ on the sample */
    uint8_t *bb; size_t bn;
    if (bwt_encode_block(in, n, &bb, &bn) < 0) return -1;
    double lest = (double)ls * (double)bn / (double)bs, ex = bwt_excess(n, lest, (double)bn);
    if (sn < n && ex > -0.03 * lest && ex < 0.03 * lest) { /* close: code LZ in full and compare exactly */
        uint8_t *lb; size_t ln;
        if (lz_compress(in, n, p, &lb, &ln) < 0) { free(bb); return -1; }
        lest = (double)ln; ex = bwt_excess(n, lest, (double)bn);
        if (ex <= 0) { free(bb); o->buf = lb; o->len = ln; return 0; }
        free(lb);
    }
    if (ex <= 0) { free(bb); return 0; }
    o->type = 1; o->buf = bb; o->len = bn;
    return 0;
}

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

/* A container is what follows the 15-byte header: u32 LE filter side length and the side, u32 LE word-transform side
 * length and its bytes, then (for a non-empty input) a mode byte and the body. Mode 2 (typed records, rec.h) has empty
 * sides and the body u32 LE payload length, the payload, and the container of the rest buffer (nothing when it is empty;
 * the rest container is never mode 2 itself). Returns 0 and a malloc'ed container, or -1 (out of memory). */
static int compress_container(uint8_t *in, size_t n, int allow_rec, uint8_t **cout, size_t *coutn);

static void put32(uint8_t *p, size_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static int compress_plain(uint8_t *in, size_t n, uint8_t **cout, size_t *coutn) {
    hz_params p = hz_params_default();
    p.tune = 1; /* per-file model tuning (lc/lp/pb and adaptation ladders) */
    uint8_t *side, *body, *tb = NULL, *wside = NULL; size_t sn, bn, tn = 0, wsn = 0;
    /* the word transform is used only when no block is BWT, so it runs after the block choice, on a copy of the input
     * (the filters rewrite the input in place); the copy is skipped when the transform cannot apply */
    uint8_t *orig = wrt_possible(in, n) ? (uint8_t *)malloc(n) : NULL;
    if (orig) memcpy(orig, in, n);
    uint8_t *lzin = in; size_t lzn = n; /* the filters rewrite lzin in place */
    if (filter_encode(lzin, lzn, &side, &sn) < 0) { free(orig); return -1; }
    /* blocks: LZ or BWT each; when none is BWT, the whole input is one LZ stream (mode 0) */
    size_t nb = lzn ? (lzn + BWT_MAX_BLOCK - 1) / BWT_MAX_BLOCK : 0, anybwt = 0;
    blk_out *bo = (blk_out *)calloc(nb ? nb : 1, sizeof *bo);
    if (!bo) return -1;
    for (size_t b = 0; b < nb; b++) {
        size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
        if (choose_block(lzin + off, m, &p, &bo[b]) < 0) return -1;
        anybwt |= bo[b].type == 1;
    }
    if (orig && !anybwt && wrt_encode(orig, n, &tb, &tn, &wside, &wsn) < 0) { free(orig); return -1; }
    free(orig);
    if (tb && !anybwt) { /* all LZ: code the word-transformed data instead, as one LZ stream */
        for (size_t b = 0; b < nb; b++) { free(bo[b].buf); bo[b].buf = NULL; }
        free(side);
        lzin = tb; lzn = tn; nb = 0;
        if (filter_encode(lzin, lzn, &side, &sn) < 0) return -1;
    }
    uint8_t mode = anybwt ? 1 : 0;
    if (!anybwt) {
        if (nb == 1 && bo[0].buf) { body = bo[0].buf; bn = bo[0].len; bo[0].buf = NULL; }
        else if (lz_compress(lzin, lzn, &p, &body, &bn) < 0) return -1;
        for (size_t b = 0; b < nb; b++) free(bo[b].buf);
    } else {
        bn = 0;
        for (size_t b = 0; b < nb; b++) {
            size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
            if (!bo[b].buf && lz_compress(lzin + off, m, &p, &bo[b].buf, &bo[b].len) < 0) return -1;
            if (bo[b].len > 0xFFFFFFFFu) { fprintf(stderr, "hz: block too large\n"); return -1; }
            bn += 5 + bo[b].len;
        }
        body = (uint8_t *)malloc(bn ? bn : 1);
        if (!body) return -1;
        for (size_t b = 0, o = 0; b < nb; b++) {
            body[o] = (uint8_t)bo[b].type;
            put32(body + o + 1, bo[b].len);
            memcpy(body + o + 5, bo[b].buf, bo[b].len);
            o += 5 + bo[b].len;
            free(bo[b].buf);
        }
    }
    free(bo);
    size_t cn = 4 + sn + 4 + wsn + (lzn ? 1 : 0) + bn;
    uint8_t *c = (uint8_t *)malloc(cn);
    if (!c) return -1;
    size_t o = 0;
    put32(c, sn); o = 4; if (sn) memcpy(c + o, side, sn);
    o += sn;
    put32(c + o, wsn); o += 4; if (wsn) memcpy(c + o, wside, wsn); o += wsn;
    if (lzn) c[o++] = mode;
    if (bn) memcpy(c + o, body, bn);
    free(tb); free(wside); free(side); free(body);
    *cout = c; *coutn = cn;
    return 0;
}

static int compress_container(uint8_t *in, size_t n, int allow_rec, uint8_t **cout, size_t *coutn) {
    uint8_t *rc = NULL; size_t rcn = 0; int sure = 0;
    if (allow_rec && n) { /* typed-record trial on the untouched input; the generic path below rewrites it */
        uint8_t *pay, *rest; size_t pn, rn;
        rec_plan *rp = NULL;
        int r = rec_plan_make(in, n, &rp);
        if (r < 0) return -1;
        if (r == 1) { /* does the typed coding look better than the generic coder on a slice of the records? */
            size_t so, sl, ls = 0;
            rec_plan_trial(rp, &so, &sl);
            uint8_t *sc = (uint8_t *)malloc(sl), *sb = NULL; /* the generic coder, filters included, on a copy of the slice */
            if (sc) { memcpy(sc, in + so, sl); if (compress_container(sc, sl, 0, &sb, &ls) < 0) ls = 0; free(sb); free(sc); }
            double lbpb = ls == 0 ? 0 : 8.0 * (double)ls / (double)sl;
            if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: records plan %.3f bpb, generic on a slice %.3f bpb\n", rec_plan_bpb(rp), lbpb);
            if (lbpb == 0 || rec_plan_bpb(rp) > REC_TRIAL_RATIO * lbpb) { rec_plan_free(rp); rp = NULL; r = 0; }
            else sure = rec_plan_bpb(rp) < REC_SURE_RATIO * lbpb; /* so clearly better that the generic coder is not run on the whole input */
        }
        if (r == 1) {
            int er = rec_plan_encode(rp, in, n, &pay, &pn, &rest, &rn);
            rec_plan_free(rp);
            if (er < 0) r = 0; /* out of memory for the typed path: the generic path may still fit */
        }
        if (r == 1) {
            uint8_t *ic = NULL; size_t icn = 0;
            if (rn && compress_container(rest, rn, 0, &ic, &icn) < 0) return -1;
            rcn = 4 + 4 + 1 + 4 + pn + icn;
            rc = (uint8_t *)malloc(rcn);
            if (!rc) return -1;
            memset(rc, 0, 8); rc[8] = 2; put32(rc + 9, pn);
            memcpy(rc + 13, pay, pn); if (icn) memcpy(rc + 13 + pn, ic, icn);
            free(ic); free(pay); free(rest);
        }
    }
    if (rc && sure) { *cout = rc; *coutn = rcn; return 0; }
    uint8_t *pc = NULL; size_t pcn = 0;
#ifdef HZ_REC_DEBUG
    if (getenv("HZ_NOPLAIN")) { *cout = rc ? rc : (uint8_t *)calloc(1, 1); *coutn = rc ? rcn : 0; return 0; }
#endif
    if (compress_plain(in, n, &pc, &pcn) < 0) { free(rc); return -1; }
    if (rc && rcn < pcn) { free(pc); *cout = rc; *coutn = rcn; }
    else { free(rc); *cout = pc; *coutn = pcn; }
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: plain %zu, records %zu\n", pcn, rcn);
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

static int decode_body(const uint8_t *in, size_t in_n, unsigned mode, uint8_t *out, size_t n, const hz_params *p) {
    if (mode == 0) return lz_decompress(in, in_n, out, n, p);
    if (mode != 1) return -1;
    size_t ip = 0;
    for (size_t off = 0; off < n; off += BWT_MAX_BLOCK) {
        size_t m = n - off < BWT_MAX_BLOCK ? n - off : BWT_MAX_BLOCK;
        if (in_n - ip < 5) return -1;
        unsigned type = in[ip];
        size_t len = 0;
        for (int i = 0; i < 4; i++) len |= (size_t)in[ip + 1 + i] << (8 * i);
        ip += 5;
        if (len > in_n - ip) return -1;
        if (type == 0) { if (lz_decompress(in + ip, len, out + off, m, p) < 0) return -1; }
        else if (type == 1) { if (bwt_decode_block(in + ip, len, out + off, m) < 0) return -1; }
        else return -1;
        ip += len;
    }
    return ip == in_n ? 0 : -1;
}

/* Mode 2: u32 LE payload length, the payload, then the container of the rest buffer (none when that is empty). */
static int decode_recs(const uint8_t *in, size_t in_n, uint8_t *out, size_t n, int depth) {
    if (depth > 0 || in_n < 4) return -1;
    size_t pn = 0;
    for (int i = 0; i < 4; i++) pn |= (size_t)in[i] << (8 * i);
    if (pn > in_n - 4) return -1;
    const uint8_t *pay = in + 4, *ic = pay + pn;
    size_t icn = in_n - 4 - pn, rn = rec_rest_size(pay, pn, n);
    if (rn == (size_t)-1 || rn > n || (rn == 0) != (icn == 0)) return -1;
    uint8_t *rest = (uint8_t *)malloc(rn ? rn : 1);
    if (!rest) return -1;
    int rc = -1;
    if (rn == 0 || decode_container(ic, icn, rest, rn, depth + 1) == 0) rc = rec_decode(pay, pn, rest, rn, out, n);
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
    if (in[used] == 2) { /* typed records: no filters, no word transform */
        if (sn || wsn) return -1;
        return decode_recs(in + used + 1, n - used - 1, out, size, depth);
    }
    if (wsn == 0) return decode_body(in + used + 1, n - used - 1, in[used], out, size, &p) < 0 || filter_decode(out, size, side, sn) < 0 ? -1 : 0;
    size_t tn = wrt_side_tlen(wside, wsn);
    uint8_t *tb = tn >= 1 && tn <= size + size / 4 + 4096 ? (uint8_t *)malloc(tn) : NULL; /* the encoder never expands by more */
    if (!tb) return -1;
    int rc = decode_body(in + used + 1, n - used - 1, in[used], tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, size) < 0 ? -1 : 0;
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
