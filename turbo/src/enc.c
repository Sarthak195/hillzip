/* enc.c: encoder. Per block: a one-pass greedy parser (long and short hash tables, repeat offset checks, one-byte lazy step,
 * step-ahead on incompressible stretches), then literals (one Huffman table) and sequences (FSE) are coded. */
#include <stdio.h>
#include <stdlib.h>
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "th.h"
#ifdef T_PROF
#include <time.h>
static double tt[6]; static size_t cn_seq, cn_lit, cn_it;
static inline double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
#define TM(k, x) do { double t0_ = now(); x; tt[k] += now() - t0_; } while (0)
#define PCNT(x) (x)++
#else
#define TM(k, x) x
#define PCNT(x) ((void)0)
#endif

#ifndef T_LOG8
#define T_LOG8 18 /* long (8-byte) hash table, log2 entries of 4 bytes */
#endif
#ifndef T_LOG4
#define T_LOG4 15 /* short hash table */
#endif
#ifndef T_MLS
#define T_MLS 5 /* bytes hashed for the short table */
#endif
#ifndef T_SS
#define T_SS 7 /* step grows by one every 2^T_SS literals since the last match */
#endif
#ifndef T_SB
#define T_SB 16 /* a match shorter than 8 must save more than T_SB + log2(distance) bits over coding its bytes as literals */
#endif
#ifndef T_SBR
#define T_SBR 8 /* the same for a repeat offset */
#endif
#ifndef T_KS
#define T_KS 3 /* positions indexed at the start of a match (start + 1 ...) */
#endif
#ifndef T_KE
#define T_KE 5 /* and at its end (end - 1 ...) */
#endif
#ifndef T_LZG
#define T_LZG 1
#endif
#define PMASK ((1u << TH_WINDOW_LOG) - 1) /* table entries hold the position modulo the window */

static inline uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t hash8(uint64_t v) { return (uint32_t)((v * 0xCF1BBCDCB7A56463ull) >> (64 - T_LOG8)); }
static inline uint32_t hash4(uint64_t v) { return (uint32_t)(((v << (64 - 8 * T_MLS)) * 0x9E3779B185EBCA87ull) >> (64 - T_LOG4)); }
/* entry: position (26 bits) | 6-bit tag of the first 4 bytes at that position, so most false candidates cost no data access */
#define TAG6(v) (((uint32_t)(v) * 0x9E3779B1u) >> 26)
#define ENT(pos, v) (((uint32_t)(pos) & PMASK) | TAG6(v) << 26)

/* number of equal bytes at a and b, a stopping at alimit (a + 8 <= alimit on entry) */
static inline uint32_t count(const uint8_t *a, const uint8_t *b, const uint8_t *alimit) {
    const uint8_t *s = a;
    while (a + 8 <= alimit) {
        uint64_t x = rd64(a) ^ rd64(b);
        if (x) return (uint32_t)(a - s) + ((uint32_t)__builtin_ctzll(x) >> 3);
        a += 8; b += 8;
    }
    while (a < alimit && *a == *b) { a++; b++; }
    return (uint32_t)(a - s);
}

/* Zeroed table memory; on Linux a 2 MiB aligned mapping advised for transparent huge pages (random probes then cost far fewer TLB misses). */
static void *tbl_alloc(size_t n) {
#if defined(__linux__) && defined(MADV_HUGEPAGE) && !defined(T_NOTHP)
    const size_t A = (size_t)2 << 20;
    size_t len = (n + A - 1) & ~(A - 1);
    uint8_t *m = (uint8_t *)mmap(NULL, len + A, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m != (uint8_t *)MAP_FAILED) {
        uint8_t *a = (uint8_t *)(((uintptr_t)m + A - 1) & ~(uintptr_t)(A - 1));
        madvise(a, len, MADV_HUGEPAGE);
        return a; /* never freed: the process ends after one stream */
    }
#endif
    return calloc(1, n);
}

typedef struct {
    const uint8_t *base;
    uint32_t *t8, *t4;
    uint32_t rep[TH_NREP];
    uint32_t lb16; /* literal cost in 1/16 bit per byte, from the previous block */
} enc_t;

static inline void wild_copy(uint8_t *d, const uint8_t *s, size_t n) {
    uint8_t *e = d + n;
    do { memcpy(d, s, 16); d += 16; s += 16; } while (d < e);
}

/* Length of the match of the data at ip with the data one distance d back, 0 when the entry e (tag 't6') is not a usable candidate. */
#define CAND(ent, t6, ipp, posv, lenv, dv) do { \
        (lenv) = 0; \
        if (((ent) >> 26) == (t6)) { \
            (dv) = ((posv) - (ent)) & PMASK; \
            if ((dv) - 1u < (posv)) { (lenv) = count((ipp), (ipp) - (dv), iend); if ((lenv) < 4) (lenv) = 0; } \
        } \
    } while (0)

/* Parses [bs, be) into sequences and literals (tail literals included in lits). */
static uint32_t parse(enc_t *e, size_t bs, size_t be, th_seq *seqs, uint8_t *lits, uint32_t *nlits_out) {
    const uint8_t *const base = e->base;
    const uint8_t *ip = base + bs, *anchor = ip, *const iend = base + be;
    const uint8_t *const ilimit = be - bs >= 16 ? iend - 8 : ip;
    uint32_t *const t8 = e->t8, *const t4 = e->t4;
    uint32_t rep0 = e->rep[0], rep1 = e->rep[1], rep2 = e->rep[2];
    uint32_t nseq = 0;
    const uint32_t lb16 = e->lb16;
    uint8_t *lp = lits;
    while (ip < ilimit) {
        PCNT(cn_it);
        const uint32_t pos = (uint32_t)(ip - base);
        const uint64_t v8 = rd64(ip);
        const uint32_t t6 = TAG6(v8), i8 = hash8(v8), i4 = hash4(v8);
        const uint32_t e8 = t8[i8], e4 = t4[i4];
        const uint32_t me = (pos & PMASK) | t6 << 26;
        t8[i8] = me; t4[i4] = me;
        const uint8_t *mp = NULL;
        uint32_t mlen = 0, ofv, dist = 0, d8 = 0, d4 = 0;
        if (pos + 1 >= rep0 && rd32(ip + 1) == rd32(ip + 1 - rep0)) { /* repeat offset at the next byte */
            ip++;
            mlen = 4 + count(ip + 4, ip + 4 - rep0, iend);
            ofv = 0;
            goto emit;
        }
        {
            uint32_t m8, m4;
            CAND(e8, t6, ip, pos, m8, d8);
            if (m8 >= 8) { mp = ip - d8; mlen = m8; goto found; }
            CAND(e4, t6, ip, pos, m4, d4);
            if (m8 | m4) {
                if (m4 > m8) { mp = ip - d4; mlen = m4; } else { mp = ip - d8; mlen = m8; }
            } else {
                ip += 1 + ((size_t)(ip - anchor) >> T_SS);
                continue;
            }
#ifndef T_LZ2
            { /* a short match: is there a long one one byte later? */
                const uint64_t v1 = rd64(ip + 1);
                const uint32_t j8 = hash8(v1), t1 = TAG6(v1), eb = t8[j8];
                t8[j8] = ((pos + 1) & PMASK) | t1 << 26;
                uint32_t mb, db = 0;
                CAND(eb, t1, ip + 1, pos + 1, mb, db);
                if (mb >= 8) { ip++; mp = ip - db; mlen = mb; }
            }
#else
            if (mlen < T_LZ2) { /* is there a longer match one byte later? */
                const uint64_t v1 = rd64(ip + 1);
                const uint32_t j8 = hash8(v1), j4 = hash4(v1), t1 = TAG6(v1), eb = t8[j8], ec = t4[j4];
                const uint32_t me1 = ((pos + 1) & PMASK) | t1 << 26;
                t8[j8] = me1; t4[j4] = me1;
                uint32_t mb, db = 0, mc, dc = 0;
                CAND(eb, t1, ip + 1, pos + 1, mb, db);
                CAND(ec, t1, ip + 1, pos + 1, mc, dc);
                if (mc > mb) { mb = mc; db = dc; }
                if (mb > mlen + T_LZG) { ip++; mp = ip - db; mlen = mb; }
            }
#endif
        }
    found:
        if (anchor < ip) { /* extend backwards over the literals before the match */
            size_t maxb = (size_t)(ip - anchor), mb = (size_t)(mp - base);
            maxb = maxb < mb ? maxb : mb;
            if (mb >= 8) {
                const uint64_t x = rd64(ip - 8) ^ rd64(mp - 8);
                size_t n = x ? (size_t)(__builtin_clzll(x) >> 3) : 8;
                n = n < maxb ? n : maxb;
                ip -= n; mp -= n; mlen += (uint32_t)n; maxb -= n;
                if (n == 8) while (maxb && ip[-1] == mp[-1]) { ip--; mp--; mlen++; maxb--; }
            } else while (maxb && ip[-1] == mp[-1]) { ip--; mp--; mlen++; maxb--; }
        }
        dist = (uint32_t)(ip - mp);
        ofv = dist == rep0 ? 0 : dist == rep1 ? 1 : dist == rep2 ? 2 : dist + 2;
        if (mlen < 8 && mlen * lb16 < (ofv < 3 ? T_SBR * 16 : T_SB * 16 + 16 * (31u - (uint32_t)__builtin_clz(dist)))) { ip += 1 + ((size_t)(ip - anchor) >> T_SS); continue; }
#ifdef T_DEBUG
        if (dist == 0 || memcmp(ip, mp, 4)) { fprintf(stderr, "MP BAD pos %zu dist %u mlen %u\n", (size_t)(ip - base), dist, mlen); abort(); }
#endif
    emit:;
#ifdef T_DEBUG
        { uint32_t dd = ofv == 0 ? rep0 : ofv == 1 ? rep1 : ofv == 2 ? rep2 : ofv - 2; if (memcmp(ip, ip - dd, 4)) { fprintf(stderr, "PARSE BAD ofv %u dd %u rep %u %u %u pos %zu ll %zu mlen %u\n", ofv, dd, rep0, rep1, rep2, (size_t)(ip - base), (size_t)(ip - anchor), mlen); abort(); } }
#endif
        {
            const uint32_t ll = (uint32_t)(ip - anchor);
            if (ll) { wild_copy(lp, anchor, ll); lp += ll; }
            seqs[nseq].ll = ll; seqs[nseq].ml = mlen - TH_MINMATCH; seqs[nseq].ofv = ofv; nseq++;
            { /* repeat offsets (the decoder's rep_sel) */
                const uint32_t r0 = rep0, r1 = rep1, r2 = rep2;
                rep0 = ofv == 0 ? r0 : ofv == 1 ? r1 : ofv == 2 ? r2 : ofv - 2;
                rep1 = ofv == 0 ? r1 : r0;
                rep2 = ofv <= 1 ? r2 : r1;
            }
            const uint8_t *ms = ip;
            ip += mlen; anchor = ip;
            { const uint64_t wn = rd64(ip); __builtin_prefetch(&t8[hash8(wn)]); __builtin_prefetch(&t4[hash4(wn)]); }
            if (ip < ilimit) { /* index the first T_KS and last T_KE positions of the match (the ones the next matches most likely start from) */
                uint32_t k = 1;
                for (; k <= T_KS && k < mlen; k++) { const uint32_t pp = (uint32_t)(ms - base) + k; const uint64_t w = rd64(base + pp); const uint32_t en = ENT(pp, w); t8[hash8(w)] = en; t4[hash4(w)] = en; }
                uint32_t j = mlen > T_KE + T_KS ? T_KE : mlen > k ? mlen - k : 0;
                for (; j >= 1; j--) { const uint8_t *q = ip - j; const uint32_t pp = (uint32_t)(q - base); const uint64_t w = rd64(q); const uint32_t en = ENT(pp, w); t8[hash8(w)] = en; t4[hash4(w)] = en; }
            }
            /* immediate matches at the second repeat offset */
            while (ip < ilimit && (uint32_t)(ip - base) >= rep1 && rd32(ip) == rd32(ip - rep1)) {
                const uint32_t ml2 = 4 + count(ip + 4, ip + 4 - rep1, iend);
                seqs[nseq].ll = 0; seqs[nseq].ml = ml2 - TH_MINMATCH; seqs[nseq].ofv = 1; nseq++;
                { uint32_t t = rep0; rep0 = rep1; rep1 = t; }
                const uint32_t pp = (uint32_t)(ip - base);
                const uint64_t w = rd64(ip);
                const uint32_t en = ENT(pp, w); t8[hash8(w)] = en; t4[hash4(w)] = en;
                ip += ml2; anchor = ip;
            }
        }
    }
    {
        const uint32_t ll = (uint32_t)(iend - anchor);
        if (ll) memcpy(lp, anchor, ll);
        lp += ll;
    }
    e->rep[0] = rep0; e->rep[1] = rep1; e->rep[2] = rep2;
    *nlits_out = (uint32_t)(lp - lits);
    return nseq;
}

static int emit_block(buf_t *ob, const uint8_t *lits, uint32_t nlits, const th_seq *seqs, uint32_t nseq, size_t *litbytes) {
    size_t h = ob->n;
    unsigned lm, sm = 0;
    int le; if (buf_byte(ob, 0) || buf_varint(ob, nlits)) return -1;
    size_t l0 = ob->n;
    TM(2, le = lits_encode(ob, lits, nlits, &lm)); if (le) return -1;
    *litbytes = ob->n - l0;
    if (buf_varint(ob, nseq)) return -1;
    int se = 0; if (nseq) TM(3, se = seqs_encode(ob, seqs, nseq, &sm)); if (se) return -1;
    ob->p[h] = (uint8_t)(lm | sm << 2);
    return 0;
}

static int flush_raw(buf_t *ob, const uint8_t *in, size_t at, size_t len) {
    if (!len) return 0;
    if (buf_byte(ob, TH_BLOCK_RAW) || buf_varint(ob, (uint32_t)len)) return -1;
    return buf_put(ob, in + at, len);
}

int th_compress(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n) {
    buf_t ob = { 0, 0, 0 };
    *out = NULL; *out_n = 0;
    if (n == 0) { *out = (uint8_t *)malloc(1); return *out ? 0 : -1; }
    if (n > 0xFFFFFFF0u) return -1;
    enc_t e;
    e.base = in; e.rep[0] = 1; e.rep[1] = 4; e.rep[2] = 8; e.lb16 = 96;
    uint8_t *t8 = (uint8_t *)tbl_alloc(((size_t)4 << T_LOG8) + ((size_t)4 << T_LOG4)), *t4 = t8;
    e.t8 = (uint32_t *)t8; e.t4 = (uint32_t *)(t8 + ((size_t)4 << T_LOG8));
    th_seq *seqs = (th_seq *)malloc(sizeof(th_seq) * (TH_BLOCK / 3 + 16));
    uint8_t *lits = (uint8_t *)malloc(TH_BLOCK + 64);
    uint8_t *lst = (uint8_t *)malloc(lits_state_size()), *sst = (uint8_t *)malloc(seqs_state_size());
    if (!t8 || !t4 || !seqs || !lits || !lst || !sst) goto fail;
    if (buf_reserve(&ob, n + (n >> 4) + (4u << 20))) goto fail;
    seqs_reset(); lits_reset();
    size_t raw_at = 0, raw_n = 0;
    for (size_t bs = 0; bs < n;) {
        size_t be = n - bs > TH_BLOCK ? bs + TH_BLOCK : n;
        uint32_t L = (uint32_t)(be - bs), nlits, rep_save[TH_NREP];
        memcpy(rep_save, e.rep, sizeof rep_save);
        uint32_t nseq; TM(0, nseq = parse(&e, bs, be, seqs, lits, &nlits));
#ifdef T_PROF
        cn_seq += nseq; cn_lit += nlits;
#endif
#ifdef T_DEBUG
        {
            uint32_t rp[3] = { rep_save[0], rep_save[1], rep_save[2] };
            size_t o = bs; const uint8_t *lq = lits;
            for (uint32_t q = 0; q < nseq; q++) {
                for (uint32_t k = 0; k < seqs[q].ll; k++) if (in[o + k] != lq[k]) { fprintf(stderr, "lit mismatch seq %u\n", q); abort(); }
                o += seqs[q].ll; lq += seqs[q].ll;
                uint32_t d = rep_apply(rp, seqs[q].ofv);
                if (d > o) { fprintf(stderr, "bad dist seq %u d %u o %zu\n", q, d, o); abort(); }
                for (uint32_t k = 0; k < seqs[q].ml + 3; k++) if (in[o + k] != in[o + k - d]) { for (uint32_t z = q > 4 ? q - 4 : 0; z <= q; z++) fprintf(stderr, "seq %u ll %u ml %u ofv %u\n", z, seqs[z].ll, seqs[z].ml, seqs[z].ofv); fprintf(stderr, "match mismatch seq %u at %zu d %u ofv %u len %u k %u\n", q, o, d, seqs[q].ofv, seqs[q].ml + 3, k); abort(); }
                o += seqs[q].ml + 3;
            }
        }
        { size_t tot = nlits; for (uint32_t q = 0; q < nseq; q++) tot += seqs[q].ml + TH_MINMATCH; if (tot != L) { fprintf(stderr, "parse mismatch %zu vs %u (nseq %u nlits %u)\n", tot, L, nseq, nlits); abort(); } }
#endif
        lits_state_get(lst); seqs_state_get(sst);
        size_t h = ob.n;
        size_t litbytes = 0;
        int eb; TM(1, eb = emit_block(&ob, lits, nlits, seqs, nseq, &litbytes)); if (eb) goto fail;
        if (nlits >= 512) { uint32_t v = (uint32_t)(litbytes * 128 / nlits); e.lb16 = v < 48 ? 48 : v > 128 ? 128 : v; }
#ifdef T_DEBUG
        fprintf(stderr, "blk %zu L %u nlits %u nseq %u out %zu\n", bs, L, nlits, nseq, ob.n - h);
#endif
        if (ob.n - h + 32 >= L) { /* coding saves next to nothing: store the block raw; tables and repeat offsets stay as they were */
            ob.n = h;
            lits_state_set(lst); seqs_state_set(sst);
            memcpy(e.rep, rep_save, sizeof rep_save);
            if (!raw_n) raw_at = bs;
            raw_n += L;
        } else if (raw_n) { /* a stored run precedes this block: insert its header before the block */
            size_t bn = ob.n - h;
            uint8_t hdrb[8]; size_t hl = 0;
            hdrb[hl++] = TH_BLOCK_RAW;
            { uint32_t v = (uint32_t)raw_n; while (v >= 128) { hdrb[hl++] = (uint8_t)(v | 128); v >>= 7; } hdrb[hl++] = (uint8_t)v; }
            if (buf_reserve(&ob, hl + raw_n)) goto fail;
            memmove(ob.p + h + hl + raw_n, ob.p + h, bn);
            memcpy(ob.p + h, hdrb, hl);
            memcpy(ob.p + h + hl, in + raw_at, raw_n);
            ob.n = h + hl + raw_n + bn;
            raw_n = 0;
        }
        bs = be;
    }
    if (flush_raw(&ob, in, raw_at, raw_n)) goto fail;
#ifdef T_PROF
    fprintf(stderr, "parse %.3f emit %.3f (lits %.3f seqs %.3f) nseq %zu nlits %zu iters %zu\n", tt[0], tt[1], tt[2], tt[3], cn_seq, cn_lit, cn_it);
#endif
    free(seqs); free(lits); free(lst); free(sst);
    *out = ob.p; *out_n = ob.n;
    return 0;
fail:
    free(seqs); free(lits); free(lst); free(sst); free(ob.p);
    return -1;
}
