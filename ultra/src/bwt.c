/* bwt.c: Burrows-Wheeler block coder for text-like data.
 *
 * Encoder: suffix array by SA-IS (linear time, so long runs and periodic data stay fast), then
 * the BWT column L. The coder codes L directly with the binary range coder of rc.h:
 *  - a run flag (L[i] == L[i-1]) under two contexts (previous symbol and run length; run length
 *    and recent flag history), their probabilities averaged;
 *  - otherwise the symbol through a binary tree under two order-1 contexts (the previous symbol,
 *    and the symbol before the previous run), averaged.
 * A second, strong coder (chosen per block by the caller, from both codings' sizes and its decode
 * time) refines each tree bit with an SSE stage under (previous symbol, node): about 1.2% smaller
 * on text for about 25 ns more decode time per byte of its output.
 * Decoder: the symbol counts are stored, so each decoded symbol goes straight into its bucket of a
 * table of (next row, symbol) entries (32-bit, or 64-bit for blocks of 16 MiB and more). The inverse
 * transform walks the text forward through that table in BWT_CHAINS independent chains that start at
 * evenly spaced text positions (their rows are stored), so the cache misses of the walk overlap
 * instead of queueing. Costs on the bench core: about 9 ns per byte to decode (half entropy decoding,
 * half the walk), about 12 MB/s to encode.
 *
 * Block payload: u32 primary row, u8 chain count k (plus 128 for the strong coder), k x u32 chain
 * start rows, a 32-byte bitmap of the symbols present, a LEB128 count per present symbol, then the
 * range coder stream. */
#include <stdlib.h>
#include <string.h>
#include "bwt.h"
#include "rc.h"
#if defined(__linux__)
#include <sys/mman.h>
#endif

#ifndef BWT_CHAINS
#define BWT_CHAINS 32
#endif

/* ---------------- SA-IS ---------------- */
/* Suffix array of T[0..n) (bytes when T8 is set, else ints in [0, K)), with a virtual sentinel
 * smaller than every symbol. SA needs n entries. Returns 0, or -1 when out of memory. */
#define CH(i) (T8 ? (int32_t)T8[i] : T32[i])
#define TS(i) ((tb[(size_t)(i) >> 3] >> ((i) & 7)) & 1) /* 1: S-type */
#define ISLMS(i) ((i) > 0 && TS(i) && !TS((i) - 1))

static void bkt_set(const int32_t *cnt, int32_t *bkt, int32_t K, int end) {
    int32_t s = 0;
    for (int32_t c = 0; c < K; c++) { s += cnt[c]; bkt[c] = end ? s : s - cnt[c]; }
}

static void induce(const uint8_t *T8, const int32_t *T32, int32_t *SA, int32_t n, int32_t K, const int32_t *cnt, int32_t *bkt, const uint8_t *tb) {
    bkt_set(cnt, bkt, K, 0);
    SA[bkt[CH(n - 1)]++] = n - 1; /* the sentinel suffix comes first; its predecessor is L-type */
    for (int32_t i = 0; i < n; i++) {
        int32_t j = SA[i] - 1;
        if (j >= 0 && !TS(j)) SA[bkt[CH(j)]++] = j;
    }
    bkt_set(cnt, bkt, K, 1);
    for (int32_t i = n - 1; i >= 0; i--) {
        int32_t j = SA[i] - 1;
        if (j >= 0 && TS(j)) SA[--bkt[CH(j)]] = j;
    }
}

static int sais(const uint8_t *T8, const int32_t *T32, int32_t *SA, int32_t n, int32_t K) {
    if (n == 1) { SA[0] = 0; return 0; }
    uint8_t *tb = (uint8_t *)calloc(((size_t)n >> 3) + 1, 1);
    int32_t *cnt = (int32_t *)calloc((size_t)K, sizeof(int32_t));
    int32_t *bkt = (int32_t *)malloc((size_t)K * sizeof(int32_t));
    int rc = -1;
    if (!tb || !cnt || !bkt) goto done;
    for (int32_t i = n - 2; i >= 0; i--) {
        int32_t a = CH(i), b = CH(i + 1);
        if (a < b || (a == b && TS(i + 1))) tb[(size_t)i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    for (int32_t i = 0; i < n; i++) cnt[CH(i)]++;
    /* stage 1: sort the LMS substrings */
    for (int32_t i = 0; i < n; i++) SA[i] = -1;
    bkt_set(cnt, bkt, K, 1);
    for (int32_t i = 1; i < n; i++)
        if (ISLMS(i)) SA[--bkt[CH(i)]] = i;
    induce(T8, T32, SA, n, K, cnt, bkt, tb);
    int32_t m = 0;
    for (int32_t i = 0; i < n; i++)
        if (ISLMS(SA[i])) SA[m++] = SA[i];
    for (int32_t i = m; i < n; i++) SA[i] = -1;
    /* name them: equal substrings (same symbols and types up to and including the next LMS) share a name */
    int32_t name = 0, prev = -1;
    for (int32_t i = 0; i < m; i++) {
        int32_t p = SA[i], diff = 1;
        if (prev >= 0) {
            for (int32_t d = 0;; d++) {
                if (p + d == n || prev + d == n) break; /* the substring holding the sentinel is unique */
                if (CH(p + d) != CH(prev + d) || TS(p + d) != TS(prev + d)) break;
                if (d > 0 && ISLMS(p + d)) { diff = 0; break; } /* both reached their next LMS together */
            }
        }
        if (diff) { name++; prev = p; }
        SA[m + (p >> 1)] = name - 1;
    }
    int32_t *s1 = SA + n - m;
    for (int32_t i = n - 1, j = n; i >= m; i--)
        if (SA[i] >= 0) s1[--j - n + m] = SA[i];
    /* stage 2: sort the reduced string */
    if (name < m) {
        if (sais(NULL, s1, SA, m, name) < 0) goto done;
    } else {
        for (int32_t i = 0; i < m; i++) SA[s1[i]] = i;
    }
    for (int32_t i = 1, j = 0; i < n; i++)
        if (ISLMS(i)) s1[j++] = i;
    for (int32_t i = 0; i < m; i++) SA[i] = s1[SA[i]];
    /* stage 3: induce the full order from the sorted LMS suffixes */
    for (int32_t i = m; i < n; i++) SA[i] = -1;
    bkt_set(cnt, bkt, K, 1);
    for (int32_t i = m - 1; i >= 0; i--) {
        int32_t j = SA[i];
        SA[i] = -1;
        SA[--bkt[CH(j)]] = j;
    }
    induce(T8, T32, SA, n, K, cnt, bkt, tb);
    rc = 0;
done:
    free(tb); free(cnt); free(bkt);
    return rc;
}
#undef CH
#undef TS
#undef ISLMS

/* ---------------- model ---------------- */
#ifndef BW_RA
#define BW_RA 4 /* run flag, symbol context */
#endif
#ifndef BW_RB
#define BW_RB 7 /* run flag, history context */
#endif
#ifndef BW_SA
#define BW_SA 3 /* symbol tree, previous symbol */
#endif
#ifndef BW_SB
#define BW_SB 4 /* symbol tree, symbol before the run */
#endif

/* The strong coder's secondary estimate (SSE): per (previous symbol, tree node), BS_NB buckets over the mixed
 * probability, each an adaptive probability that replaces 3/4 of the mix. */
#define BS_QB 12
#define BS_NB ((65536 >> BS_QB) + 1)
#ifndef BS_SR
#define BS_SR 6
#endif
#ifndef BS_LV
#define BS_LV 8 /* tree levels with SSE */
#endif

typedef struct {
    uint16_t runa[256 * 16];
    uint16_t runb[16 * 256];
    uint16_t syma[256][256];
    uint16_t symb[256][256];
    uint16_t (*sse)[256][BS_NB]; /* strong coder only, else NULL: [previous symbol][node][bucket] */
} bw_model;

static void model_init(bw_model *m) {
    m->sse = NULL;
    for (size_t i = 0; i < sizeof m->runa / 2; i++) m->runa[i] = 32768;
    for (size_t i = 0; i < sizeof m->runb / 2; i++) m->runb[i] = 32768;
    for (int c = 0; c < 256; c++)
        for (int j = 0; j < 256; j++) m->syma[c][j] = m->symb[c][j] = 32768;
}

/* The symbol tree's counters start halfway between 1/2 and the block's order-0 split of their node, from the symbol
 * counts both sides have, so a context seen for the first time starts nearer order 0. Decode cost: none per symbol. */
static void model_init_tree(bw_model *m, const uint32_t *cnt) {
    uint64_t w[512];
    uint16_t p0[256];
    for (int c = 0; c < 256; c++) w[256 + c] = cnt[c];
    for (int t = 255; t >= 1; t--) w[t] = w[2 * t] + w[2 * t + 1];
    p0[0] = 32768;
    for (int t = 1; t < 256; t++) {
        uint64_t v = (((2 * w[2 * t] + 1) << 16) / (2 * w[t] + 2) + 32768) >> 1;
        p0[t] = (uint16_t)(v < 64 ? 64 : v > 65472 ? 65472 : v);
    }
    for (int c = 0; c < 256; c++) {
        memcpy(m->syma[c], p0, sizeof p0);
        memcpy(m->symb[c], p0, sizeof p0);
    }
}

/* The strong coder's SSE table, rows only for the symbols present (the previous symbol is always one of them, or 0 at
 * the start). Returns -1 when out of memory. */
static int model_init_sse(bw_model *m, const uint32_t *cnt) {
    m->sse = (uint16_t (*)[256][BS_NB])malloc(256 * sizeof *m->sse);
    if (!m->sse) return -1;
    uint16_t row[BS_NB];
    for (int j = 0; j < BS_NB; j++) {
        uint32_t v = (uint32_t)j << BS_QB;
        row[j] = (uint16_t)(v < 64 ? 64 : v > 65472 ? 65472 : v);
    }
    for (int c = 0; c < 256; c++)
        if (cnt[c] || c == 0)
            for (int t = 0; t < 256; t++) memcpy(m->sse[c][t], row, sizeof row);
    return 0;
}

static inline unsigned rl_bucket(uint32_t rl) {
    if (rl < 8) return rl;
    unsigned b = 8 + (31 - (unsigned)__builtin_clz(rl)) - 3;
    return b > 15 ? 15 : b;
}

/* p: probability of a zero bit, 1/65536 */
static inline void upd(uint16_t *p, int bit, int r) {
    if (bit) *p -= *p >> r;
    else *p += (65536 - *p) >> r;
}

HZ_AI void bw_ebit(rc_enc *e, uint32_t p0, int bit) {
    uint32_t bound = (e->range >> 16) * p0;
    if (!bit) e->range = bound;
    else { e->low += bound; e->range -= bound; }
    while (e->range < RC_TOP) { e->range <<= 8; rc_enc_shift_low(e); }
}

HZ_AI int bw_dbit(rc_dec *d, uint32_t p0) {
    uint32_t bound = (d->range >> 16) * p0;
    int bit;
    if (d->code < bound) { d->range = bound; bit = 0; }
    else { d->code -= bound; d->range -= bound; bit = 1; }
    while (d->range < RC_TOP) {
        uint32_t b = 0;
        if (d->p < d->end) b = *d->p++; else d->err = 1;
        d->range <<= 8; d->code = (d->code << 8) | b;
    }
    return bit;
}

HZ_AI int bw_bit2(rc_enc *e, rc_dec *d, const int dec, uint16_t *pa, int ra, uint16_t *pb, int rb, int bit) {
    uint32_t p = ((uint32_t)*pa + *pb) >> 1; /* counters stay in [15, 65521], so p needs no clamp */
    if (dec) bit = bw_dbit(d, p); else bw_ebit(e, p, bit);
    upd(pa, bit, ra); upd(pb, bit, rb);
    return bit;
}

/* Code L[0..n). Encoder: reads L. Decoder: L is NULL; the symbol c at index i belongs to row
 * i + (i >= primary), and the entry row << 8 | c is appended to c's bucket in tab (32-bit entries,
 * or 64-bit when wide; next[c] is the bucket's fill point, end[c] its end; an overfull bucket sets
 * *bad and is not written). */
HZ_AI void bw_code(rc_enc *e, rc_dec *d, const int dec, bw_model *m, const uint8_t *L, size_t n,
                   void *tab, const int wide, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    unsigned prev = 0, q = 0, hist = 0;
    uint32_t rl = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned c;
        if (i > 0) {
            unsigned rb = rl_bucket(rl);
            int f = bw_bit2(e, d, dec, &m->runa[prev * 16 + rb], BW_RA, &m->runb[rb * 256 + (hist & 255)], BW_RB, dec ? 0 : L[i] == prev);
            hist = (hist << 1) | (unsigned)f;
            if (f) { rl++; c = prev; goto put; }
        }
        c = dec ? 0 : L[i];
        {
            unsigned t = 1;
            uint16_t *ta = m->syma[prev], *tbb = m->symb[q];
            for (int k = 7; k >= 0; k--) {
                int b = bw_bit2(e, d, dec, &ta[t], BW_SA, &tbb[t], BW_SB, (c >> k) & 1);
                t = (t << 1) | (unsigned)b;
            }
            c = t & 255;
        }
        q = prev; prev = c; rl = 1;
    put:
        if (dec) {
            uint32_t w = next[c];
            if (w < end[c]) {
                uint64_t rw = i + (i >= primary);
                if (wide) ((uint64_t *)tab)[w] = rw << 8 | c;
                else ((uint32_t *)tab)[w] = (uint32_t)(rw << 8 | c);
                next[c] = w + 1;
            }
            else *bad = 1;
        }
    }
}

HZ_AI int bw_bitp(rc_enc *e, rc_dec *d, const int dec, uint32_t p, int bit) {
    if (dec) return bw_dbit(d, p);
    bw_ebit(e, p, bit);
    return bit;
}

/* The strong coder: as bw_code (same run flag, same tree counters), but each tree bit's average of the two counters
 * picks a bucket of the SSE of (previous symbol, node), and p = (average + 3 x bucket) / 4. The tree looks one level
 * ahead: both children's probabilities are formed while a node's bit is coded (they are other entries than the node's),
 * so a mispredicted bit waits for a select instead of two dependent loads. An overfull bucket sets *bad and stops (the
 * symbol is one the counts do not have, and the SSE has no row for it). */
HZ_AI void bs_code(rc_enc *e, rc_dec *d, const int dec, bw_model *m, const uint8_t *L, size_t n,
                   void *tab, const int wide, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    unsigned prev = 0, q = 0, hist = 0;
    uint32_t rl = 0, pr;
    uint16_t junk = 0, *scr;
    /* the root's probability for the context (prev, q), formed as soon as the context is known: only run flags are coded
     * until the tree is next used, and they touch none of its entries */
#define BS_ROOT()                                                                                                       do {                                                                                                                    pr = ((uint32_t)m->syma[prev][1] + m->symb[q][1]) >> 1;                                                             scr = &junk;                                                                                                        if (BS_LV > 0) { scr = &m->sse[prev][1][(pr + (1u << (BS_QB - 1))) >> BS_QB]; pr = (pr + 3u * *scr) >> 2; }     } while (0)
    BS_ROOT();
    for (size_t i = 0; i < n; i++) {
        unsigned c;
        if (i > 0) {
            unsigned rb = rl_bucket(rl);
            int f = bw_bit2(e, d, dec, &m->runa[prev * 16 + rb], BW_RA, &m->runb[rb * 256 + (hist & 255)], BW_RB, dec ? 0 : L[i] == prev);
            hist = (hist << 1) | (unsigned)f;
            if (f) { rl++; c = prev; goto put; }
        }
        {
            unsigned cc = dec ? 0 : L[i], t = 1;
            uint16_t *ta = m->syma[prev], *tbb = m->symb[q];
            uint16_t (*ss)[BS_NB] = m->sse[prev];
            uint32_t p = pr;
            uint16_t *sc = scr;
            for (int k = 7; k > 0; k--) {
                uint32_t xa, xb; /* the children's counters side by side, each pair in one load */
                memcpy(&xa, &ta[2 * t], 4); memcpy(&xb, &tbb[2 * t], 4);
                uint32_t pp = ((xa >> 1) & 0x7FFF7FFFu) + ((xb >> 1) & 0x7FFF7FFFu) + (xa & xb & 0x00010001u); /* (a + b) >> 1 per half */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                uint32_t p0 = pp >> 16, p1 = pp & 65535;
#else
                uint32_t p0 = pp & 65535, p1 = pp >> 16;
#endif
                uint16_t *s0 = &junk, *s1 = &junk;
                if (8 - k < BS_LV) {
                    s0 = &ss[2 * t][(p0 + (1u << (BS_QB - 1))) >> BS_QB]; s1 = &ss[2 * t + 1][(p1 + (1u << (BS_QB - 1))) >> BS_QB];
                    p0 = (p0 + 3u * *s0) >> 2; p1 = (p1 + 3u * *s1) >> 2;
                }
                int b = bw_bitp(e, d, dec, p, (int)(cc >> k) & 1);
                upd(&ta[t], b, BW_SA); upd(&tbb[t], b, BW_SB);
                upd(sc, b, BS_SR);
                sc = b ? s1 : s0;
                p = b ? p1 : p0;
                t = 2 * t + (unsigned)b;
            }
            int b = bw_bitp(e, d, dec, p, (int)cc & 1);
            upd(&ta[t], b, BW_SA); upd(&tbb[t], b, BW_SB);
            upd(sc, b, BS_SR);
            c = (2 * t + (unsigned)b) & 255;
        }
        q = prev; prev = c; rl = 1;
        if (dec && next[c] >= end[c]) { *bad = 1; return; } /* a symbol the counts do not have: the SSE has no row for it */
        BS_ROOT();
    put:
        if (dec) {
            uint32_t w = next[c];
            if (w < end[c]) {
                uint64_t rw = i + (i >= primary);
                if (wide) ((uint64_t *)tab)[w] = rw << 8 | c;
                else ((uint32_t *)tab)[w] = (uint32_t)(rw << 8 | c);
                next[c] = w + 1;
            }
            else { *bad = 1; return; }
        }
    }
#undef BS_ROOT
}

static void bw_code_enc(rc_enc *e, bw_model *m, const uint8_t *L, size_t n) { bw_code(e, NULL, 0, m, L, n, NULL, 0, NULL, NULL, 0, NULL); }
static void bw_code_dec32(rc_dec *d, bw_model *m, size_t n, void *tab, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    bw_code(NULL, d, 1, m, NULL, n, tab, 0, next, end, primary, bad);
}
static void bw_code_dec64(rc_dec *d, bw_model *m, size_t n, void *tab, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    bw_code(NULL, d, 1, m, NULL, n, tab, 1, next, end, primary, bad);
}
static void bs_code_enc(rc_enc *e, bw_model *m, const uint8_t *L, size_t n) { bs_code(e, NULL, 0, m, L, n, NULL, 0, NULL, NULL, 0, NULL); }
static void bs_code_dec32(rc_dec *d, bw_model *m, size_t n, void *tab, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    bs_code(NULL, d, 1, m, NULL, n, tab, 0, next, end, primary, bad);
}
static void bs_code_dec64(rc_dec *d, bw_model *m, size_t n, void *tab, uint32_t *next, const uint32_t *end, uint32_t primary, int *bad) {
    bs_code(NULL, d, 1, m, NULL, n, tab, 1, next, end, primary, bad);
}

/* Walk k chains through tab (entries: next row << 8 | symbol of this row), writing out[0..n). */
#define WALK(TYPE)                                                                       do {                                                                                     const TYPE *tb_ = (const TYPE *)tab;                                                 size_t pos[BWT_CHAINS], r[BWT_CHAINS], len[BWT_CHAINS], mn = n;                      for (unsigned j = 0; j < k; j++) {                                                       pos[j] = j * n / k; len[j] = (j + 1) * n / k - pos[j]; r[j] = row[j];                if (len[j] < mn) mn = len[j];                                                    }                                                                                    for (size_t s = 0; s < mn; s++)                                                          for (unsigned j = 0; j < k; j++) {                                                       TYPE v = tb_[r[j]];                                                                  out[pos[j]++] = (uint8_t)v; r[j] = (size_t)(v >> 8);                             }                                                                                for (unsigned j = 0; j < k; j++)                                                         for (size_t s = mn; s < len[j]; s++) {                                                   TYPE v = tb_[r[j]];                                                                  out[pos[j]++] = (uint8_t)v; r[j] = (size_t)(v >> 8);                             }                                                                            } while (0)

/* ---------------- block coder ---------------- */
static void *big_alloc(size_t bytes) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    const size_t al = (size_t)2 << 20;
    size_t sz = (bytes + al - 1) & ~(al - 1);
    void *q = aligned_alloc(al, sz);
    if (q) madvise(q, sz, MADV_HUGEPAGE);
    return q;
#else
    return malloc(bytes);
#endif
}

static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static unsigned chain_count(size_t n) { return n >= (size_t)BWT_CHAINS * 64 ? BWT_CHAINS : 1; }

/* header: u32 primary, u8 k | 128 when the strong coder codes the block, k x u32 chain start rows, 32-byte bitmap of
 * the symbols present, a LEB128 count per present symbol; the range coder stream follows */
static int put_block(const uint8_t *hb, size_t hn, rc_enc *e, uint8_t **out, size_t *out_n) {
    rc_enc_flush(e);
    if (e->err) { free(e->buf); return -1; }
    uint8_t *ob = (uint8_t *)malloc(hn + e->len);
    if (!ob) { free(e->buf); return -1; }
    memcpy(ob, hb, hn);
    memcpy(ob + hn, e->buf, e->len);
    free(e->buf);
    *out = ob; *out_n = hn + e->len;
    return 0;
}

int bwt_encode_block2(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **out2, size_t *out2_n) {
    if (n == 0 || n > BWT_MAX_BLOCK) return -1;
    int32_t *SA = (int32_t *)big_alloc(n * sizeof(int32_t));
    uint8_t *L = (uint8_t *)malloc(n);
    bw_model *m = (bw_model *)malloc(sizeof *m);
    int rc = -1;
    if (out) *out = NULL;
    if (out2) *out2 = NULL;
    if (m) m->sse = NULL;
    if (!SA || !L || !m) goto done;
    if (sais(in, NULL, SA, (int32_t)n, 256) < 0) goto done;
    unsigned k = chain_count(n);
    uint32_t start[BWT_CHAINS], primary = 0, cnt[256] = { 0 };
    /* chain j starts at text position j * n / k */
    L[0] = in[n - 1]; /* row 0: the empty suffix */
    size_t o = 1;
    for (size_t i = 0; i < n; i++) {
        uint32_t s = (uint32_t)SA[i];
        if (s == 0) primary = (uint32_t)(i + 1);
        else L[o++] = in[s - 1];
        size_t j = ((uint64_t)s * k + n - 1) / n; /* the only chain that can start at s */
        if (j < k && (uint64_t)j * n / k == s) start[j] = (uint32_t)(i + 1);
    }
    free(SA); SA = NULL;
    for (size_t i = 0; i < n; i++) cnt[in[i]]++;
    uint8_t hb[5 + 4 * BWT_CHAINS + 32 + 256 * 5];
    size_t hn = 5 + 4 * (size_t)k;
    put32(hb, primary);
    for (unsigned j = 0; j < k; j++) put32(hb + 5 + 4 * j, start[j]);
    memset(hb + hn, 0, 32);
    for (int c = 0; c < 256; c++)
        if (cnt[c]) hb[hn + (c >> 3)] |= (uint8_t)(1u << (c & 7));
    hn += 32;
    for (int c = 0; c < 256; c++)
        for (uint32_t v = cnt[c]; v; v >>= 7) hb[hn++] = (uint8_t)((v & 127) | (v > 127 ? 128 : 0));
    if (out) {
        rc_enc e;
        rc_enc_init(&e);
        model_init(m);
        model_init_tree(m, cnt);
        bw_code_enc(&e, m, L, n);
        hb[4] = (uint8_t)k;
        if (put_block(hb, hn, &e, out, out_n) < 0) goto done;
    }
    if (out2) {
        rc_enc e;
        rc_enc_init(&e);
        model_init(m);
        model_init_tree(m, cnt);
        if (model_init_sse(m, cnt) < 0) goto done;
        bs_code_enc(&e, m, L, n);
        hb[4] = (uint8_t)(k | 128);
        if (put_block(hb, hn, &e, out2, out2_n) < 0) goto done;
    }
    rc = 0;
done:
    if (rc < 0) {
        if (out) { free(*out); *out = NULL; }
        if (out2) { free(*out2); *out2 = NULL; }
    }
    if (m) free(m->sse);
    free(SA); free(L); free(m);
    return rc;
}

int bwt_encode_block(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n) {
    return bwt_encode_block2(in, n, out, out_n, NULL, NULL);
}

int bwt_decode_block(const uint8_t *in, size_t in_n, uint8_t *out, size_t n) {
    if (n == 0 || n > BWT_MAX_BLOCK || in_n < 5) return -1;
    uint32_t primary = get32(in);
    unsigned k = in[4] & 127, strong = in[4] >> 7;
    size_t hn = 5 + 4 * (size_t)k;
    if (k != chain_count(n) || primary > n || in_n < hn + 32) return -1;
    uint32_t row[BWT_CHAINS];
    for (unsigned j = 0; j < k; j++) {
        row[j] = get32(in + 5 + 4 * j);
        if (row[j] > n) return -1;
    }
    /* bucket of symbol c: rows [S[c], S[c + 1]); row 0 is the sentinel's */
    uint32_t S[257], next[256];
    const uint8_t *bm = in + hn, *ip = in + hn + 32, *iend = in + in_n;
    uint64_t tot = 1;
    for (int c = 0; c < 256; c++) {
        uint64_t v = 0;
        if (bm[c >> 3] >> (c & 7) & 1) {
            for (int sh = 0;; sh += 7) {
                if (ip >= iend || sh > 28) return -1;
                uint8_t b = *ip++;
                v |= (uint64_t)(b & 127) << sh;
                if (!(b & 128)) break;
            }
            if (v == 0) return -1;
        }
        S[c] = (uint32_t)tot; next[c] = (uint32_t)tot;
        tot += v;
        if (tot > (uint64_t)n + 1) return -1;
    }
    if (tot != (uint64_t)n + 1) return -1;
    S[256] = (uint32_t)tot;
    bw_model *m = (bw_model *)malloc(sizeof *m);
    int wide = n + 1 > ((size_t)1 << 24);
    void *tab = big_alloc((n + 1) * (wide ? 8 : 4));
    int rc = -1, bad = 0;
    if (m) m->sse = NULL;
    if (!m || !tab) goto done;
    rc_dec d;
    if (rc_dec_init(&d, ip, (size_t)(iend - ip)) < 0) goto done;
    model_init(m);
    {
        uint32_t cn[256];
        for (int c = 0; c < 256; c++) cn[c] = S[c + 1] - S[c];
        model_init_tree(m, cn);
        if (strong && model_init_sse(m, cn) < 0) goto done;
    }
    /* row 0 (the sentinel's) loops on itself; a forged chain start can only make garbage, never stray */
    if (wide) ((uint64_t *)tab)[0] = 0;
    else ((uint32_t *)tab)[0] = 0;
    if (strong) {
        if (wide) bs_code_dec64(&d, m, n, tab, next, S + 1, primary, &bad);
        else bs_code_dec32(&d, m, n, tab, next, S + 1, primary, &bad);
    } else {
        if (wide) bw_code_dec64(&d, m, n, tab, next, S + 1, primary, &bad);
        else bw_code_dec32(&d, m, n, tab, next, S + 1, primary, &bad);
    }
    /* n symbols went into buckets of total size n with none overfull: every row is written */
    if (d.err || bad) goto done;
    if (wide) WALK(uint64_t);
    else WALK(uint32_t);
    rc = 0;
done:
    if (m) free(m->sse);
    free(m); free(tab);
    return rc;
}
