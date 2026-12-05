/* parse.c: encoder. Lazy LZ77 parse over a whole-file window (hash chains, 3 repeat offsets), then per-block section coding. */
#include <stdlib.h>
#include "hf.h"
#include "mf.h"

hf_params hf_params_default(void) {
    hf_params p = { .chain_depth = 64, .nice_len = 64, .hash_bits = 22, .window_log = HF_WINDOW_LOG, .lazy = 1 };
    return p;
}

typedef struct { uint32_t len, d; int rep; } cand_t; /* rep: index of the repeat offset used, or -1 */

typedef struct {
    const uint8_t *in;
    mf *m;
    uint32_t rep[HF_NREP];
    int nice, lazy;
} enc_t;

static inline uint32_t ilog2(uint32_t v) { return 31u - (uint32_t)__builtin_clz(v | 1); }
/* Rough price in 1/4 literal bytes: longer is better, far offsets cost more. */
static inline int gain(const cand_t *c) { return 4 * (int)c->len - (c->rep >= 0 ? 1 : (int)ilog2(c->d) + 2); }
/* Reject short matches whose offset costs more than the literals they replace. */
static inline int worth(uint32_t len, uint32_t d) { return 6 * len > ilog2(d) + 10; }

static cand_t find_best(enc_t *e, size_t pos, uint32_t maxlen) {
    cand_t c = { 0, 0, -1 };
    if (maxlen < HF_MINMATCH) return c;
    const uint8_t *cur = e->in + pos;
    for (int r = 0; r < HF_NREP; r++) {
        uint32_t d = e->rep[r];
        if (d > pos) continue;
        uint32_t l = mf_match_len(cur, cur - d, maxlen);
        if (l >= HF_MINMATCH && l > c.len) { c.len = l; c.d = d; c.rep = r; }
    }
    uint32_t d, l = mf_find(e->m, pos, maxlen, &d);
    if (l >= MF_MIN_LEN && worth(l, d)) {
        cand_t x = { l, d, -1 };
        if (c.len == 0 || gain(&x) > gain(&c)) c = x;
    }
    return c;
}

static int emit_block(buf_t *ob, lc_plan_t *last, const uint8_t *blk, size_t bpos, const uint8_t *lits, uint32_t nlits, const hf_seq *seqs, uint32_t nseq) {
    size_t h = ob->n;
    unsigned lm, sm = 0;
    if (buf_byte(ob, 0) || buf_varint(ob, nlits) || lits_encode(ob, lits, nlits, &lm, blk, bpos, seqs, nseq, last)) return -1;
    if (buf_varint(ob, nseq)) return -1;
    if (nseq && seqs_encode(ob, seqs, nseq, &sm)) return -1;
    ob->p[h] = (uint8_t)(lm | sm << 2);
    return 0;
}

int hf_compress(const uint8_t *in, size_t n, const hf_params *p, uint8_t **out, size_t *out_n) {
    buf_t ob = { 0, 0, 0 };
    lc_plan_t lastplan;
    memset(&lastplan, 0, sizeof lastplan);
    *out = NULL; *out_n = 0;
    if (n == 0) { *out = (uint8_t *)malloc(1); *out_n = 0; return *out ? 0 : -1; }
    if (n > 0xFFFFFFF0u) return -1;
    enc_t e = { in, NULL, { 1, 4, 8 }, p->nice_len, p->lazy };
    e.m = mf_new(in, n, p);
    hf_seq *seqs = (hf_seq *)malloc(sizeof(hf_seq) * (HF_BLOCK / HF_MINMATCH + 2));
    uint8_t *lits = (uint8_t *)malloc(HF_BLOCK);
    if (!e.m || !seqs || !lits) goto fail;
    for (size_t bs = 0; bs < n;) {
        size_t be = n - bs > HF_BLOCK ? bs + HF_BLOCK : n, pos = bs, anchor = bs;
        uint32_t nseq = 0, nlits = 0;
        while (pos < be) {
            cand_t c = find_best(&e, pos, (uint32_t)(be - pos));
            if (c.len == 0) { pos++; continue; }
            for (int k = 0; k < e.lazy && c.len < (uint32_t)e.nice && pos + 1 < be; k++) {
                cand_t x = find_best(&e, pos + 1, (uint32_t)(be - pos - 1));
                if (x.len == 0 || gain(&x) <= gain(&c) + 1) break;
                pos++; c = x;
            }
            uint32_t ll = (uint32_t)(pos - anchor), ofv = c.d + 2;
            for (uint32_t r = 0; r < HF_NREP; r++) if (c.d == e.rep[r]) { ofv = r; break; }
            rep_apply(e.rep, ofv);
            memcpy(lits + nlits, in + anchor, ll); nlits += ll;
            seqs[nseq].ll = ll; seqs[nseq].ml = c.len - HF_MINMATCH; seqs[nseq].ofv = ofv; nseq++;
            mf_skip(e.m, pos + c.len);
            pos += c.len; anchor = pos;
        }
        memcpy(lits + nlits, in + anchor, be - anchor); nlits += (uint32_t)(be - anchor);
        if (emit_block(&ob, &lastplan, in + bs, bs, lits, nlits, seqs, nseq)) goto fail;
        bs = be;
    }
    mf_free(e.m); free(seqs); free(lits);
    *out = ob.p; *out_n = ob.n;
    return 0;
fail:
    mf_free(e.m); free(seqs); free(lits); free(ob.p);
    return -1;
}
