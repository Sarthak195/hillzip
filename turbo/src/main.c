/* main.c: CLI ("hz c", "hz c -1" for the quicker level 1 encoder, "hz d"; stdin to stdout), stream header (magic "HT", version, u64 size, u32 CRC32C) and raw fd I/O. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "th.h"
#include "crc.h"

/* Large buffers (input and output of a big file): on Linux a 2 MiB aligned mapping advised for transparent huge pages, which makes
 * the first-touch faults (the main system cost of handling a big file) 512 times fewer. Anything else, or any failure, falls
 * back to malloc. big_free accepts both kinds. */
#define BIG_MIN ((size_t)256 << 10)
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
    if (n >= ((size_t)256 << 10) && n < SIZE_MAX / 2) { /* mid-size: one populating mapping is cheaper than a page fault per page */
        for (int i = 0; i < 2; i++) {
            if (bigs[i].base) continue;
            uint8_t *m = (uint8_t *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
            if (m == (uint8_t *)MAP_FAILED) break;
            bigs[i].base = m; bigs[i].p = m; bigs[i].len = n;
            return m;
        }
    }
#endif
    return (uint8_t *)malloc(n);
}
static uint8_t *map_p; /* input mapped straight from the page cache (never freed) */
static void big_free(uint8_t *p) {
    if (p == map_p) return;
#ifdef __linux__
    for (int i = 0; i < 2; i++) if (bigs[i].base && bigs[i].p == p) { munmap(bigs[i].base, bigs[i].len); bigs[i].base = NULL; return; }
#endif
    free(p);
}

/* Reads all of fd 0 into a malloc'ed buffer with TH_SLACK zeroed bytes after the data. */
static int read_all(uint8_t **buf, size_t *len) {
    struct stat st;
    size_t cap = 1 << 20, n = 0;
    if (fstat(0, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) cap = (size_t)st.st_size + 1;
#ifdef __linux__
    /* A regular file is mapped instead of copied: no read copy, no zeroed pages. The mapping is followed by an anonymous page, so the
     * TH_SLACK bytes past the end read as zeros whatever the file size. */
    if (cap > 1 && (uint64_t)st.st_size < (uint64_t)SIZE_MAX / 4 && lseek(0, 0, SEEK_CUR) == 0) {
        const size_t pg = 4096, fn = (size_t)st.st_size, ml = (fn + pg - 1) & ~(pg - 1);
        uint8_t *m = (uint8_t *)mmap(NULL, ml + pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m != (uint8_t *)MAP_FAILED) {
            if (mmap(m, fn, PROT_READ, MAP_PRIVATE | MAP_FIXED | MAP_POPULATE, 0, 0) != MAP_FAILED) { map_p = m; *buf = m; *len = fn; return 0; }
            munmap(m, ml + pg);
        }
    }
#endif
    uint8_t *b = big_alloc(cap + TH_SLACK);
    if (!b) return -1;
    for (;;) {
        if (n == cap) {
            if (cap > SIZE_MAX / 4) { big_free(b); return -1; }
            uint8_t *nb = (uint8_t *)malloc(cap * 2 + TH_SLACK);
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
    memset(b + n, 0, TH_SLACK);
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

static int put_out(const void *p, size_t n) { return write_all(p, n); }

/* level 1: enc1.c's quicker encoder, which hands its output to put_out behind the header; any other level: enc.c's */
static int do_compress(int level) {
    uint8_t *in; size_t n;
    if (read_all(&in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    uint8_t *body; size_t bn;
    if (n >= 0xFFFFFFF0u) { fprintf(stderr, "hz: input too large (limit is just under 4 GiB)\n"); return 1; } /* positions are 32-bit */
    uint32_t crc = hz_crc32c(in, n);
    uint8_t hdr[TH_HEADER_SIZE] = { TH_MAGIC0, TH_MAGIC1, TH_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    if (level == 1) {
        if (write_all(hdr, sizeof hdr) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
        if (th_compress1(in, n, put_out) < 0) { fprintf(stderr, "hz: compression failed (write error or out of memory)\n"); return 1; }
        big_free(in);
        return 0;
    }
    if (th_compress(in, n, &body, &bn) < 0) { fprintf(stderr, "hz: compression failed (input too large or out of memory)\n"); return 1; }
    if (write_all(hdr, sizeof hdr) < 0 || write_all(body, bn) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    big_free(in); /* body is never freed (see th_compress) */
    return 0;
}

static int do_decompress(void) {
    uint8_t *in; size_t n;
    if (read_all(&in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n < TH_HEADER_SIZE || in[0] != TH_MAGIC0 || in[1] != TH_MAGIC1) {
        fprintf(stderr, "hz: not a turbo stream (bad magic or truncated header)\n"); return 1;
    }
    if (in[2] != TH_VERSION) { fprintf(stderr, "hz: unsupported version %u\n", in[2]); return 1; }
    uint32_t want = 0;
    for (int i = 0; i < 4; i++) want |= (uint32_t)in[11 + i] << (8 * i);
    uint64_t size = 0;
    for (int i = 0; i < 8; i++) size |= (uint64_t)in[3 + i] << (8 * i);
    size_t body = n - TH_HEADER_SIZE;
    if (size > ((uint64_t)body << 17) || size > (uint64_t)SIZE_MAX / 2) { fprintf(stderr, "hz: declared size is impossible for this input\n"); return 1; }
    if (size == 0) { /* the encoder writes just the header */
        if (body != 0) { fprintf(stderr, "hz: trailing data after empty stream\n"); return 1; }
        if (want != hz_crc32c(NULL, 0)) { fprintf(stderr, "hz: checksum mismatch\n"); return 1; }
        big_free(in);
        return 0;
    }
    const uint8_t *ip = in + TH_HEADER_SIZE, *iend = in + n;
    uint8_t *out = big_alloc((size_t)size + TH_SLACK);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (th_decompress(ip, (size_t)(iend - ip), out, (size_t)size) < 0) { fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1; }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    if (write_all(out, (size_t)size) < 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    big_free(out); big_free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress(3);
    /* hz c -N, N one digit: level 1 is the quicker encoder, 2 to 9 the default one */
    if (argc == 3 && strcmp(argv[1], "c") == 0 && argv[2][0] == '-' && argv[2][1] >= '1' && argv[2][1] <= '9' && !argv[2][2])
        return do_compress(argv[2][1] - '0');
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c [-1] | hz d  (stdin -> stdout; -1: quicker, larger output)\n");
    return 2;
}
