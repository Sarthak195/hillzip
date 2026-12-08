/* dec.c: bounds-checked decoder. Per block: literals into a buffer, then sequences executed with wild copies into slack. */
#include <stdlib.h>
#include "th.h"

typedef struct {
    uint8_t *op, *oend;
    const uint8_t *obase, *lp, *lend;
    uint32_t rep[TH_NREP];
} dec_t;

/* Run one sequence with its distance already resolved; mlen is the match length. Returns -1 on any violation. */
static inline __attribute__((always_inline)) int exec_d(dec_t *s, uint32_t ll, uint32_t mlen32, uint32_t d) {
    uint8_t *op = s->op;
    const uint8_t *lp = s->lp;
    size_t mlen = mlen32;
    if (UNLIKELY(ll > (size_t)(s->lend - lp))) return -1;
    if (UNLIKELY(ll + mlen > (size_t)(s->oend - op))) return -1;
    if (UNLIKELY(d > (size_t)(op + ll - s->obase))) return -1;
    memcpy(op, lp, 16);
    if (UNLIKELY(ll > 16)) {
        uint8_t *t = op + 16, *te = op + ll;
        const uint8_t *q = lp + 16;
        do { memcpy(t, q, 16); t += 16; q += 16; } while (t < te);
    }
    s->lp = lp + ll;
    op += ll;
    uint8_t *t = op, *te = op + mlen;
    const uint8_t *q = op - d;
    if (LIKELY(d >= 16)) {
        memcpy(t, q, 16);
        if (UNLIKELY(mlen > 16)) { /* long match: 32 bytes per step when the source is at least 32 behind */
            t += 16; q += 16;
            if (d >= 32) do { memcpy(t, q, 16); memcpy(t + 16, q + 16, 16); t += 32; q += 32; } while (t < te);
            else do { memcpy(t, q, 16); t += 16; q += 16; } while (t < te);
        }
    } else {
        if (d < 8) { /* build 8 bytes serially, then continue with a multiple of d that is >= 8 */
            for (int i = 0; i < 8; i++) t[i] = q[i];
            uint32_t dd = d * ((8 + d - 1) / d);
            t += 8; q = t - dd;
        }
        while (t < te) { memcpy(t, q, 8); t += 8; q += 8; }
    }
    s->op = op + mlen;
    return 0;
}

/* Same result as rep_apply (th.h) but written as selects, so the unpredictable ofv class costs no mispredict. */
static inline __attribute__((always_inline)) uint32_t rep_sel(uint32_t rep[TH_NREP], uint32_t ofv) {
    uint32_t r0 = rep[0], r1 = rep[1], r2 = rep[2];
    uint32_t d = ofv == 0 ? r0 : ofv == 1 ? r1 : ofv == 2 ? r2 : ofv - 2;
    rep[0] = d;
    rep[1] = ofv == 0 ? r1 : r0;
    rep[2] = ofv <= 1 ? r2 : r1;
    return d;
}

/* Backward bit reader over [base, ...): the 64-bit window c is the 8 bytes at address wp, read from its top, and `consumed` bits of
 * it are used. Bits left = 8 * (wp + 8 - base) - consumed. Near the start the window is clamped and consumed absorbs the offset. */
typedef struct { uint64_t c; int64_t consumed; uintptr_t wp, base; } rb_t;
static inline void rb_refill(rb_t *r) {
    r->wp -= (uint64_t)(r->consumed >> 3); r->consumed &= 7;
    if (UNLIKELY(r->wp < r->base)) { r->consumed += 8 * (int64_t)(r->base - r->wp); r->wp = r->base; }
    memcpy(&r->c, (const void *)r->wp, 8);
}
/* Without the clamp: valid while the window cannot reach back past base (the caller checks the room). */
static inline void rb_refill_fast(rb_t *r) {
    r->wp -= (uint64_t)(r->consumed >> 3); r->consumed &= 7;
    memcpy(&r->c, (const void *)r->wp, 8);
}
static inline uint32_t rb_get(rb_t *r, unsigned n) { /* n <= 56 */
    uint64_t v = ((r->c << (r->consumed & 63)) >> 1) >> (63 - n);
    r->consumed += n;
    return (uint32_t)v;
}

static int seqs_run(dec_t *sp, dtab_t *tabs, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq) {
    /* The decoder state lives in a local copy: byte stores into the output cannot alias it, so it stays in registers. */
    dec_t st = *sp;
    dec_t *s = &st;
    const uint8_t *p = *pp;
    if (mode == 0) {
        for (uint32_t i = 0; i < nseq; i++) {
            uint32_t ll, ml, ofv;
            if (get_varint(&p, end, &ll) || get_varint(&p, end, &ml) || get_varint(&p, end, &ofv)) return -1;
            if (exec_d(s, ll, ml + TH_MINMATCH, rep_apply(s->rep, ofv))) return -1;
        }
        *sp = st;
        *pp = p;
        return 0;
    }
    int slog[NS];
    if (seqs_read_tables(&p, end, tabs, slog)) return -1;
    uint32_t ssize;
    if (get_varint(&p, end, &ssize) || ssize == 0 || ssize > (size_t)(end - p)) return -1;
    if (!p[ssize - 1]) return -1;
    rb_t r;
    r.base = (uintptr_t)p; r.wp = (uintptr_t)p + ssize - 8;
    r.consumed = 8 * (int64_t)ssize - (8 * ((int64_t)ssize - 1) + (31 - __builtin_clz(p[ssize - 1])));
    const fd_t *dl = tabs->dt[0], *dm = tabs->dt[1], *dof = tabs->dt[2];
    rb_refill(&r);
    uint64_t sl = rb_get(&r, (unsigned)slog[0]), sm = rb_get(&r, (unsigned)slog[1]), so = rb_get(&r, (unsigned)slog[2]);
    /* Sequences are decoded in chunks into a small array (stage 1), their distances are resolved with a prefetch of each
     * match source (stage 2), then they are executed (stage 3). This keeps the serial FSE chain free of the copy loops'
     * mispredicted branches and gives the prefetches a chunk's worth of lead time. */
    enum { CH = 128 };
    uintptr_t ppos = (uintptr_t)s->op; /* predicted output position, only used to aim prefetches */
    uint32_t rep[TH_NREP] = { s->rep[0], s->rep[1], s->rep[2] };
    struct { uint32_t ll, ml, d; } q[CH];
#define FVB(e) ((uint32_t)(e))
#define FXB(e) ((unsigned)(((e) >> 32) & 255))
#define FNB(e) ((unsigned)(((e) >> 40) & 255))
#define FNS(e) ((e) >> 48)
#define LD(t, i) ({ uint64_t e_; memcpy(&e_, &(t)[i], 8); e_; })
    /* The next state is the entry's base plus the next nb bits of the stream. It stays below the table size for every table the
     * builder produces (base + 2^nb - 1 <= 2^tlog - 1), stale entries included, so the index needs no mask. */
#define SEQX(LAST, J, RF) do { \
        RF(&r); \
        uint64_t el = LD(dl, sl), em = LD(dm, sm), eo = LD(dof, so); \
        if (!(LAST)) { \
            const uint64_t k0 = (uint64_t)r.consumed, c = r.c; \
            const unsigned nl = FNB(el), nm = FNB(em), no = FNB(eo); \
            sl = FNS(el) + (((c << (k0 & 63)) >> 1) >> (63 - nl)); \
            sm = FNS(em) + (((c << ((k0 + nl) & 63)) >> 1) >> (63 - nm)); \
            so = FNS(eo) + (((c << ((k0 + nl + nm) & 63)) >> 1) >> (63 - no)); \
            r.consumed = (int64_t)(k0 + nl + nm + no); \
        } \
        if (r.consumed + FXB(el) + FXB(em) + FXB(eo) > 64) RF(&r); \
        q[J].ll = FVB(el); if (UNLIKELY(FXB(el))) q[J].ll += rb_get(&r, FXB(el)); \
        q[J].ml = FVB(em); if (UNLIKELY(FXB(em))) q[J].ml += rb_get(&r, FXB(em)); \
        uint32_t ov_ = FVB(eo); if (FXB(eo)) ov_ += rb_get(&r, FXB(eo)); \
        uint32_t d_ = rep_sel(rep, ov_); \
        q[J].d = d_; \
        ppos += q[J].ll; \
        __builtin_prefetch((const void *)(ppos - d_)); \
        __builtin_prefetch((const void *)(ppos - d_ + 64)); \
        ppos += q[J].ml; \
    } while (0)
#define SEQ(LAST, J) SEQX(LAST, J, rb_refill)
#define SEQF(J) SEQX(0, J, rb_refill_fast)
    for (uint32_t done = 0; done < nseq;) {
        uint32_t n = nseq - done < CH ? nseq - done : CH, m = n;
        int last = done + n == nseq;
        if (last) m--;
        /* While a chunk cannot reach the start of the stream (a sequence moves the window back by at most 12 bytes) the refill
         * needs no clamp. */
        uint32_t j = 0, mf = (uint32_t)((r.wp - r.base) / 12);
        if (mf > m) mf = m;
        for (; j < mf; j++) SEQF(j);
        for (; j < m; j++) SEQ(0, j);
        if (last) SEQ(1, m);
        for (uint32_t j = 0; j < n; j++) if (exec_d(s, q[j].ll, q[j].ml, q[j].d)) return -1;
        done += n;
    }
#undef SEQ
#undef SEQF
#undef SEQX
#undef LD
#undef FVB
#undef FXB
#undef FNB
#undef FNS
    memcpy(s->rep, rep, sizeof rep); /* repeat offsets carry over to the next block */
    *sp = st;
    /* A corrupt stream may select a table this block marks unused: it then holds stale but valid entries, the sequences decode to
     * garbage that exec_d bounds-checks, and the bit count or the checksum rejects the stream. */
    if (8 * (int64_t)(r.wp - r.base + 8) != r.consumed) return -1;
    *pp = p + ssize;
    return 0;
}

int th_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n) {
    const uint8_t *ip = in, *iend = in + in_n;
    dec_t s = { out, out + out_n, out, NULL, NULL, { 1, 4, 8 } };
    int rc = -1;
    uint8_t *litbuf = (uint8_t *)malloc(TH_BLOCK + TH_SLACK);
    dtab_t *tabs = (dtab_t *)calloc(1, sizeof *tabs);
    htab_t *ht = (htab_t *)calloc(1, sizeof *ht);
    if (!litbuf || !tabs || !ht) goto done;
    while (s.op < s.oend) {
        if (ip >= iend) goto done;
        unsigned hb = *ip++;
        uint32_t nlits, nseq;
        if (hb == TH_BLOCK_RAW) {
            uint32_t rn;
            if (get_varint(&ip, iend, &rn) || rn == 0 || rn > (size_t)(s.oend - s.op) || rn > (size_t)(iend - ip)) goto done;
            memcpy(s.op, ip, rn);
            s.op += rn; ip += rn;
            continue;
        }
        if (hb & ~7u) goto done;
        if (get_varint(&ip, iend, &nlits) || nlits > TH_BLOCK) goto done;
        if (lits_decode(&ip, iend, hb & 3, nlits, litbuf, &s.lp, ht)) goto done;
        s.lend = s.lp + nlits;
        if (get_varint(&ip, iend, &nseq) || nseq > TH_BLOCK) goto done;
        if (nseq && seqs_run(&s, tabs, &ip, iend, (hb >> 2) & 1, nseq)) goto done;
        size_t rem = (size_t)(s.lend - s.lp);
        if (rem > (size_t)(s.oend - s.op)) goto done;
        memcpy(s.op, s.lp, rem);
        s.op += rem;
    }
    rc = ip == iend ? 0 : -1;
done:
    free(litbuf); free(tabs); free(ht);
    return rc;
}
