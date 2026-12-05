/* dec.c: bounds-checked decoder. Per block: literals into a buffer, then sequences executed with wild copies into slack. */
#include <stdlib.h>
#include "hf.h"

typedef struct {
    uint8_t *op, *oend;
    const uint8_t *obase, *lp, *lend;
    uint32_t rep[HF_NREP];
    lctx_t *lc;        /* context-coded literals (cx mode) */
    uint32_t lleft;    /* literals left in the block (cx mode) */
} dec_t;

/* Run one sequence; ml is length - HF_MINMATCH. Returns -1 on any violation. */
static inline __attribute__((always_inline)) int exec_seq(dec_t *s, uint32_t ll, uint32_t ml, uint32_t ofv, const int cx) {
    uint8_t *op = s->op;
    const uint8_t *lp = s->lp;
    size_t mlen = (size_t)ml + HF_MINMATCH;
    if (UNLIKELY(ll > (cx ? (size_t)s->lleft : (size_t)(s->lend - lp)))) return -1;
    if (UNLIKELY(ll + mlen > (size_t)(s->oend - op))) return -1;
    uint32_t d = rep_apply(s->rep, ofv);
    if (UNLIKELY(d > (size_t)(op + ll - s->obase))) return -1;
    if (cx) {
        lc_run(s->lc, op, s->obase, ll);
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
        do { memcpy(t, q, 16); t += 16; q += 16; } while (t < te);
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

static inline __attribute__((always_inline)) int seqs_run(dec_t *s, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq, const int cx) {
    const uint8_t *p = *pp;
    if (mode == SM_RAW) {
        for (uint32_t i = 0; i < nseq; i++) {
            uint32_t ll, ml, ofv;
            if (get_varint(&p, end, &ll) || get_varint(&p, end, &ml) || get_varint(&p, end, &ofv)) return -1;
            if (exec_seq(s, ll, ml, ofv, cx)) return -1;
        }
        *pp = p;
        return 0;
    }
    static const int alpha[3] = { HF_LL_ALPHA, HF_ML_ALPHA, HF_OF_ALPHA };
    hs_t tab[3][1 << HF_SEQ_MAXLEN];
    uint32_t mask[3];
    for (int k = 0; k < 3; k++) {
        uint8_t lens[HF_OF_ALPHA];
        int single, tlog;
        if (huff_read_lens(&p, end, lens, alpha[k], HF_SEQ_MAXLEN, &single, &tlog)) return -1;
        huff_fill_seq(lens, alpha[k], tlog, single, tab[k]);
        mask[k] = (1u << tlog) - 1;
    }
    uint32_t ssize;
    if (get_varint(&p, end, &ssize) || ssize > (size_t)(end - p)) return -1;
    br_t b;
    br_init(&b, p, ssize);
    const hs_t *tl = tab[0], *tm = tab[1], *to = tab[2];
#define FIELD(T, M, v) do { \
        hs_t e = T[b.bits & M]; \
        unsigned c = e.clen, x = e.xbits; \
        v = e.base + (uint32_t)((b.bits >> c) & ((1ull << x) - 1)); \
        b.bits >>= c + x; b.nb -= (int)(c + x); } while (0)
    for (uint32_t i = 0; i < nseq; i++) {
        uint32_t ll, ml, ofv;
        br_refill(&b);
        FIELD(tl, mask[0], ll);
        FIELD(tm, mask[1], ml);
        br_refill(&b);
        FIELD(to, mask[2], ofv);
        if (exec_seq(s, ll, ml, ofv, cx)) return -1;
    }
#undef FIELD
    if (br_overrun(&b)) return -1;
    *pp = p + ssize;
    return 0;
}

static int seqs_run_lit(dec_t *s, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq) { return seqs_run(s, pp, end, mode, nseq, 0); }
static int seqs_run_ctx(dec_t *s, const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t nseq) { return seqs_run(s, pp, end, mode, nseq, 1); }

int hf_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n) {
    const uint8_t *ip = in, *iend = in + in_n;
    dec_t s = { out, out + out_n, out, NULL, NULL, { 1, 4, 8 }, NULL, 0 };
    int rc = -1;
    uint8_t *litbuf = (uint8_t *)malloc(HF_BLOCK + HF_SLACK);
    s.lc = (lctx_t *)malloc(sizeof(lctx_t));
    if (!litbuf || !s.lc) { free(litbuf); free(s.lc); return -1; }
    s.lc->valid = 0;
    while (s.op < s.oend) {
        if (ip >= iend) goto done;
        unsigned hb = *ip++;
        uint32_t nlits, nseq;
        if (hb & ~15u) goto done;
        if ((hb & 8) && (hb & 3) != LM_CTX) goto done;
        if (get_varint(&ip, iend, &nlits) || nlits > HF_BLOCK) goto done;
        const int cx = (hb & 3) == LM_CTX;
        if (cx) { if (lits_ctx_init(s.lc, &ip, iend, nlits, (hb >> 3) & 1)) goto done; s.lleft = nlits; }
        else { if (lits_decode(&ip, iend, hb & 3, nlits, litbuf, &s.lp)) goto done; s.lend = s.lp + nlits; }
        if (get_varint(&ip, iend, &nseq) || nseq > HF_BLOCK) goto done;
        if (nseq && (cx ? seqs_run_ctx : seqs_run_lit)(&s, &ip, iend, (hb >> 2) & 1, nseq)) goto done;
        size_t rem = cx ? (size_t)s.lleft : (size_t)(s.lend - s.lp);
        if (rem > (size_t)(s.oend - s.op)) goto done;
        if (cx) { lc_run(s.lc, s.op, s.obase, (uint32_t)rem); if (br_overrun(&s.lc->b)) goto done; }
        else memcpy(s.op, s.lp, rem);
        s.op += rem;
    }
    rc = ip == iend ? 0 : -1;
done:
    free(litbuf); free(s.lc);
    return rc;
}
