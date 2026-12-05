/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HF", version, u64 size, u32 CRC32C) and raw fd I/O. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "hf.h"
#include "crc.h"

/* Reads all of fd 0 into a malloc'ed buffer with HF_SLACK zeroed bytes after the data. */
static int read_all(uint8_t **buf, size_t *len) {
    struct stat st;
    size_t cap = 1 << 20, n = 0;
    if (fstat(0, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) cap = (size_t)st.st_size + 1;
    uint8_t *b = (uint8_t *)malloc(cap + HF_SLACK);
    if (!b) return -1;
    for (;;) {
        if (n == cap) {
            if (cap > SIZE_MAX / 4) { free(b); return -1; }
            uint8_t *nb = (uint8_t *)realloc(b, cap * 2 + HF_SLACK);
            if (!nb) { free(b); return -1; }
            b = nb; cap *= 2;
        }
        ssize_t r = read(0, b + n, cap - n);
        if (r < 0) { free(b); return -1; }
        if (r == 0) break;
        n += (size_t)r;
    }
    memset(b + n, 0, HF_SLACK);
    *buf = b; *len = n;
    return 0;
}

static int write_all(const void *p, size_t n) {
    const uint8_t *c = (const uint8_t *)p;
    while (n) {
        ssize_t w = write(1, c, n > (1u << 30) ? (1u << 30) : n);
        if (w <= 0) return -1;
        c += w; n -= (size_t)w;
    }
    return 0;
}

static int do_compress(void) {
    uint8_t *in; size_t n;
    if (read_all(&in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    hf_params p = hf_params_default();
    uint8_t *body; size_t bn;
    if (hf_compress(in, n, &p, &body, &bn) < 0) { fprintf(stderr, "hz: compression failed (input too large or out of memory)\n"); return 1; }
    uint8_t hdr[HF_HEADER_SIZE] = { HF_MAGIC0, HF_MAGIC1, HF_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    uint32_t crc = hz_crc32c(in, n);
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    if (write_all(hdr, sizeof hdr) < 0 || write_all(body, bn) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    free(body); free(in);
    return 0;
}

static int do_decompress(void) {
    uint8_t *in; size_t n;
    if (read_all(&in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n < HF_HEADER_SIZE || in[0] != HF_MAGIC0 || in[1] != HF_MAGIC1) {
        fprintf(stderr, "hz: not an hf stream (bad magic or truncated header)\n"); return 1;
    }
    if (in[2] != HF_VERSION) { fprintf(stderr, "hz: unsupported version %u\n", in[2]); return 1; }
    uint32_t want = 0;
    for (int i = 0; i < 4; i++) want |= (uint32_t)in[11 + i] << (8 * i);
    uint64_t size = 0;
    for (int i = 0; i < 8; i++) size |= (uint64_t)in[3 + i] << (8 * i);
    size_t body = n - HF_HEADER_SIZE;
    if (size > ((uint64_t)body << 17) || size > (uint64_t)SIZE_MAX / 2) { fprintf(stderr, "hz: declared size is impossible for this input\n"); return 1; }
    if (size == 0) {
        if (body) { fprintf(stderr, "hz: trailing data after empty stream\n"); return 1; }
        if (want != hz_crc32c(NULL, 0)) { fprintf(stderr, "hz: checksum mismatch\n"); return 1; }
        free(in);
        return 0;
    }
    uint8_t *out = (uint8_t *)malloc((size_t)size + HF_SLACK);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (hf_decompress(in + HF_HEADER_SIZE, body, out, (size_t)size) < 0) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    if (write_all(out, (size_t)size) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    free(out); free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress();
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c|d  (stdin -> stdout)\n");
    return 2;
}
