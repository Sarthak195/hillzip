/* dec.c: bounds-checked decoder. Per block: literals into a buffer, then sequences executed with wild copies into slack. */
#include <stdlib.h>
#include "hf.h"
#include "fse.h"

typedef struct {
    uint8_t *op, *oend;
    const uint8_t *obase, *lp, *lend;
    uint32_t rep[HF_NREP];
    lctx_t *lc;        /* context-coded literals (cx mode) */
    uint32_t lleft;    /* literals left in the block (cx mode) */
} dec_t;

/* Run one sequence with its distance already resolved (rep_apply); ml is length - HF_MINMATCH. Returns -1 on any violation. */
static inline __attribute__((always_inline)) int exec_d(dec_t *s, br_t *lb, uint32_t ll, uint32_t ml, uint32_t d, const int cx) {
    uint8_t *op = s->op;
    const uint8_t *lp = s->lp;
    size_t mlen = (size_t)ml + HF_MINMATCH;
    if (UNLIKELY(ll > (cx ? (size_t)s->lleft : (size_t)(s->lend - lp)))) return -1;
    if (UNLIKELY(ll + mlen > (size_t)(s->oend - op))) return -1;
    if (UNLIKELY(d > (size_t)(op + ll - s->obase))) return -1;
    if (cx) {
        if (ll) lc_run(s->lc, lb, op, s->obase, ll);
        s->lleft -= ll;
    } else {
        memcpy(op, lp, 16);
        if (UNLIKELY(ll > 16)) {
            uint8_t *t = op + 16, *te = op + ll;
            const uint8_t *q = lp + 16;
            do { memcpy(t, q, 16); t += 16; q += 16; } while (t < te);
        }
        s->lp = lp + ll;
    }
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

/* Same result as rep_apply (hf.h) but written as selects, so the unpredictable ofv class costs no mispredict. */
static inline __attribute__((always_inline)) uint32_t rep_sel(uint32_t rep[HF_NREP], uint32_t ofv) {
    uint32_t r0 = rep[0], r1 = rep[1], r2 = rep[2];
    uint32_t d = ofv == 0 ? r0 : ofv == 1 ? r1 : ofv == 2 ? r2 : ofv - 2;
    rep[0] = d;
    rep[1] = ofv == 0 ? r1 : r0;
    rep[2] = ofv <= 1 ? r2 : r1;
    return d;
}

/* An 8-byte table entry as one load (see fd_t: vbase, xbits, nb, nstate, little-endian). */
static inline __attribute__((always_inline)) uint64_t ld64(const char *p) { uint64_t v; memcpy(&v, p, 8); return v; }
/* x if c != 0 else y: a conditional select, so the choice is a data dependency and never a (mispredicted) branch. */
static inline __attribute__((always_inline)) uint64_t sel64(uint32_t c, uint64_t x, uint64_t y) {
#if defined(__aarch64__)
    uint64_t r;
    __asm__("cmp %w[c], #0; csel %[r], %[x], %[y], ne" : [r] "=r"(r) : [c] "r"(c), [x] "r"(x), [y] "r"(y) : "cc");
    return r;
#else
    return c ? x : y;
#endif
}

static inline __attribute__((always_inline)) int exec_seq(dec_t *s, br_t *lb, uint32_t ll, uint32_t ml, uint32_t ofv, const int cx) {
    return exec_d(s, lb, ll, ml, rep_apply(s->rep, ofv), cx);
}

typedef struct { int valid[NTAB], tlog[NTAB]; fd_t dt[NTAB][1 << FSE_MAXLOG]; } dtab_t;

/* Backward bit reader over [base, base + ptr): the 64-bit window ends at byte ptr and `consumed` bits are used from its top.
 * Bits left = 8 * ptr - consumed. Near the start the window is clamped and consumed absorbs the offset. */
typedef struct { uint64_t c; int64_t ptr, consumed; const uint8_t *base; } rb_t;
static inline void rb_refill(rb_t *r) {
    r->ptr -= r->consumed >> 3; r->consumed &= 7;
    if (UNLIKELY(r->ptr < 8)) { r->consumed += 8 * (8 - r->ptr); r->ptr = 8; }
    memcpy(&r->c, r->base + r->ptr - 8, 8);
}
static inline uint32_t rb_get(rb_t *r, unsigned n) { /* n <= 56 */
    uint64_t v = ((r->c << (r->consumed & 63)) >> 1) >> (63 - n);
    r->consumed += n;
    return (uint32_t)v;
}

/* Forward header reader (LSB first), bounds-checked through br_t. */
static inline uint32_t hb_get(br_t *b, unsigned n) {
    br_refill(b);
    uint32_t v = (uint32_t)(b->bits & ((1u << n) - 1));
    b->bits >>= n; b->nb -= (int)n;
    return v;
}
/* The same without the refill: the caller has refilled and stays within the 56 bits that gives. */
static inline uint32_t hb_get_nr(br_t *b, unsigned n) {
    uint32_t v = (uint32_t)(b->bits & ((1u << n) - 1));
    b->bits >>= n; b->nb -= (int)n;
    return v;
}
static inline uint32_t get_tb_nr(br_t *b, uint32_t range) { /* truncated binary in [0, range), range <= 2^16 */
    if (range <= 1) return 0;
    int k = 31 - __builtin_clz(range);
    uint32_t u = (2u << k) - range, v = hb_get_nr(b, (unsigned)k);
    if (v >= u) v = ((v << 1) | hb_get_nr(b, 1)) - u;
    return v;
}
static inline uint32_t get_tb(br_t *b, uint32_t range) { /* truncated binary in [0, range) */
    if (range <= 1) return 0;
    int k = 31 - __builtin_clz(range);
    uint32_t u = (2u << k) - range, v = hb_get(b, (unsigned)k);
    if (v >= u) v = ((v << 1) | hb_get(b, 1)) - u;
    return v;
}
static int read_norm(br_t *b, uint16_t *norm, int alpha, int tlog) {
    uint32_t rem = 1u << tlog;
    memset(norm, 0, FSE_MAXALPHA * sizeof *norm);
    for (int s = 0; s < alpha && rem; s++) {
        br_refill(b); /* one refill covers the two fields below (at most 2 x 10 bits) */
        uint32_t maxe = 32u - (uint32_t)__builtin_clz(rem), e = get_tb_nr(b, maxe + 1), v = 0;
        if (e > maxe) return -1;
        if (e == 1) v = 1;
        else if (e >= 2) {
            uint32_t lo = 1u << (e - 1), hi = (1u << e) - 1;
            if (hi > rem) hi = rem;
            if (lo > hi) return -1;
            v = lo + get_tb_nr(b, hi - lo + 1);
            if (v > hi) return -1;
        }
        norm[s] = (uint16_t)v; rem -= v;
        if (v == 0) {
            uint32_t r = 0, c;
            do { c = hb_get(b, 2); r += c; } while (c == 3 && r < 64);
            if ((int)(s + 1 + r) > alpha) return -1;
            s += (int)r;
        }
    }
    return rem ? -1 : 0;
}

static inline __attribute__((always_inline)) int seqs_run(dec_t *sp, dtab_t *tabs, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq, const int cx) {
    /* The decoder state lives in a local copy: byte stores into the output cannot alias it, so it stays in registers. */
    dec_t st = *sp;
    dec_t *s = &st;
    const uint8_t *p = *pp;
    br_t lb = s->lc->b; /* the literal bit reader lives in registers while sequences run */
    if (mode == SM_RAW) {
        for (uint32_t i = 0; i < nseq; i++) {
            uint32_t ll, ml, ofv;
            if (get_varint(&p, end, &ll) || get_varint(&p, end, &ml) || get_varint(&p, end, &ofv)) return -1;
            if (exec_seq(s, &lb, ll, ml, ofv, cx)) return -1;
        }
        s->lc->b = lb;
        *sp = st;
        *pp = p;
        return 0;
    }
    static const int alpha[NS] = { HF_LL_ALPHA, HF_ML_ALPHA, OF_ALPHA, LO_ALPHA };
    br_t hb;
    br_init(&hb, p, (size_t)(end - p));
    unsigned kind[NTAB];
    int slog[NS];
    for (int t = 0; t < NTAB; t++) kind[t] = hb_get(&hb, 2);
    for (int k = 0; k < NS; k++) {
        slog[k] = (int)hb_get(&hb, 4);
        if (slog[k] > fse_cap(k) || (slog[k] && slog[k] < FSE_MINLOG)) return -1;
    }
    for (int t = 0; t < NTAB; t++) {
        int k = fse_stream(t);
        uint16_t norm[FSE_MAXALPHA];
        if (kind[t] == 0) {
            if (!slog[k] || read_norm(&hb, norm, alpha[k], slog[k])) return -1;
            fse_build_dt(norm, alpha[k], slog[k], k, tabs->dt[t]);
            tabs->tlog[t] = slog[k]; tabs->valid[t] = 1;
        } else if (kind[t] == 2) {
            unsigned sym = hb_get(&hb, 7);
            if ((int)sym >= alpha[k]) return -1;
            memset(norm, 0, sizeof norm); norm[sym] = (uint16_t)(1u << slog[k]);
            fse_build_dt(norm, alpha[k], slog[k], k, tabs->dt[t]);
            tabs->tlog[t] = slog[k]; tabs->valid[t] = 1;
        } else if (kind[t] == 1 && (!tabs->valid[t] || tabs->tlog[t] != slog[k])) return -1;
    }
    if (br_overrun(&hb)) return -1;
    p += (((size_t)(hb.p - hb.start) * 8 + (size_t)hb.fake - (size_t)hb.nb) + 7) / 8;
    uint32_t ssize;
    if (get_varint(&p, end, &ssize) || ssize == 0 || ssize > (size_t)(end - p)) return -1;
    if (!p[ssize - 1]) return -1;
    rb_t r;
    r.base = p; r.ptr = ssize;
    r.consumed = 8 * (int64_t)ssize - (8 * ((int64_t)ssize - 1) + (31 - __builtin_clz(p[ssize - 1])));
    /* the context-selected tables are indexed as row [ctx][state] of tabs->dt, never past the end of one row */
    fd_t (*dl)[1 << FSE_MAXLOG] = tabs->dt + 0, (*dm)[1 << FSE_MAXLOG] = tabs->dt + T_ML, (*dof)[1 << FSE_MAXLOG] = tabs->dt + T_OF;
    const fd_t *dlo = tabs->dt[T_LO];
    rb_refill(&r);
    /* states are kept as byte offsets into their table row (entries are 8 bytes) */
    uint32_t sl8 = rb_get(&r, (unsigned)slog[0]) << 3, sm8 = rb_get(&r, (unsigned)slog[1]) << 3, so8 = rb_get(&r, (unsigned)slog[2]) << 3, sx8 = rb_get(&r, (unsigned)slog[3]) << 3;
    const char *dlb = (const char *)dl, *dmb = (const char *)dm, *dob = (const char *)dof, *dlob = (const char *)dlo;
    const char *rowl = dlb; /* ll row of the context from the previous sequence: bit 0 (literal length > 0) of ll_ctx */
    uint32_t mfl = 0;       /* previous match entry, whose bit 13 (match length base >= 8) is bit 1 of ll_ctx */
    /* Sequences are decoded in chunks into a small array (stage 1), their distances are resolved with a prefetch of each
     * match source (stage 2), then they are executed (stage 3). This keeps the serial FSE chain free of the copy loops'
     * mispredicted branches and gives the prefetches a chunk's worth of lead time. */
    enum { CH = 128 };
    uintptr_t ppos = (uintptr_t)s->op; /* predicted output position, only used to aim prefetches */
    uint32_t rep[HF_NREP] = { s->rep[0], s->rep[1], s->rep[2] };
    struct { uint32_t ll, ml, d; } q[CH];
#define SEQ(LAST, J) do { \
        rb_refill(&r); \
        /* both candidate ll rows (the next-context bit that comes from the previous match length is still unknown) are loaded at once and \
         * selected when it is known, so the table lookup chain ll -> ml -> ll is one load and a select per step instead of two loads */ \
        uint64_t la_ = ld64(rowl + sl8), lb_ = ld64(rowl + 4096 + sl8); \
        uint64_t el = sel64(mfl & 0x2000, lb_, la_); \
        uint32_t el_ns = (uint32_t)(el >> 48), el_nb = (uint32_t)(el >> 40) & 255; \
        if (!(LAST)) sl8 = ((el_ns + rb_get(&r, el_nb)) & FSE_MAXSTATE) << 3; \
        uint64_t em = ld64(dmb + (el_ns & 0x3800) + sm8); \
        uint32_t em_ns = (uint32_t)(em >> 48), em_nb = (uint32_t)(em >> 40) & 255; \
        if (!(LAST)) sm8 = ((em_ns + rb_get(&r, em_nb)) & FSE_MAXSTATE) << 3; \
        uint64_t eo = ld64(dob + (em_ns & 0x1800) + ((el_ns & 0x4000) >> 1) + so8); \
        uint32_t eo_ns = (uint32_t)(eo >> 48), eo_nb = (uint32_t)(eo >> 40) & 255; \
        if (!(LAST)) so8 = ((eo_ns + rb_get(&r, eo_nb)) & FSE_MAXSTATE) << 3; \
        uint32_t low = 0; \
        if ((uint32_t)eo >= 16) { \
            uint64_t ex = ld64(dlob + sx8); \
            low = (uint32_t)ex; \
            sx8 = (((uint32_t)(ex >> 48) + rb_get(&r, (uint32_t)(ex >> 40) & 255)) & FSE_MAXSTATE) << 3; \
        } \
        rowl = dlb + ((el_ns & 0x4000) >> 3); mfl = em_ns; /* next ll row = ll_ctx(el.vbase, em.vbase) */ \
        uint32_t el_xb = (uint32_t)(el >> 32) & 255, em_xb = (uint32_t)(em >> 32) & 255, eo_xb = (uint32_t)(eo >> 32) & 255; \
        /* refill only if the window cannot hold the extra bits */ \
        if (r.consumed + el_xb + em_xb + eo_xb > 64) rb_refill(&r); \
        uint32_t ll_ = (uint32_t)el; if (UNLIKELY(el_xb)) ll_ += rb_get(&r, el_xb); \
        uint32_t ml_ = (uint32_t)em; if (UNLIKELY(em_xb)) ml_ += rb_get(&r, em_xb); \
        q[J].ll = ll_; q[J].ml = ml_; \
        uint32_t ov_ = (uint32_t)eo; if (eo_xb) ov_ += rb_get(&r, eo_xb); \
        uint32_t d_ = rep_sel(rep, of_join(ov_, low)); \
        q[J].d = d_; \
        ppos += ll_; \
        __builtin_prefetch((const void *)(ppos - d_)); \
        ppos += (size_t)ml_ + HF_MINMATCH; \
    } while (0)
    for (uint32_t done = 0; done < nseq;) {
        uint32_t n = nseq - done < CH ? nseq - done : CH, m = n;
        int last = done + n == nseq;
        if (last) m--;
        for (uint32_t j = 0; j < m; j++) SEQ(0, j);
        if (last) SEQ(1, m);
        for (uint32_t j = 0; j < n; j++) if (exec_d(s, &lb, q[j].ll, q[j].ml, q[j].d, cx)) return -1;
        done += n;
    }
#undef SEQ
    s->lc->b = lb;
    memcpy(s->rep, rep, sizeof rep); /* repeat offsets carry over to the next block */
    *sp = st;
    /* A corrupt stream may select a table this block marks unused: it then holds stale but valid entries, the sequences decode to
     * garbage that exec_d bounds-checks, and the bit count or the checksum rejects the stream. */
    if (8 * r.ptr != r.consumed) return -1;
    *pp = p + ssize;
    return 0;
}

static int seqs_run_lit(dec_t *s, dtab_t *tabs, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq) { return seqs_run(s, tabs, pp, end, mode, nseq, 0); }
static int seqs_run_ctx(dec_t *s, dtab_t *tabs, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq) { return seqs_run(s, tabs, pp, end, mode, nseq, 1); }

int hf_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n) {
    const uint8_t *ip = in, *iend = in + in_n;
    dec_t s = { out, out + out_n, out, NULL, NULL, { 1, 4, 8 }, NULL, 0 };
    int rc = -1;
    uint8_t *litbuf = (uint8_t *)malloc(HF_BLOCK + HF_SLACK);
    dtab_t *tabs = (dtab_t *)calloc(1, sizeof *tabs);
    s.lc = (lctx_t *)calloc(1, sizeof(lctx_t));
    if (!litbuf || !tabs || !s.lc) { free(litbuf); free(tabs); free(s.lc); return -1; }
    s.lc->valid = 0;
    while (s.op < s.oend) {
        if (ip >= iend) goto done;
        unsigned hb = *ip++;
        uint32_t nlits, nseq;
        if (hb == HF_BLOCK_RAW) {
            uint32_t rn;
            if (get_varint(&ip, iend, &rn) || rn == 0 || rn > (size_t)(s.oend - s.op) || rn > (size_t)(iend - ip)) goto done;
            memcpy(s.op, ip, rn);
            s.op += rn; ip += rn;
            continue;
        }
        if (hb & ~15u) goto done;
        if ((hb & 8) && (hb & 3) != LM_CTX) goto done;
        if (get_varint(&ip, iend, &nlits) || nlits > HF_BLOCK) goto done;
        const int cx = (hb & 3) == LM_CTX;
        if (cx) { if (lits_ctx_init(s.lc, &ip, iend, nlits, (hb >> 3) & 1)) goto done; s.lleft = nlits; }
        else { if (lits_decode(&ip, iend, hb & 3, nlits, litbuf, &s.lp)) goto done; s.lend = s.lp + nlits; }
        if (get_varint(&ip, iend, &nseq) || nseq > HF_BLOCK) goto done;
        if (nseq && (cx ? seqs_run_ctx : seqs_run_lit)(&s, tabs, &ip, iend, (hb >> 2) & 1, nseq)) goto done;
        size_t rem = cx ? (size_t)s.lleft : (size_t)(s.lend - s.lp);
        if (rem > (size_t)(s.oend - s.op)) goto done;
        if (cx) { lc_run(s.lc, &s.lc->b, s.op, s.obase, (uint32_t)rem); if (br_overrun(&s.lc->b)) goto done; }
        else memcpy(s.op, s.lp, rem);
        s.op += rem;
    }
    rc = ip == iend ? 0 : -1;
done:
    free(litbuf); free(tabs); free(s.lc);
    return rc;
}
