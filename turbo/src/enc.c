/* enc.c: encoder. Per block: a one-pass greedy parser (long and short hash tables, repeat offset checks, step-ahead on
 * incompressible stretches), then literals (one Huffman table) and sequences (FSE) are coded. */
#include <stdio.h>
#include <stdlib.h>
#include "th.h"

#ifndef T_LOG8
#define T_LOG8 18 /* long (8-byte) hash table, log2 entries */
#endif
#ifndef T_LOG4
#define T_LOG4 18 /* short hash table */
#endif
#ifndef T_MLS
#define T_MLS 5 /* bytes hashed for the short table */
#endif
#ifndef T_SS
#define T_SS 7 /* step grows by one every 2^T_SS literals since the last match */
#endif
#ifndef T_LB
#define T_LB 6 /* a short match must save mlen * T_LB bits over ... */
#endif
#ifndef T_SB
#define T_SB 12 /* ... T_SB + log2(offset) */
#endif
#define MAXDIST ((1u << TH_WINDOW_LOG) - 1)

static inline uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline uint32_t hash8(uint64_t v) { return (uint32_t)((v * 0xCF1BBCDCB7A56463ull) >> (64 - T_LOG8)); }
static inline uint32_t hash4(uint64_t v) { return (uint32_t)(((v << (64 - 8 * T_MLS)) * 0x9E3779B185EBCA87ull) >> (64 - T_LOG4)); }

/* number of equal bytes at a and b, a stopping at alimit */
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

typedef struct {
    const uint8_t *base;
    uint32_t *t8, *t4;
    uint32_t rep[TH_NREP];
} enc_t;

static inline void wild_copy(uint8_t *d, const uint8_t *s, size_t n) {
    uint8_t *e = d + n;
    do { memcpy(d, s, 16); d += 16; s += 16; } while (d < e);
}

/* Parses [bs, be) into sequences and literals (tail literals included in lits). */
static uint32_t parse(enc_t *e, size_t bs, size_t be, th_seq *seqs, uint8_t *lits, uint32_t *nlits_out) {
    const uint8_t *const base = e->base;
    const uint8_t *ip = base + bs, *anchor = ip, *const iend = base + be;
    const uint8_t *const ilimit = be - bs >= 16 ? iend - 8 : ip;
    uint32_t *const t8 = e->t8, *const t4 = e->t4;
    uint32_t rep0 = e->rep[0], rep1 = e->rep[1], rep2 = e->rep[2];
    uint32_t nseq = 0;
    uint8_t *lp = lits;
    while (ip < ilimit) {
        const uint32_t pos = (uint32_t)(ip - base);
        const uint64_t v8 = rd64(ip);
        const uint32_t i8 = hash8(v8), i4 = hash4(v8);
        const uint32_t c8 = t8[i8], c4 = t4[i4];
        t8[i8] = pos; t4[i4] = pos;
        const uint8_t *mp;
        uint32_t mlen, ofv;
        if (pos + 1 >= rep0 && rd32(ip + 1) == rd32(ip + 1 - rep0)) { /* repeat offset at the next byte */
            ip++;
            mlen = 4 + count(ip + 4, ip + 4 - rep0, iend);
            ofv = 0;
            goto emit;
        }
        if (pos - c8 - 1u < MAXDIST && rd64(base + c8) == v8) {
            mp = base + c8;
            mlen = 8 + count(ip + 8, mp + 8, iend);
        } else if (pos - c4 - 1u < MAXDIST && rd32(base + c4) == (uint32_t)v8) {
            const uint64_t v1 = rd64(ip + 1);
            const uint32_t j8 = hash8(v1), c8b = t8[j8];
            t8[j8] = pos + 1;
            if (pos - c8b < MAXDIST && rd64(base + c8b) == v1) {
                ip++; mp = base + c8b;
                mlen = 8 + count(ip + 8, mp + 8, iend);
            } else {
                mp = base + c4;
                mlen = 4 + count(ip + 4, mp + 4, iend);
            }
        } else {
            ip += 1 + ((size_t)(ip - anchor) >> T_SS);
            continue;
        }
        while (ip > anchor && mp > base && ip[-1] == mp[-1]) { ip--; mp--; mlen++; }
        {
            const uint32_t dist = (uint32_t)(ip - mp);
            if (mlen < 8 && (mlen * T_LB) < T_SB + (31u - (uint32_t)__builtin_clz(dist))) { ip += 1 + ((size_t)(ip - anchor) >> T_SS); continue; }
#ifdef T_DEBUG
            if (dist == 0) { fprintf(stderr, "DIST0 pos %u c8 %u c4 %u ip-base %zu mlen %u anchor %zu\n", pos, c8, c4, (size_t)(ip - base), mlen, (size_t)(anchor - base)); abort(); }
            if (memcmp(ip, mp, 4)) { fprintf(stderr, "MP BAD pos %zu dist %u mlen %u c8 %u c4 %u pos0 %u\n", (size_t)(ip - base), dist, mlen, c8, c4, pos); abort(); }
#endif
            ofv = dist == rep0 ? 0 : dist == rep1 ? 1 : dist == rep2 ? 2 : dist + 2;
        }
    emit:;
#ifdef T_DEBUG
        { uint32_t dd = ofv == 0 ? rep0 : ofv == 1 ? rep1 : ofv == 2 ? rep2 : ofv - 2; if (memcmp(ip, ip - dd, 4)) { fprintf(stderr, "PARSE BAD ofv %u dd %u rep %u %u %u pos %zu ll %zu mlen %u\n", ofv, dd, rep0, rep1, rep2, (size_t)(ip - base), (size_t)(ip - anchor), mlen); abort(); } }
#endif
        {
            const uint32_t ll = (uint32_t)(ip - anchor);
            if (ll) { wild_copy(lp, anchor, ll); lp += ll; }
            seqs[nseq].ll = ll; seqs[nseq].ml = mlen - TH_MINMATCH; seqs[nseq].ofv = ofv; nseq++;
            if (ofv == 1) { uint32_t t = rep0; rep0 = rep1; rep1 = t; }
            else if (ofv == 2) { uint32_t t = rep2; rep2 = rep1; rep1 = rep0; rep0 = t; }
            else if (ofv > 2) { rep2 = rep1; rep1 = rep0; rep0 = ofv - 2; }
            const uint8_t *ms = ip;
            ip += mlen; anchor = ip;
            if (ip < ilimit) {
                const uint32_t p2 = (uint32_t)(ms - base) + 2;
                uint64_t w = rd64(base + p2);
                t8[hash8(w)] = p2; t4[hash4(w)] = p2;
                w = rd64(ip - 2);
                t8[hash8(w)] = (uint32_t)(ip - 2 - base); t4[hash4(w)] = (uint32_t)(ip - 2 - base);
            }
            /* immediate matches at the second repeat offset */
            while (ip < ilimit && (uint32_t)(ip - base) >= rep1 && rd32(ip) == rd32(ip - rep1)) {
                const uint32_t ml2 = 4 + count(ip + 4, ip + 4 - rep1, iend);
                seqs[nseq].ll = 0; seqs[nseq].ml = ml2 - TH_MINMATCH; seqs[nseq].ofv = 1; nseq++;
                { uint32_t t = rep0; rep0 = rep1; rep1 = t; }
                const uint32_t pp = (uint32_t)(ip - base);
                const uint64_t w = rd64(ip);
                t8[hash8(w)] = pp; t4[hash4(w)] = pp;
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

static int emit_block(buf_t *ob, const uint8_t *lits, uint32_t nlits, const th_seq *seqs, uint32_t nseq) {
    size_t h = ob->n;
    unsigned lm, sm = 0;
    if (buf_byte(ob, 0) || buf_varint(ob, nlits) || lits_encode(ob, lits, nlits, &lm)) return -1;
    if (buf_varint(ob, nseq)) return -1;
    if (nseq && seqs_encode(ob, seqs, nseq, &sm)) return -1;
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
    e.base = in; e.rep[0] = 1; e.rep[1] = 4; e.rep[2] = 8;
    e.t8 = (uint32_t *)calloc((size_t)1 << T_LOG8, 4);
    e.t4 = (uint32_t *)calloc((size_t)1 << T_LOG4, 4);
    th_seq *seqs = (th_seq *)malloc(sizeof(th_seq) * (TH_BLOCK / 3 + 16));
    uint8_t *lits = (uint8_t *)malloc(TH_BLOCK + 64);
    uint8_t *lst = (uint8_t *)malloc(lits_state_size()), *sst = (uint8_t *)malloc(seqs_state_size());
    if (!e.t8 || !e.t4 || !seqs || !lits || !lst || !sst) goto fail;
    if (buf_reserve(&ob, n + (n >> 4) + (4u << 20))) goto fail;
    seqs_reset(); lits_reset();
    size_t raw_at = 0, raw_n = 0;
    for (size_t bs = 0; bs < n;) {
        size_t be = n - bs > TH_BLOCK ? bs + TH_BLOCK : n;
        uint32_t L = (uint32_t)(be - bs), nlits, rep_save[TH_NREP];
        memcpy(rep_save, e.rep, sizeof rep_save);
        uint32_t nseq = parse(&e, bs, be, seqs, lits, &nlits);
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
        if (emit_block(&ob, lits, nlits, seqs, nseq)) goto fail;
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
    free(e.t8); free(e.t4); free(seqs); free(lits); free(lst); free(sst);
    *out = ob.p; *out_n = ob.n;
    return 0;
fail:
    free(e.t8); free(e.t4); free(seqs); free(lits); free(lst); free(sst); free(ob.p);
    return -1;
}
