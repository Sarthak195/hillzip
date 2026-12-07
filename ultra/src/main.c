/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HU" for the ultra track, version, u64 size, u32 CRC32C) and I/O.
 * After the filter side bytes come a u32 LE word-transform side length and its bytes (0: no transform; the encoder
 * uses the transform only when no block is BWT, since BWT codes the raw text better);
 * the body then codes the transformed data (the input itself without a transform), nothing for an empty input: a mode byte, then
 *   0: one LZ stream of the whole input;
 *   1: blocks of BWT_MAX_BLOCK bytes (the last one shorter), each a type byte (0 LZ, 1 BWT), a u32 LE
 *      payload length and the payload. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"
#include "bwt.h"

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

static int do_compress(void) {
    uint8_t *in; size_t n;
    if (read_all(stdin, &in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    hz_params p = hz_params_default();
    p.tune = 1; /* per-file model tuning (lc/lp/pb and adaptation ladders) */
    uint8_t *side, *body, *tb = NULL, *wside = NULL; size_t sn, bn, tn = 0, wsn = 0;
    if (n >= 0xFFFFFFF0u) { fprintf(stderr, "hz: input too large (limit is just under 4 GiB)\n"); return 1; } /* lz_compress match positions are 32-bit */
    uint32_t crc = hz_crc32c(in, n); /* of the original data: the transforms rewrite the data */
    /* the word transform is used only when no block is BWT, so it runs after the block choice, on a copy of the input
     * (the filters rewrite the input in place); the copy is skipped when the transform cannot apply */
    uint8_t *orig = wrt_possible(in, n) ? (uint8_t *)malloc(n) : NULL;
    if (orig) memcpy(orig, in, n);
    uint8_t *lzin = in; size_t lzn = n; /* the filters rewrite lzin in place */
    if (filter_encode(lzin, lzn, &side, &sn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    /* blocks: LZ or BWT each; when none is BWT, the whole input is one LZ stream (mode 0) */
    size_t nb = lzn ? (lzn + BWT_MAX_BLOCK - 1) / BWT_MAX_BLOCK : 0, anybwt = 0;
    blk_out *bo = (blk_out *)calloc(nb ? nb : 1, sizeof *bo);
    if (!bo) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    for (size_t b = 0; b < nb; b++) {
        size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
        if (choose_block(lzin + off, m, &p, &bo[b]) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
        anybwt |= bo[b].type == 1;
    }
    if (orig && !anybwt && wrt_encode(orig, n, &tb, &tn, &wside, &wsn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    free(orig);
    if (tb && !anybwt) { /* all LZ: code the word-transformed data instead, as one LZ stream */
        for (size_t b = 0; b < nb; b++) { free(bo[b].buf); bo[b].buf = NULL; }
        free(side);
        lzin = tb; lzn = tn; nb = 0;
        if (filter_encode(lzin, lzn, &side, &sn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    }
    uint8_t mode = anybwt ? 1 : 0;
    if (!anybwt) {
        if (nb == 1 && bo[0].buf) { body = bo[0].buf; bn = bo[0].len; bo[0].buf = NULL; }
        else if (lz_compress(lzin, lzn, &p, &body, &bn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
        for (size_t b = 0; b < nb; b++) free(bo[b].buf);
    } else {
        bn = 0;
        for (size_t b = 0; b < nb; b++) {
            size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
            if (!bo[b].buf && lz_compress(lzin + off, m, &p, &bo[b].buf, &bo[b].len) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
            if (bo[b].len > 0xFFFFFFFFu) { fprintf(stderr, "hz: block too large\n"); return 1; }
            bn += 5 + bo[b].len;
        }
        body = (uint8_t *)malloc(bn ? bn : 1);
        if (!body) { fprintf(stderr, "hz: out of memory\n"); return 1; }
        for (size_t b = 0, o = 0; b < nb; b++) {
            body[o] = (uint8_t)bo[b].type;
            for (int i = 0; i < 4; i++) body[o + 1 + i] = (uint8_t)(bo[b].len >> (8 * i));
            memcpy(body + o + 5, bo[b].buf, bo[b].len);
            o += 5 + bo[b].len;
            free(bo[b].buf);
        }
    }
    free(bo);
    uint8_t hdr[HZ_HEADER_SIZE + 4] = { HZ_MAGIC0, HZ_MAGIC1, HZ_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[HZ_HEADER_SIZE + i] = (uint8_t)(sn >> (8 * i));
    uint8_t wh[4];
    for (int i = 0; i < 4; i++) wh[i] = (uint8_t)(wsn >> (8 * i));
    if (write_all(hdr, sizeof hdr) < 0 || write_all(side, sn) < 0 || write_all(wh, 4) < 0 || write_all(wside, wsn) < 0 || (lzn && write_all(&mode, 1) < 0) || write_all(body, bn) < 0 || fflush(stdout) != 0) {
        fprintf(stderr, "hz: write error\n"); return 1;
    }
    free(tb); free(wside);
    free(side); free(body); free(in);
    return 0;
}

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
    hz_params p = hz_params_default();
    if (n < HZ_HEADER_SIZE + 4) { fprintf(stderr, "hz: truncated stream\n"); return 1; }
    size_t sn = 0;
    for (int i = 0; i < 4; i++) sn |= (size_t)in[HZ_HEADER_SIZE + i] << (8 * i);
    size_t used = HZ_HEADER_SIZE + 4;
    if (sn > n - used) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    const uint8_t *side = in + used;
    used += sn;
    if (n - used < 4) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    size_t wsn = 0;
    for (int i = 0; i < 4; i++) wsn |= (size_t)in[used + i] << (8 * i);
    used += 4;
    if (wsn > n - used) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    const uint8_t *wside = in + used;
    used += wsn;
    if (wsn == 0) {
        if (used >= n || decode_body(in + used + 1, n - used - 1, in[used], out, (size_t)size, &p) < 0 || filter_decode(out, (size_t)size, side, sn) < 0) {
            fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
        }
    } else {
        size_t tn = wrt_side_tlen(wside, wsn);
        uint8_t *tb = tn >= 1 && tn <= (size_t)size + (size_t)size / 4 + 4096 ? (uint8_t *)malloc(tn) : NULL; /* the encoder never expands by more */
        if (!tb) { fprintf(stderr, "hz: corrupt stream or out of memory\n"); return 1; }
        if (used >= n || decode_body(in + used + 1, n - used - 1, in[used], tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, (size_t)size) < 0) {
            fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
        }
        free(tb);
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
