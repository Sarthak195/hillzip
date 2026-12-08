/* enc1.c: level 1 encoder (`hz c -1`, aimed at zstd -1; same format and decoder as the default level in enc.c). Per block: a one-pass
 * greedy parser (one small tagged hash table searched two positions per round, repeat offset checks, step-ahead on stretches without
 * matches), then literals (one Huffman table, lits_encode1) and sequences (FSE, seqs_encode1) are coded, and the output is handed to
 * put() in pieces. Its knobs are F_* so they never clash with enc.c's T_*. */
#undef _FORTIFY_SOURCE /* plain memcpy (the level 1 build had no fortified libc calls) */
#include <stdio.h>
#include <stdlib.h>
#ifdef __linux__
#include <sys/mman.h>
#endif
#include "th.h"
#ifdef T_PROF
#include <time.h>
static double tt[6]; static size_t cn_seq, cn_lit, cn_it, cn_lb, cn_sb, cn_raw;
static inline double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
#define TM(k, x) do { double t0_ = now(); x; tt[k] += now() - t0_; } while (0)
#define PCNT(x) (x)++
#else
#define TM(k, x) x
#define PCNT(x) ((void)0)
#endif

#ifndef F_HLOG
#define F_HLOG 17 /* hash table, log2 entries of 4 bytes */
#endif
#ifndef F_MLS
#define F_MLS 8 /* bytes hashed (4..8) at middle literal costs */
#endif
#ifndef F_M8B
#define F_M8B 4096 /* bonus (1/16 bit) for a candidate of 8 or more bytes */
#endif
#ifndef F_LBMIN
#define F_LBMIN 32 /* floor of the literal cost estimate (1/16 bit per byte) */
#endif
#ifndef F_LH
#define F_LH 104 /* literal cost (1/16 bit per byte) from which F_MLH bytes are hashed: poorly compressible data (code, databases) gains from the shorter key */
#endif
#ifndef F_MLH
#define F_MLH 7
#endif
#ifndef F_ML0
#define F_ML0 4 /* bytes hashed when literals are cheap (below F_L8) */
#endif
#ifndef F_L8
#define F_L8 52 /* literal cost (1/16 bit per byte) below which only F_ML0 bytes are hashed (DNA-like data) */
#endif
#ifndef F_KS
#define F_KS 2 /* the position indexed after a match start */
#endif
#ifndef F_KS2
#define F_KS2 4 /* and a second one this far on */
#endif
#ifndef F_SS
#define F_SS 8 /* step grows by one every 2^F_SS literals since the last match */
#endif
#ifndef F_SB
#define F_SB 16 /* a match shorter than 8 must save more than F_SB + log2(distance) bits over coding its bytes as literals */
#endif
#ifndef F_SBR
#define F_SBR 8 /* the same at a repeat offset's distance: F_SBR bits */
#endif
#ifndef F_PB
#define F_PB 22 /* table entries: position modulo 2^F_PB (the window searched), and a tag in the other 32 - F_PB bits */
#endif
#define PMASK ((1u << F_PB) - 1)
#ifndef F_BLK
#define F_BLK TH_BLOCK /* input bytes per block (at most TH_BLOCK) */
#endif

static inline uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
/* entry: position (F_PB bits) | tag (the bits of the hash product just below the index bits, so no second multiply), so most false
 * candidates cost no data access */
static inline uint64_t hprod(uint64_t v, unsigned sh) { return (v << sh) * 0xCF1BBCDCB7A56463ull; }
#define HIDX(pr) ((uint32_t)((pr) >> (64 - F_HLOG)))
#define HTAG(pr) ((uint32_t)((pr) >> (64 - F_HLOG - (32 - F_PB))) & ((1u << (32 - F_PB)) - 1u))
#define TPUT(pos, v) do { const uint64_t pr_ = hprod(v, hsh); T[HIDX(pr_)] = ((uint32_t)(pos) & PMASK) | HTAG(pr_) << F_PB; } while (0)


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

/* Zeroed memory for the hash table, the per-block scratch and the output buffer: on Linux one 2 MiB aligned mapping advised for transparent
 * huge pages (a single first-touch fault, and the random table probes cost fewer TLB misses). Never freed: the process ends after one stream. */
static void *tbl_alloc(size_t n) {
#if defined(__linux__) && defined(MADV_HUGEPAGE) && !defined(T_NOTHP)
    const size_t A = (size_t)2 << 20;
    size_t len = (n + A - 1) & ~(A - 1);
    uint8_t *m = (uint8_t *)mmap(NULL, len + A, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m != (uint8_t *)MAP_FAILED) {
        uint8_t *a = (uint8_t *)(((uintptr_t)m + A - 1) & ~(uintptr_t)(A - 1));
        madvise(a, len, MADV_HUGEPAGE);
        return a;
    }
#endif
    return calloc(1, n);
}

typedef struct {
    const uint8_t *base;
    uint32_t *t8; /* the hash table */
    uint32_t rep[TH_NREP];
    uint32_t lb16; /* literal cost in 1/16 bit per byte, from the previous block */
} enc_t;

/* Copies n bytes in 16-byte pieces (up to 15 bytes beyond n are written). The first 32 bytes are straight-line code: as a plain loop
 * the compiler turns the copy into a memcpy call, which costs more than the copy for the short runs between matches. */
static inline void wild_copy(uint8_t *d, const uint8_t *s, size_t n) {
    memcpy(d, s, 16);
    if (UNLIKELY(n > 16)) {
        memcpy(d + 16, s + 16, 16);
        if (n > 32) memcpy(d + 32, s + 32, n - 32);
    }
}


/* A sequence and its value codes; fq counts the codes. */
#define PUTSEQ(LL, ML, OFV) do { \
        th_seq1 *const q_ = &seqs[nseq++]; \
        const uint32_t l_ = (LL), m_ = (ML), o_ = (OFV), lc_ = vcode(l_), mc_ = vcode(m_), oc_ = of_code(o_); \
        q_->ll = l_; q_->ml = m_; q_->ofv = o_; q_->cl = (uint8_t)lc_; q_->cm = (uint8_t)mc_; q_->co = (uint8_t)oc_; \
        fq[0][lc_]++; fq[1][mc_]++; fq[2][oc_]++; \
    } while (0)

/* Parses [bs, be) into sequences and literals (tail literals included in lits). One hash table of F_MLS-byte keys (2^F_HLOG
 * entries), each entry tagged with 10 bits of the first 4 bytes, so most false candidates cost no data access. Greedy: the first
 * candidate worth coding is taken; the step grows on stretches without matches. */
static uint32_t parse(enc_t *e, size_t bs, size_t be, th_seq1 *seqs, uint32_t fq[NS][FSE_MAXALPHA], uint8_t *lits, uint32_t *nlits_out) {
    const uint8_t *const base = e->base;
    const uint8_t *ip = base + bs, *anchor = ip, *const iend = base + be;
    const uint8_t *const ilimit = be - bs >= 16 ? iend - 8 : ip;
    uint32_t *const T = e->t8;
    uint32_t rep0 = e->rep[0], rep1 = e->rep[1], rep2 = e->rep[2];
    uint32_t nseq = 0;
    const uint32_t lb16 = e->lb16;
    /* cheap literals: a match shorter than 8 bytes never pays, so the table keys on 8 bytes */
    const unsigned hsh = lb16 < F_L8 ? 64 - 8 * F_ML0 : lb16 >= F_LH ? 64 - 8 * F_MLH : 64 - 8 * F_MLS;
    uint8_t *lp = lits;
    while (ip < ilimit) {
        const uint8_t *mp;
        uint32_t mlen, ofv;
        size_t step = 2; /* grows by one every 2^F_SS bytes without a match; kept apart so ip's update is a single add */
        const uint8_t *nextinc = ip + ((size_t)1 << F_SS);
        for (;;) { /* two positions per round: ip and ip + 1 */
            PCNT(cn_it);
            const uint32_t pos = (uint32_t)(ip - base);
            const uint64_t v0 = rd64(ip), v1 = rd64(ip + 1);
            const uint64_t p0 = hprod(v0, hsh), p1 = hprod(v1, hsh);
            const uint32_t h0 = HIDX(p0), h1 = HIDX(p1), g0 = HTAG(p0), g1 = HTAG(p1);
            const uint32_t e0 = T[h0];
            T[h0] = (pos & PMASK) | g0 << F_PB;
            const uint32_t e1 = T[h1];
            T[h1] = ((pos + 1) & PMASK) | g1 << F_PB;
            /* repeat offset at ip + 1 and ip + 2 (rep0 <= pos + 1 always: it is 1 at the start, then a distance already coded) */
            const uint64_t vr = rd64(ip + 1 - rep0);
            if ((uint32_t)v1 == (uint32_t)vr) {
                ip++;
                mlen = 4 + count(ip + 4, ip + 4 - rep0, iend);
                ofv = 0;
                goto emit;
            }
            if (pos + 1 >= rep1 && (uint32_t)v1 == rd32(ip + 1 - rep1)) { /* the second repeat offset at ip + 1 */
                ip++;
                mlen = 4 + count(ip + 4, ip + 4 - rep1, iend);
                ofv = 1;
                goto emit;
            }
            /* the bits a short match must save: few at a repeat offset's distance (it is coded as that repeat), else F_SB + log2(distance) */
#define MTHR(d) (((d) == rep0) | ((d) == rep1) | ((d) == rep2) ? F_SBR * 16 : F_SB * 16 + 16 * (31u - (uint32_t)__builtin_clz(d)))
            /* a candidate is taken when its first 8 bytes already make a match worth coding: a match shorter than 8 must save more than
             * F_SB + log2(distance) bits over its bytes as literals (lb16: literal cost of the previous block), so most short false hits
             * are dropped here without leaving the loop */
            if ((e0 >> F_PB) == g0) {
                const uint32_t d = (pos - e0) & PMASK;
                if (d - 1u < pos) {
                    const uint64_t x = v0 ^ rd64(ip - d);
                    const uint32_t m8 = x ? (uint32_t)__builtin_ctzll(x) >> 3 : 8;
                    if (m8 >= 4 && m8 * lb16 + (m8 >> 3) * F_M8B >= MTHR(d)) {
                        mp = ip - d; mlen = m8; break;
                    }
                }
            }
            if ((uint32_t)(v1 >> 8) == (uint32_t)(vr >> 8)) { /* repeat offset two bytes on, checked before the candidate of ip + 1 */
                ip += 2;
                mlen = 4 + count(ip + 4, ip + 4 - rep0, iend);
                ofv = 0;
                goto emit;
            }
            if ((e1 >> F_PB) == g1) {
                const uint32_t d = (pos + 1 - e1) & PMASK;
                if (d - 1u < pos + 1) {
                    const uint64_t x = v1 ^ rd64(ip + 1 - d);
                    const uint32_t m8 = x ? (uint32_t)__builtin_ctzll(x) >> 3 : 8;
                    if (m8 >= 4 && m8 * lb16 + (m8 >> 3) * F_M8B >= MTHR(d)) { ip++; mp = ip - d; mlen = m8; break; }
                }
            }
            ip += step;
            if (UNLIKELY(ip >= nextinc)) { step++; nextinc += (size_t)1 << F_SS; }
            if (ip >= ilimit) goto done;
        }
        if (mlen == 8) mlen += count(ip + 8, mp + 8, iend);
        if (anchor < ip) { /* extend backwards over the literals before the match */
            size_t maxb = (size_t)(ip - anchor), mb = (size_t)(mp - base);
            maxb = maxb < mb ? maxb : mb;
            if (mb >= 8) {
                const uint64_t x = rd64(ip - 8) ^ rd64(mp - 8);
                size_t k = x ? (size_t)(__builtin_clzll(x) >> 3) : 8;
                k = k < maxb ? k : maxb;
                ip -= k; mp -= k; mlen += (uint32_t)k; maxb -= k;
                if (k == 8) while (maxb && ip[-1] == mp[-1]) { ip--; mp--; mlen++; maxb--; }
            } else while (maxb && ip[-1] == mp[-1]) { ip--; mp--; mlen++; maxb--; }
        }
        {
            const uint32_t dist = (uint32_t)(ip - mp);
            uint32_t o = dist + 2; /* selects, not branches */
            o = dist == rep2 ? 2 : o; o = dist == rep1 ? 1 : o; o = dist == rep0 ? 0 : o;
            ofv = o;
        }
    emit:
        {
            const uint32_t ll = (uint32_t)(ip - anchor);
            wild_copy(lp, anchor, ll); lp += ll; /* also when ll is 0: the buffer has room, and no branch to mispredict */
            PUTSEQ(ll, mlen - TH_MINMATCH, ofv);
            { /* repeat offsets (the decoder's rep_sel) */
                const uint32_t r0 = rep0, r1 = rep1, r2 = rep2;
                rep0 = ofv == 0 ? r0 : ofv == 1 ? r1 : ofv == 2 ? r2 : ofv - 2;
                rep1 = ofv == 0 ? r1 : r0;
                rep2 = ofv <= 1 ? r2 : r1;
            }
            const uint8_t *ms = ip;
            ip += mlen; anchor = ip;
            if (ip < ilimit) { /* index a position near the start and one near the end of the match */
                if (mlen > F_KS) { const uint32_t pp = (uint32_t)(ms - base) + F_KS; TPUT(pp, rd64(base + pp)); }
                { const uint8_t *q = ip - 2; const uint32_t pp = (uint32_t)(q - base); TPUT(pp, rd64(q)); }
                if (mlen > F_KS2) { const uint32_t pp = (uint32_t)(ms - base) + F_KS2; TPUT(pp, rd64(base + pp)); }
            }
            /* immediate matches at the second repeat offset */
            while (ip < ilimit && (uint32_t)(ip - base) >= rep1 && rd32(ip) == rd32(ip - rep1)) {
                const uint32_t ml2 = 4 + count(ip + 4, ip + 4 - rep1, iend);
                PUTSEQ(0, ml2 - TH_MINMATCH, 1);
                { uint32_t t = rep0; rep0 = rep1; rep1 = t; }
                const uint32_t pp = (uint32_t)(ip - base);
                TPUT(pp, rd64(ip));
                ip += ml2; anchor = ip;
            }
        }
    }
done:
    {
        const uint32_t ll = (uint32_t)(iend - anchor);
        if (ll) memcpy(lp, anchor, ll);
        lp += ll;
    }
    e->rep[0] = rep0; e->rep[1] = rep1; e->rep[2] = rep2;
    *nlits_out = (uint32_t)(lp - lits);
    return nseq;
}

static int emit_block(buf_t *ob, const uint8_t *lits, uint32_t nlits, const th_seq1 *seqs, uint32_t nseq, const uint32_t fq[NS][FSE_MAXALPHA], size_t *litbytes) {
    size_t h = ob->n;
    unsigned lm, sm = 0;
    int le; if (buf_byte(ob, 0) || buf_varint(ob, nlits)) return -1;
    size_t l0 = ob->n;
    TM(2, le = lits_encode1(ob, lits, nlits, &lm)); if (le) return -1;
    *litbytes = ob->n - l0;
    if (buf_varint(ob, nseq)) return -1;
    int se = 0; if (nseq) TM(3, se = seqs_encode1(ob, seqs, nseq, fq, &sm)); if (se) return -1;
    ob->p[h] = (uint8_t)(lm | sm << 2);
    return 0;
}

/* A stored run: header, then the bytes straight from the input. */
static int put_raw(int (*put)(const void *, size_t), const uint8_t *p, size_t len) {
    uint8_t hdrb[8]; size_t hl = 0;
    hdrb[hl++] = TH_BLOCK_RAW;
    { uint32_t v = (uint32_t)len; while (v >= 128) { hdrb[hl++] = (uint8_t)(v | 128); v >>= 7; } hdrb[hl++] = (uint8_t)v; }
    return put(hdrb, hl) || put(p, len);
}

#ifndef OB_FLUSH
#define OB_FLUSH ((size_t)1 << 18) /* the output buffer is handed to put() once it holds this much: it stays small and cache-hot */
#endif

int th_compress1(const uint8_t *in, size_t n, int (*put)(const void *, size_t)) {
    buf_t ob = { 0, 0, 0, 0 };
    if (n == 0) return 0;
    if (n > 0xFFFFFFF0u) return -1;
    enc_t e;
    e.base = in; e.rep[0] = 1; e.rep[1] = 4; e.rep[2] = 8; e.lb16 = 96;
    /* one zeroed region: the hash table, the per-block scratch (sequences, literals, saved coder states), then the output buffer */
#define AL64(x) (((size_t)(x) + 63) & ~(size_t)63)
    const size_t tbytes = (size_t)4 << F_HLOG, ocap = OB_FLUSH + (TH_BLOCK << 1) + (1u << 16);
    const size_t seqb = AL64(sizeof(th_seq1) * (TH_BLOCK / 3 + 16)), litb = AL64(TH_BLOCK + 64), lstb = AL64(lits1_state_size()), sstb = AL64(seqs_state_size());
    uint8_t *region = (uint8_t *)tbl_alloc(tbytes + seqb + litb + lstb + sstb + ocap);
    if (!region) return -1;
    uint32_t *t8 = (uint32_t *)region;
    e.t8 = t8;
    th_seq1 *seqs = (th_seq1 *)(region + tbytes);
    uint8_t *lits = (uint8_t *)seqs + seqb, *lst = lits + litb, *sst = lst + lstb;
    ob.p = sst + sstb; ob.cap = ocap; ob.fixed = 1;
    seqs_reset(); lits1_reset();
    size_t raw_at = 0, raw_n = 0;
    for (size_t bs = 0; bs < n;) {
        if (ob.n >= OB_FLUSH) { if (put(ob.p, ob.n)) goto fail; ob.n = 0; } /* a pending stored run comes after these bytes */
        size_t be = n - bs > F_BLK ? bs + F_BLK : n;
        uint32_t L = (uint32_t)(be - bs), nlits, rep_save[TH_NREP];
        memcpy(rep_save, e.rep, sizeof rep_save);
        uint32_t fq[NS][FSE_MAXALPHA];
        memset(fq, 0, sizeof fq);
        uint32_t nseq; TM(0, nseq = parse(&e, bs, be, seqs, fq, lits, &nlits));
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
        lits1_state_get(lst); seqs_state_get(sst);
        size_t h = ob.n;
        size_t litbytes = 0;
        int eb; TM(1, eb = emit_block(&ob, lits, nlits, seqs, nseq, (const uint32_t (*)[FSE_MAXALPHA])fq, &litbytes)); if (eb) goto fail;
        if (nlits >= 512) { uint32_t v = (uint32_t)(litbytes * 128 / nlits); e.lb16 = v < F_LBMIN ? F_LBMIN : v > 128 ? 128 : v; }
#ifdef T_LB
        fprintf(stderr, "%u ", e.lb16);
#endif
#ifdef T_DEBUG
        fprintf(stderr, "blk %zu L %u nlits %u nseq %u out %zu\n", bs, L, nlits, nseq, ob.n - h);
#endif
#ifdef T_PROF
        if (ob.n - h + 32 < L) { cn_lb += litbytes; cn_sb += ob.n - h - litbytes; } else cn_raw += L;
#endif
        if (ob.n - h + 32 >= L) { /* coding saves next to nothing: store the block raw; tables and repeat offsets stay as they were */
            ob.n = h;
            lits1_state_set(lst); seqs_state_set(sst);
            memcpy(e.rep, rep_save, sizeof rep_save);
            if (!raw_n) raw_at = bs;
            raw_n += L;
        } else if (raw_n) { /* a stored run precedes this block: write what comes before it, the run (straight from the input), then the block */
            if (put(ob.p, h) || put_raw(put, in + raw_at, raw_n) || put(ob.p + h, ob.n - h)) goto fail;
            ob.n = 0;
            raw_n = 0;
        }
        bs = be;
    }
    if (put(ob.p, ob.n)) goto fail;
    if (raw_n && put_raw(put, in + raw_at, raw_n)) goto fail;
#ifdef T_PROF
    fprintf(stderr, "litbytes %zu seqbytes %zu raw %zu\n", cn_lb, cn_sb, cn_raw);
    fprintf(stderr, "parse %.3f emit %.3f (lits %.3f seqs %.3f) nseq %zu nlits %zu iters %zu\n", tt[0], tt[1], tt[2], tt[3], cn_seq, cn_lit, cn_it);
#endif
    return 0; /* the buffers are left to the process exit (one stream per process): unmapping them costs more than it frees */
fail:
    return -1;
}
