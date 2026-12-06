/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HU" for the ultra track, version, u64 size, u32 CRC32C) and I/O. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"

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
    if (wrt_encode(in, n, &tb, &tn, &wside, &wsn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    uint8_t *lzin = tb ? tb : in; size_t lzn = tb ? tn : n; /* the word transform leaves in untouched; the filters rewrite lzin in place */
    if (filter_encode(lzin, lzn, &side, &sn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    if (lz_compress(lzin, lzn, &p, &body, &bn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    uint8_t hdr[HZ_HEADER_SIZE + 4] = { HZ_MAGIC0, HZ_MAGIC1, HZ_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[HZ_HEADER_SIZE + i] = (uint8_t)(sn >> (8 * i));
    uint8_t wh[4];
    for (int i = 0; i < 4; i++) wh[i] = (uint8_t)(wsn >> (8 * i));
    if (write_all(hdr, sizeof hdr) < 0 || write_all(side, sn) < 0 || write_all(wh, 4) < 0 || write_all(wside, wsn) < 0 || write_all(body, bn) < 0 || fflush(stdout) != 0) {
        fprintf(stderr, "hz: write error\n"); return 1;
    }
    free(tb); free(wside);
    free(side); free(body); free(in);
    return 0;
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
        if (lz_decompress(in + used, n - used, out, (size_t)size, &p) < 0 || filter_decode(out, (size_t)size, side, sn) < 0) {
            fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
        }
    } else {
        size_t tn = wrt_side_tlen(wside, wsn);
        uint8_t *tb = tn >= 1 && tn <= (size_t)size + (size_t)size / 4 + 4096 ? (uint8_t *)malloc(tn) : NULL; /* the encoder never expands by more */
        if (!tb) { fprintf(stderr, "hz: corrupt stream or out of memory\n"); return 1; }
        if (lz_decompress(in + used, n - used, tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, (size_t)size) < 0) {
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
