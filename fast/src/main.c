/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HF", version, u64 size, u32 CRC32C) and raw fd I/O. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "hf.h"
#include "crc.h"
#include "filter.h"

/* Large buffers (input and output of a big file): on Linux a 2 MiB aligned mapping advised for transparent huge pages, which makes
 * the first-touch faults (the main system cost of handling a big file) 512 times fewer. Anything else, or any failure, falls
 * back to malloc. big_free accepts both kinds. */
#define BIG_MIN ((size_t)2 << 20)
#define BIG_ALIGN ((size_t)2 << 20)
static struct { void *base, *p; size_t len; } bigs[2];
static uint8_t *big_alloc(size_t n) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    if (n >= BIG_MIN && n < SIZE_MAX - 2 * BIG_ALIGN) {
        for (int i = 0; i < 2; i++) {
            if (bigs[i].base) continue;
            size_t len = (n + BIG_ALIGN - 1) & ~(BIG_ALIGN - 1);
            uint8_t *m = (uint8_t *)mmap(NULL, len + BIG_ALIGN, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (m == (uint8_t *)MAP_FAILED) break;
            uint8_t *a = (uint8_t *)(((uintptr_t)m + BIG_ALIGN - 1) & ~(uintptr_t)(BIG_ALIGN - 1));
            madvise(a, len, MADV_HUGEPAGE);
            bigs[i].base = m; bigs[i].p = a; bigs[i].len = len + BIG_ALIGN;
            return a;
        }
    }
#endif
    return (uint8_t *)malloc(n);
}
static void big_free(uint8_t *p) {
#ifdef __linux__
    for (int i = 0; i < 2; i++) if (bigs[i].base && bigs[i].p == p) { munmap(bigs[i].base, bigs[i].len); bigs[i].base = NULL; return; }
#endif
    free(p);
}

/* Reads all of fd 0 into a malloc'ed buffer with HF_SLACK zeroed bytes after the data. */
static int read_all(uint8_t **buf, size_t *len) {
    struct stat st;
    size_t cap = 1 << 20, n = 0;
    if (fstat(0, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) cap = (size_t)st.st_size + 1;
    uint8_t *b = big_alloc(cap + HF_SLACK);
    if (!b) return -1;
    for (;;) {
        if (n == cap) {
            if (cap > SIZE_MAX / 4) { big_free(b); return -1; }
            uint8_t *nb = (uint8_t *)malloc(cap * 2 + HF_SLACK);
            if (!nb) { big_free(b); return -1; }
            memcpy(nb, b, n);
            big_free(b);
            b = nb; cap *= 2;
        }
        ssize_t r = read(0, b + n, cap - n);
        if (r < 0) { big_free(b); return -1; }
        if (r == 0) break;
        n += (size_t)r;
    }
    memset(b + n, 0, HF_SLACK);
    *buf = b; *len = n;
    return 0;
}

static int in_mapped; /* the decompression input is a file mapping, not a heap buffer */
#if defined(__linux__) && defined(MAP_POPULATE)
/* Decompression only reads its input, so a large regular file is mapped (MAP_POPULATE: the pages are in the page cache and one call
 * sets up the page tables) instead of copied. The decoder may read HF_SLACK bytes past the end: the zero tail of the last page gives
 * them, so a file that leaves less room than that is read the usual way. */
static int map_input(uint8_t **buf, size_t *len) {
    struct stat st;
    if (fstat(0, &st) || !S_ISREG(st.st_mode) || st.st_size < (off_t)BIG_MIN || lseek(0, 0, SEEK_CUR) != 0) return -1;
    size_t sz = (size_t)st.st_size, pg = (size_t)sysconf(_SC_PAGESIZE), rem = sz & (pg - 1);
    if (rem == 0 || rem > pg - HF_SLACK) return -1;
    void *m = mmap(NULL, sz, PROT_READ, MAP_PRIVATE | MAP_POPULATE, 0, 0);
    if (m == MAP_FAILED) return -1;
    *buf = (uint8_t *)m; *len = sz; in_mapped = 1;
    return 0;
}
#else
static int map_input(uint8_t **buf, size_t *len) { (void)buf; (void)len; return -1; }
#endif

#if defined(__linux__) && defined(FALLOC_FL_KEEP_SIZE)
/* A regular-file stdout gets its blocks reserved in one call before the data is written (the size stays what the writes make it), which
 * makes the writes cheaper for the file system. Pipes, append mode and file systems without support are left alone. */
static void reserve_output(size_t n) {
    struct stat st;
    int fl = fcntl(1, F_GETFL);
    off_t at = lseek(1, 0, SEEK_CUR);
    if (fl < 0 || (fl & O_APPEND) || at < 0 || fstat(1, &st) || !S_ISREG(st.st_mode)) return;
    if (fallocate(1, FALLOC_FL_KEEP_SIZE, at, (off_t)n)) return;
}
#else
static void reserve_output(size_t n) { (void)n; }
#endif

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
    uint8_t *body, *side; size_t bn, sn;
    if (n >= 0xFFFFFFF0u) { fprintf(stderr, "hz: input too large (limit is just under 4 GiB)\n"); return 1; } /* positions are 32-bit */
    uint32_t crc = hz_crc32c(in, n); /* of the original data: filter_encode rewrites the buffer in place */
    if (filter_encode(in, n, &side, &sn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    if (hf_compress(in, n, &p, &body, &bn) < 0) { fprintf(stderr, "hz: compression failed (input too large or out of memory)\n"); return 1; }
    uint8_t hdr[HF_HEADER_SIZE] = { HF_MAGIC0, HF_MAGIC1, HF_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    buf_t sb = { 0, 0, 0 };
    if (buf_varint(&sb, (uint32_t)sn) || buf_put(&sb, side, sn)) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    if (write_all(hdr, sizeof hdr) < 0 || write_all(sb.p, sb.n) < 0 || write_all(body, bn) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    free(body); big_free(in); free(side); free(sb.p);
    return 0;
}

static int do_decompress(void) {
    uint8_t *in; size_t n;
    if (map_input(&in, &n) < 0 && read_all(&in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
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
    if (size == 0) { /* the encoder writes just the header and a zero filter side length */
        if (body != 1 || in[HF_HEADER_SIZE]) { fprintf(stderr, "hz: trailing data after empty stream\n"); return 1; }
        if (want != hz_crc32c(NULL, 0)) { fprintf(stderr, "hz: checksum mismatch\n"); return 1; }
        if (!in_mapped) big_free(in);
        return 0;
    }
    const uint8_t *ip = in + HF_HEADER_SIZE, *iend = in + n;
    uint32_t sn;
    if (get_varint(&ip, iend, &sn) || sn > (size_t)(iend - ip)) { fprintf(stderr, "hz: corrupt filter description\n"); return 1; }
    const uint8_t *side = ip;
    ip += sn;
    uint8_t *out = big_alloc((size_t)size + HF_SLACK);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (hf_decompress(ip, (size_t)(iend - ip), out, (size_t)size) < 0) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    if (filter_decode(out, (size_t)size, side, sn) < 0) { fprintf(stderr, "hz: corrupt filter description\n"); return 1; }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    reserve_output((size_t)size);
    if (write_all(out, (size_t)size) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    big_free(out); if (!in_mapped) big_free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress();
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c|d  (stdin -> stdout)\n");
    return 2;
}
