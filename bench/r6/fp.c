// fp: sampled content fingerprints of a byte stream, to find overlap between data sets (round 6).
// A 64-bit rolling hash runs over every 32-byte window; the window's hash is mixed (splitmix64 finalizer) and kept
// when (mixed & 255) == 0, i.e. about 1 window in 256. Kept hashes are sorted and made unique.
//   fp [-w] -o OUT [-W OUTW] < stream     write the fingerprints as raw little-endian uint64 to OUT.
//                                          -w first drops ASCII whitespace (space, tab, CR, LF) from the stream, so
//                                          re-wrapped text (FASTA, prose) still matches. -W also writes, in the same
//                                          pass, the whitespace-stripped fingerprints to OUTW (then OUT is the plain
//                                          mode unless -w is given as well).
//   fp match [-w] REF.bin... < query      prints one line: <n> <found_1> ... <found_k>, where n is the number of
//                                          unique fingerprints of the query and found_i how many of them are in REF_i.
//                                          Use -w only against references made with -w (or -W).
// Memory: 8 bytes per DISTINCT kept window (repeats of the previous hash are skipped, and the vector is sorted and made
// unique whenever it passes 4M entries), at worst about 1/32 of the input size; the references are read fully.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN 32
#ifndef SAMPLE_MASK
#define SAMPLE_MASK 255ULL                             // keep 1 window in 256 (a -D is for tests)
#endif
#ifndef FP_THR
#define FP_THR ((size_t)1 << 22)                       // compaction threshold in entries (a -D is for tests)
#endif
static const uint64_t B = 0x9E3779B97F4A7C15ULL | 1;   // odd multiplier

typedef struct { uint64_t *v; size_t n, cap, thr; uint64_t last; int have; } vec;
typedef struct { uint8_t ring[WIN]; unsigned pos; uint64_t h, bp; uint64_t cnt; int strip; vec out; } stream;

static void *xrealloc(void *p, size_t n) { p = realloc(p, n); if (!p) { fprintf(stderr, "fp: out of memory\n"); exit(2); } return p; }
static uint64_t mix(uint64_t x) { x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ULL; x ^= x >> 27; x *= 0x94D049BB133111EBULL; x ^= x >> 31; return x; }
static int cmp64(const void *a, const void *b);
static void compact(vec *a);
// A hash equal to the one pushed just before is skipped (a long constant run adds one entry, not one per window), and
// when the vector passes a threshold it is sorted and made unique (the threshold doubles if that frees less than half),
// so memory stays bounded by the number of DISTINCT kept hashes whatever the input, not by its length.
static void push(vec *a, uint64_t x) {
    if (a->have && x == a->last) return;
    a->last = x; a->have = 1;
    if (a->n == a->cap) {
        if (!a->thr) a->thr = FP_THR;                                      // 4M entries = 32 MB
        if (a->n >= a->thr) { compact(a); if (a->n > a->thr / 2) a->thr *= 2; }
        if (a->n == a->cap) { a->cap = a->cap ? a->cap * 2 : 1 << 16; if (a->cap > a->thr) a->cap = a->thr; a->v = xrealloc(a->v, a->cap * 8); }
    }
    a->v[a->n++] = x;
}
static int cmp64(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }

static void st_init(stream *s, int strip) {
    memset(s, 0, sizeof *s); s->strip = strip; s->bp = 1;
    for (int i = 0; i < WIN; i++) s->bp *= B;                // B^WIN mod 2^64
}
static inline void st_byte(stream *s, uint8_t c) {
    if (s->strip && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) return;
    uint8_t old = s->ring[s->pos];
    s->ring[s->pos] = c; s->pos = (s->pos + 1) & (WIN - 1);
    s->h = s->h * B + (uint64_t)c + 1;
    if (s->cnt >= WIN) s->h -= ((uint64_t)old + 1) * s->bp;   // window slides: drop the byte that left
    s->cnt++;
    if (s->cnt >= WIN) { uint64_t m = mix(s->h); if ((m & SAMPLE_MASK) == 0) push(&s->out, m); }
}
static void compact(vec *a) {                              // sort + unique, in place
    if (a->n > 1) qsort(a->v, a->n, 8, cmp64);
    size_t k = 0;
    for (size_t i = 0; i < a->n; i++) if (i == 0 || a->v[i] != a->v[i - 1]) a->v[k++] = a->v[i];
    a->n = k;
}
static void st_finish(stream *s) { compact(&s->out); }
static void feed(stream **ss, int ns) {
    static uint8_t buf[1 << 20]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, stdin)) > 0)
        for (int j = 0; j < ns; j++) { stream *s = ss[j]; for (size_t i = 0; i < n; i++) st_byte(s, buf[i]); }
    if (ferror(stdin)) { fprintf(stderr, "fp: read error\n"); exit(2); }
}
static void write_out(const char *path, vec *a) {
    FILE *f = fopen(path, "wb");
    if (!f || (a->n && fwrite(a->v, 8, a->n, f) != a->n) || fclose(f)) { fprintf(stderr, "fp: cannot write %s\n", path); exit(2); }
}
static uint64_t *load(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "fp: cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz % 8) { fprintf(stderr, "fp: %s is not a fingerprint file\n", path); exit(2); }
    uint64_t *v = xrealloc(NULL, sz ? (size_t)sz : 8);
    if (sz && fread(v, 8, (size_t)sz / 8, f) != (size_t)sz / 8) { fprintf(stderr, "fp: short read %s\n", path); exit(2); }
    fclose(f); *n = (size_t)sz / 8; return v;
}
static int has(const uint64_t *v, size_t n, uint64_t x) {
    size_t lo = 0, hi = n;
    while (lo < hi) { size_t mid = lo + (hi - lo) / 2; if (v[mid] < x) lo = mid + 1; else hi = mid; }
    return lo < n && v[lo] == x;
}

int main(int argc, char **argv) {
    int match = argc > 1 && !strcmp(argv[1], "match"), strip = 0, i = match ? 2 : 1;
    const char *o = NULL, *ow = NULL;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "-w")) strip = 1;
        else if (!strcmp(argv[i], "-o") && !match && i + 1 < argc) o = argv[++i];
        else if (!strcmp(argv[i], "-W") && !match && i + 1 < argc) ow = argv[++i];
        else { fprintf(stderr, "fp: bad option %s\n", argv[i]); return 2; }
    }
    if (match) {
        if (i >= argc) { fprintf(stderr, "usage: fp match [-w] REF.bin... < query\n"); return 2; }
        stream s; st_init(&s, strip); stream *ss[1] = { &s }; feed(ss, 1); st_finish(&s);
        printf("%zu", s.out.n);
        for (; i < argc; i++) {
            size_t n; uint64_t *r = load(argv[i], &n); size_t found = 0;
            for (size_t k = 0; k < s.out.n; k++) found += has(r, n, s.out.v[k]);
            printf(" %zu", found); free(r);
        }
        printf("\n"); return 0;
    }
    if (!o && !ow) { fprintf(stderr, "usage: fp [-w] -o OUT [-W OUTW] < stream | fp match [-w] REF.bin... < query\n"); return 2; }
    stream a, b; st_init(&a, strip); st_init(&b, 1); stream *ss[2]; int ns = 0;
    if (o) ss[ns++] = &a;
    if (ow) ss[ns++] = &b;
    feed(ss, ns);
    if (o) { st_finish(&a); write_out(o, &a.out); fprintf(stderr, "fp: %zu fingerprints -> %s\n", a.out.n, o); }
    if (ow) { st_finish(&b); write_out(ow, &b.out); fprintf(stderr, "fp: %zu fingerprints (whitespace dropped) -> %s\n", b.out.n, ow); }
    return 0;
}
