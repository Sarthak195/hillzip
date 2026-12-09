/* bwt.c: Burrows-Wheeler block coder for text-like data.
 *
 * Encoder: suffix array by SA-IS (linear time, so long runs and periodic data stay fast), then
 * the BWT column L. The coder codes L directly with the binary range coder of rc.h:
 *  - a run flag (L[i] == L[i-1]) under two contexts (previous symbol and run length; run length
 *    and recent flag history), their probabilities averaged;
 *  - otherwise the symbol through a binary tree under two order-1 contexts (the previous symbol,
 *    and the symbol before the previous run), averaged.
 * Decoder: the symbol counts are stored, so each decoded symbol goes straight into its bucket of a
 * table of (next row, symbol) entries (32-bit, or 64-bit for blocks of 16 MiB and more). The inverse
 * transform walks the text forward through that table in BWT_CHAINS independent chains that start at
 * evenly spaced text positions (their rows are stored), so the cache misses of the walk overlap
 * instead of queueing. Costs on the bench core: about 9 ns per byte to decode (half entropy decoding,
 * half the walk), about 12 MB/s to encode.
 *
 * Block payload: u32 primary row, u8 chain count k, k x u32 chain start rows, a 32-byte bitmap of
 * the symbols present, a LEB128 count per present symbol, then the range coder stream. */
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

typedef struct {
    uint16_t runa[256 * 16];
    uint16_t runb[16 * 256];
    uint16_t syma[256][256];
    uint16_t symb[256][256];
} bw_model;

static void model_init(bw_model *m) {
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

static void bw_code_enc(rc_enc *e, bw_model *m, const uint8_t *L, size_t n) { bw_code(e, NULL, 0, m, L, n, NULL, 0, NULL, NULL, 0, NULL); }

/* Decoder loop: the same model and the same bits as bw_code with dec = 1, but with the coder state in locals
 * (written back once) and the stream read from a copy that is padded with 64 zero bytes, so the end of the
 * stream is tested once per symbol instead of once per renormalisation byte. One symbol takes at most 9 bit
 * decodes of at most 2 bytes each, so a read never gets more than 18 bytes past the stream's end, and a symbol
 * that did start past the end ends the block with err set (as the byte-wise check did). */
typedef struct { uint32_t next, end; } bw_bk;
#define BW_NORM(rng, cd, ip) do { if ((rng) < RC_TOP) { (rng) <<= 8; (cd) = ((cd) << 8) | *(ip)++; \
    if ((rng) < RC_TOP) { (rng) <<= 8; (cd) = ((cd) << 8) | *(ip)++; } } } while (0)
#define BW_PUT(TYPE) do { bw_bk *bk = &bks[c]; uint32_t w = bk->next; \
    if (w < bk->end) { TYPE *tp = (TYPE *)tab; tp[w] = (TYPE)((((uint64_t)i + (i >= primary)) << 8) | c); bk->next = w + 1; } \
    else *bad = 1; } while (0)
HZ_AI void bw_dec(rc_dec *d, bw_model *m, size_t n, void *tab, const int wide, bw_bk *bks, uint32_t primary, int *bad) {
    uint32_t range = d->range, code = d->code;
    const uint8_t *ip = d->p, *lim = d->end;
    unsigned prev = 0, q = 0, hist = 0;
    uint32_t rl = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned c;
        if (__builtin_expect(ip > lim, 0)) { d->err = 1; break; }
        if (i > 0) {
            unsigned rb = rl_bucket(rl);
            uint16_t *pa = &m->runa[prev * 16 + rb], *pb = &m->runb[rb * 256 + (hist & 255)];
            uint32_t bound = (range >> 16) * (((uint32_t)*pa + *pb) >> 1);
            unsigned f;
            if (code < bound) { range = bound; f = 0; upd(pa, 0, BW_RA); upd(pb, 0, BW_RB); }
            else { code -= bound; range -= bound; f = 1; upd(pa, 1, BW_RA); upd(pb, 1, BW_RB); }
            BW_NORM(range, code, ip);
            hist = (hist << 1) | f;
            if (f) { rl++; c = prev; goto put; }
        }
        {
            uint16_t *ta = m->syma[prev], *tbb = m->symb[q];
            unsigned t = 1;
#pragma GCC unroll 8
            for (int k = 0; k < 8; k++) {
                uint16_t *pa = &ta[t], *pb = &tbb[t];
                uint32_t bound = (range >> 16) * (((uint32_t)*pa + *pb) >> 1);
                if (code < bound) { range = bound; upd(pa, 0, BW_SA); upd(pb, 0, BW_SB); t <<= 1; }
                else { code -= bound; range -= bound; upd(pa, 1, BW_SA); upd(pb, 1, BW_SB); t = (t << 1) | 1; }
                BW_NORM(range, code, ip);
            }
            c = t & 255;
        }
        q = prev; prev = c; rl = 1;
    put:
        if (wide) BW_PUT(uint64_t); else BW_PUT(uint32_t);
    }
    if (ip > lim) d->err = 1;
    d->range = range; d->code = code; d->p = ip;
}

/* Walk k chains through tab (entries: next row << 8 | symbol of this row), writing out[0..n). Chain j writes
 * out[j * n / k ...) and starts at row[j]; the load of a chain's next entry is prefetched as soon as its row is
 * known, so the walk is not limited by what the core's window can reach over the k chains. */
HZ_AI void bw_walk(const void *tab, const int wide, uint8_t *out, size_t n, unsigned k, const uint32_t *row) {
#define TB(r) (wide ? (uint64_t)((const uint64_t *)tab)[r] : (uint64_t)((const uint32_t *)tab)[r])
/* prefetch into L2 (locality 2): measured faster than L1 (3) or L3 (1) hints on the bench core */
#define PF(r) do { if (wide) __builtin_prefetch((const uint64_t *)tab + (r), 0, 2); else __builtin_prefetch((const uint32_t *)tab + (r), 0, 2); } while (0)
    struct { size_t r; uint8_t *o; } ch[BWT_CHAINS];
    size_t len[BWT_CHAINS], mn = n;
    for (unsigned j = 0; j < k; j++) {
        size_t b0 = j * n / k;
        len[j] = (j + 1) * n / k - b0; ch[j].r = row[j]; ch[j].o = out + b0;
        if (len[j] < mn) mn = len[j];
    }
    for (size_t s = 0; s < mn; s++)
        for (unsigned j = 0; j < k; j++) {
            uint64_t v = TB(ch[j].r);
            ch[j].o[s] = (uint8_t)v;
            ch[j].r = (size_t)(v >> 8);
            PF(ch[j].r);
        }
    for (unsigned j = 0; j < k; j++)
        for (size_t s = mn; s < len[j]; s++) {
            uint64_t v = TB(ch[j].r);
            ch[j].o[s] = (uint8_t)v;
            ch[j].r = (size_t)(v >> 8);
        }
#undef TB
#undef PF
}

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

/* header: u32 primary, u8 k, k x u32 chain start rows, 32-byte bitmap of the symbols present,
 * a LEB128 count per present symbol; the range coder stream follows */
int bwt_encode_block(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n) {
    if (n == 0 || n > BWT_MAX_BLOCK) return -1;
    int32_t *SA = (int32_t *)big_alloc(n * sizeof(int32_t));
    uint8_t *L = (uint8_t *)malloc(n);
    bw_model *m = (bw_model *)malloc(sizeof *m);
    int rc = -1;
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
    for (size_t i = 0; i < n; i++) cnt[in[i]]++;
    rc_enc e;
    rc_enc_init(&e);
    model_init(m);
    model_init_tree(m, cnt);
    bw_code_enc(&e, m, L, n);
    rc_enc_flush(&e);
    if (e.err) { free(e.buf); goto done; }
    uint8_t hb[5 + 4 * BWT_CHAINS + 32 + 256 * 5];
    size_t hn = 5 + 4 * (size_t)k;
    put32(hb, primary);
    hb[4] = (uint8_t)k;
    for (unsigned j = 0; j < k; j++) put32(hb + 5 + 4 * j, start[j]);
    memset(hb + hn, 0, 32);
    for (int c = 0; c < 256; c++)
        if (cnt[c]) hb[hn + (c >> 3)] |= (uint8_t)(1u << (c & 7));
    hn += 32;
    for (int c = 0; c < 256; c++)
        for (uint32_t v = cnt[c]; v; v >>= 7) hb[hn++] = (uint8_t)((v & 127) | (v > 127 ? 128 : 0));
    uint8_t *ob = (uint8_t *)malloc(hn + e.len);
    if (!ob) { free(e.buf); goto done; }
    memcpy(ob, hb, hn);
    memcpy(ob + hn, e.buf, e.len);
    free(e.buf);
    *out = ob; *out_n = hn + e.len;
    rc = 0;
done:
    free(SA); free(L); free(m);
    return rc;
}

int bwt_decode_block(const uint8_t *in, size_t in_n, uint8_t *out, size_t n) {
    if (n == 0 || n > BWT_MAX_BLOCK || in_n < 5) return -1;
    uint32_t primary = get32(in);
    unsigned k = in[4];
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
    size_t sn = (size_t)(iend - ip);
    uint8_t *pad = (uint8_t *)malloc(sn + 64);
    int rc = -1, bad = 0;
    if (!m || !tab || !pad) goto done;
    memcpy(pad, ip, sn);
    memset(pad + sn, 0, 64);
    rc_dec d;
    if (rc_dec_init(&d, pad, sn) < 0) goto done;
    model_init(m);
    {
        uint32_t cn[256];
        for (int c = 0; c < 256; c++) cn[c] = S[c + 1] - S[c];
        model_init_tree(m, cn);
    }
    bw_bk bks[256];
    for (int c = 0; c < 256; c++) { bks[c].next = next[c]; bks[c].end = S[c + 1]; }
    /* row 0 (the sentinel's) loops on itself; a forged chain start can only make garbage, never stray */
    if (wide) ((uint64_t *)tab)[0] = 0; else ((uint32_t *)tab)[0] = 0;
    if (wide) bw_dec(&d, m, n, tab, 1, bks, primary, &bad);
    else bw_dec(&d, m, n, tab, 0, bks, primary, &bad);
    /* n symbols went into buckets of total size n with none overfull: every row is written */
    if (d.err || bad) goto done;
    if (wide) bw_walk(tab, 1, out, n, k, row);
    else bw_walk(tab, 0, out, n, k, row);
    rc = 0;
done:
    free(m); free(tab); free(pad);
    return rc;
}
