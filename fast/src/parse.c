/* parse.c: encoder. Price-based near-optimal parse per block: binary-tree match finder, forward
 * dynamic programme over the block priced with the real Huffman code lengths of the previous pass
 * (a few passes per block, the smallest result wins), then per-block section coding. */
#include <stdlib.h>
#include "hf.h"
#include "fse.h"
#include "mf.h"
#include <stdio.h>
#include <time.h>
#ifdef F_PROF
static double tt[8]; static inline double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#define TM(k,x) do{double t0=now();x;tt[k]+=now()-t0;}while(0)
#else
#define TM(k,x) x
#endif

#ifndef F_DEPTH
#define F_DEPTH 32
#endif
#ifndef F_NICE
#define F_NICE 128
#endif
#ifndef F_SPAN
#define F_SPAN HF_BLOCK
#endif
#if F_SPAN > HF_BLOCK
#error "F_SPAN must not exceed HF_BLOCK"
#endif
#ifndef F_UNUSED
#define F_UNUSED 2
#endif
#ifndef F_HBITS
#define F_HBITS 22
#endif
#ifndef F_LAMBDA
#define F_LAMBDA 16 /* decode-cost-aware parse: per-sequence penalty in 1/16 bit, so the DP prefers fewer, longer sequences */
#endif
#ifndef F_LITPEN
#define F_LITPEN 8 /* per-literal penalty in 1/16 bit */
#endif
#ifndef F_PASSES
#define F_PASSES 2
#endif
#ifndef F_KMASK
#define F_KMASK 7 /* a block without a context plan searches for one every F_KMASK + 1 blocks */
#endif
#ifndef F_MLT
#define F_MLT 512
#endif
#ifndef F_GAP
#define F_GAP 30 /* permille: a pass whose parse the real tables code at most this much (relative) below the DP's price is the last */
#endif
#ifndef F_SEARCH
#define F_SEARCH 8 /* full literal-plan search every F_SEARCH blocks (more often while the previous block had no context plan); other blocks refit the previous plan */
#endif

hf_params hf_params_default(void) {
    hf_params p = { .chain_depth = F_DEPTH, .nice_len = F_NICE, .hash_bits = F_HBITS, .window_log = HF_WINDOW_LOG, .lazy = 0, .passes = 0 };
    return p;
}

#define PS 16 /* price units per bit */
#define PINF 0xFFFFFFFFu

int seqs_export_costs(uint16_t *out, int unit); /* seqenc.c */

/* Prices in 1/PS bit. Sequence prices come from the FSE tables the sequence coder chose for the previous pass
 * (cost = log2(L / norm), code price only, extra bits are added by the pr_* helpers): t[] is indexed by table
 * (literal length ctx 0..NLC-1, then T_ML.., T_OF.., T_LO) and symbol code. */
typedef struct {
    uint16_t lit[HF_LIT_ALPHA];
    uint16_t t[NTAB][FSE_MAXALPHA];
    int cx;                                 /* literals priced by the context tables clit (the decoder's tables), else by lit */
    uint16_t clit[LC_MAXK][HF_LIT_ALPHA];
    uint8_t ctab[2 * 16 * 256];
    uint16_t mlp[NMC][F_MLT];               /* match length price (code and extra bits) by ml table context and length value, for the short ones */
} prices_t;

/* Hook for the literal price (job F2R): price of the literal at cur[0], in 1/PS bit. Today a block-wide order-0
 * Huffman length; a context-selected literal coder would use cur[-1] here. */
static inline uint32_t pr_lit(const prices_t *p, const uint8_t *cur) { return p->lit[cur[0]]; }

/* ll: price of literal length v under ll context cl. */
static inline uint32_t pr_ll(const prices_t *p, uint32_t cl, uint32_t v) { uint32_t c = vcode(v); return p->t[cl][c] + vcode_xbits(c) * PS; }
/* Match length value v = len - 3 priced with the ml table chosen by the literal length of the sequence. */
static inline uint32_t pr_ml(const uint16_t *mt, uint32_t v) { uint32_t c = vcode(v); return mt[c] + vcode_xbits(c) * PS; }
static inline const uint16_t *ml_tab(const prices_t *p, uint32_t ll) { return p->t[T_ML + ml_ctx(ll)]; }
/* Offset value ofv (0..2 repeat, else dist + 2) priced exactly: the high code under table ctx oc, its extra bits and
 * the coded low bits of far offsets. */
static inline uint32_t pr_of(const prices_t *p, uint32_t oc, uint32_t ofv) {
    uint32_t low, hi = of_hi(ofv, &low), c = of_code(hi);
    uint32_t r = p->t[T_OF + oc][c] + of_xbits(c) * PS;
    if (hi >= 16) r += p->t[T_LO][low];
    return r;
}
/* pr_of for the four match length classes (table contexts oc0 .. oc0 + 3) of one offset value: the code and the extra bits are shared. */
static inline void pr_of4(const prices_t *p, uint32_t oc0, uint32_t ofv, uint32_t out[4]) {
    uint32_t low, hi = of_hi(ofv, &low), c = of_code(hi);
    uint32_t r = of_xbits(c) * PS;
    if (hi >= 16) r += p->t[T_LO][low];
    for (uint32_t k = 0; k < 4; k++) out[k] = p->t[T_OF + oc0 + k][c] + r;
}
/* of table ctx for a sequence with literal length ll and match length value m (= len - 3), derived like of_ctx. */
static inline uint32_t of_ctxv(uint32_t llnz, uint32_t m) { return (m < 2 ? m : m < 4 ? 2u : 3u) + (llnz ? 4u : 0u); }

static void set_lit_table(uint16_t *dst, const uint32_t *freq) {
    uint8_t lens[HF_LIT_ALPHA];
    int n = huff_build(freq, HF_LIT_ALPHA, HF_LIT_MAXLEN, lens), mx = 0;
    for (int s = 0; s < HF_LIT_ALPHA; s++) if (lens[s] > mx) mx = lens[s];
    for (int s = 0; s < HF_LIT_ALPHA; s++) {
        int l = lens[s] ? lens[s] : mx + F_UNUSED;
        if (n == 0) l = 8;
        dst[s] = (uint16_t)(l * PS);
    }
}

/* Price literals with the tables of a literal plan: the DP knows the context of every literal exactly. */
static void set_ctx_lit_prices(prices_t *pr, const lc_plan_t *pl) {
    pr->cx = pl->mode >= 0 && pl->K >= 2;
    if (!pr->cx) return;
    for (int k = 0; k < pl->K; k++) {
        int mx = 0, used = 0;
        for (int s = 0; s < HF_LIT_ALPHA; s++) { if (pl->lens[k][s] > mx) mx = pl->lens[k][s]; used += pl->lens[k][s] != 0; }
        for (int s = 0; s < HF_LIT_ALPHA; s++) {
            int l = pl->lens[k][s] ? pl->lens[k][s] : mx + F_UNUSED;
            if (used == 1 && pl->lens[k][s]) l = 0;
            pr->clit[k][s] = (uint16_t)(l * PS);
        }
    }
    lits_ctx_table(pl, pr->ctab);
}

static void flat_seq_prices(prices_t *pr) {
    for (int t = 0; t < NTAB; t++) {
        int k = fse_stream(t);
        for (int s = 0; s < FSE_MAXALPHA; s++) pr->t[t][s] = (uint16_t)((k < 2 ? 6 : k == 2 ? (s < HF_NREP ? 3 : 7) : 3) * PS);
    }
}

/* DP node. dist 0 = literal. ll: literal run length ending here; cl: ll table context of the sequence that run
 * belongs to (set by the previous match: its ll class and match length class). */
typedef struct { uint32_t price, len, dist, ll, cl, rep[HF_NREP]; } node_t;

typedef struct {
    const uint8_t *in;
    mf *m;
    uint32_t rep[HF_NREP];
    uint32_t nice;
    node_t *nd;
    uint32_t *stk, *ms;
    mf_match *mc;
    size_t mc_cap;
} enc_t;

static inline void rep_after(uint32_t out[HF_NREP], const uint32_t in[HF_NREP], uint32_t d) {
    if (d == in[0]) { out[0] = in[0]; out[1] = in[1]; out[2] = in[2]; }
    else if (d == in[1]) { out[0] = d; out[1] = in[0]; out[2] = in[2]; }
    else { out[0] = d; out[1] = in[0]; out[2] = in[1]; }
}

/* List the matches of every position of the block (positions inside a match of at least nice are
 * inserted but not searched; the parse jumps over them). */
static int fill_cache(enc_t *e, size_t bs, uint32_t L) {
    size_t cnt = 0;
    for (uint32_t i = 0; i < L;) {
        if (cnt + MF_MAX_MATCHES > e->mc_cap) {
            size_t cap = e->mc_cap * 2;
            mf_match *t = (mf_match *)realloc(e->mc, cap * sizeof *t);
            if (!t) return -1;
            e->mc = t; e->mc_cap = cap;
        }
        e->ms[i] = (uint32_t)cnt;
        uint32_t nm = mf_find(e->m, bs + i, L - i, e->mc + cnt);
        cnt += nm;
        if (nm && e->mc[cnt - 1].len >= e->nice) {
            uint32_t l = e->mc[cnt - 1].len;
            for (uint32_t k = 1; k < l; k++) e->ms[i + k] = (uint32_t)cnt;
            mf_skip(e->m, bs + i + l);
            i += l;
        } else i++;
    }
    e->ms[L] = (uint32_t)cnt;
    return 0;
}

/* Relax the lengths lo..hi of one candidate with distance d from node n. bp: price before the sequence's own
 * ml/of/next-ll fields; mt: ml table; ofv: offset value; oc0: ll-nonzero part of the of context;
 * l0: price of the next ll = 0 under a context made from this match (index: match length value >= 8). */
static inline void relax(node_t *nd, uint32_t i, uint32_t bp, const prices_t *pr, const uint16_t *mt, const uint16_t *mlp, uint32_t llnz,
                         uint32_t ofv, const uint32_t l0[2], uint32_t lo, uint32_t hi, uint32_t d) {
    uint32_t ofp[4];
    pr_of4(pr, llnz ? 4u : 0u, ofv, ofp);
    /* the price of a length is the same for lengths of one segment except for the ml code part (mlp): segments of the
     * match length value m = l - 3: 0 | 1 | 2..3 | 4..7 | 8.. (of context class, and l0 for m >= 8) */
    static const uint32_t send[5] = { 3, 4, 6, 10, 0xFFFFFFFFu };
    static const uint8_t scl[5] = { 0, 1, 2, 3, 3 }, sl0[5] = { 0, 0, 0, 0, 1 };
    uint32_t l = lo;
    for (int g = 0; g < 5 && l <= hi; g++) {
        if (l > send[g]) continue;
        const uint32_t e = hi < send[g] ? hi : send[g], b = bp + F_LAMBDA + ofp[scl[g]] + l0[sl0[g]];
        const uint32_t e1 = e - HF_MINMATCH < F_MLT ? e : HF_MINMATCH + F_MLT - 1;
        for (; l <= e1; l++) {
            uint32_t p = b + mlp[l - HF_MINMATCH];
            node_t *t = &nd[i + l];
            if (p < t->price) { t->price = p; t->len = l; t->dist = d; }
        }
        for (; l <= e; l++) {
            uint32_t p = b + pr_ml(mt, l - HF_MINMATCH);
            node_t *t = &nd[i + l];
            if (p < t->price) { t->price = p; t->len = l; t->dist = d; }
        }
    }
}

/* Forward DP over the block: nd[i] holds the cheapest known way to code the first i bytes. Each node carries the
 * context inputs of the sequence coder (its literal run and the previous match's classes), so a sequence is priced
 * with the tables the coder will select. */
static void build_mlp(prices_t *pr) {
    for (uint32_t c = 0; c < NMC; c++) for (uint32_t m = 0; m < F_MLT; m++) pr->mlp[c][m] = (uint16_t)pr_ml(pr->t[T_ML + c], m);
}

static void run_dp(enc_t *e, size_t bs, uint32_t L, const prices_t *pr, const uint32_t rep0[HF_NREP]) {
    node_t *nd = e->nd;
    const uint8_t *in = e->in + bs;
    const uint32_t nice = e->nice;
    nd[0].price = pr_ll(pr, 0, 0); nd[0].ll = 0; nd[0].cl = 0; nd[0].len = 0; nd[0].dist = 0;
    memcpy(nd[0].rep, rep0, sizeof nd[0].rep);
    for (uint32_t j = 1; j <= L; j++) nd[j].price = PINF;
    for (uint32_t i = 0; i < L;) {
        node_t *n = &nd[i];
        if (n->price == PINF) { i++; continue; }
        if (i > 0) {
            const node_t *p = &nd[i - n->len];
            if (n->dist) { n->ll = 0; n->cl = (p->ll ? 1u : 0u) + (n->len - HF_MINMATCH < 8 ? 0u : 2u); rep_after(n->rep, p->rep, n->dist); }
            else { n->ll = p->ll + 1; n->cl = p->cl; memcpy(n->rep, p->rep, sizeof n->rep); }
        }
        const size_t ap = bs + i;
        const uint32_t avail = L - i, base = n->price, llnz = n->ll != 0;
        const uint8_t *cur = in + i;
        const mf_match *mm = e->mc + e->ms[i];
        const uint32_t nm = e->ms[i + 1] - e->ms[i];
        const uint32_t mainlen = nm ? mm[nm - 1].len : 0;
        uint32_t rl[HF_NREP] = { 0, 0, 0 }, rbest = 0, rbi = 0;
        if (avail >= HF_MINMATCH) {
            for (uint32_t r = 0; r < HF_NREP; r++) {
                uint32_t d = n->rep[r];
                if (d > ap) continue;
                uint32_t l = mf_match_len(cur, cur - d, avail);
                if (l >= HF_MINMATCH) { rl[r] = l; if (l > rbest) { rbest = l; rbi = r; } }
            }
        }
        /* price of the next sequence's ll = 0 after a match from here, by the match length class */
        const uint32_t l0[2] = { pr_ll(pr, llnz, 0), pr_ll(pr, llnz + 2u, 0) };
        const uint16_t *mt = ml_tab(pr, n->ll), *mlp = pr->mlp[ml_ctx(n->ll)];
        if (rbest >= nice || mainlen >= nice) {
            uint32_t len, dist, ofv;
            if (rbest >= mainlen) { len = rbest; dist = n->rep[rbi]; ofv = rbi; }
            else { len = mainlen; dist = mm[nm - 1].dist; ofv = dist + 2; }
            relax(nd, i, base, pr, mt, mlp, llnz, ofv, l0, len, len, dist);
            i += len;
            continue;
        }
        {
            uint32_t ll = n->ll;
            uint32_t lp = pr_lit(pr, cur);
            if (pr->cx) {
                unsigned p1 = ap >= 1 ? in[(ptrdiff_t)i - 1] : 0, p2 = ap >= 2 ? in[(ptrdiff_t)i - 2] : 0;
                lp = pr->clit[pr->ctab[(ll == 0 ? 4096u : 0u) | (p2 >> 4) << 8 | p1]][cur[0]];
            }
            uint32_t p = base + lp + F_LITPEN + pr_ll(pr, n->cl, ll + 1) - pr_ll(pr, n->cl, ll);
            node_t *t = &nd[i + 1];
            if (p < t->price) { t->price = p; t->len = 1; t->dist = 0; }
        }
        for (uint32_t r = 0; r < HF_NREP; r++) {
            if (!rl[r]) continue;
            relax(nd, i, base, pr, mt, mlp, llnz, r, l0, HF_MINMATCH, rl[r], n->rep[r]);
        }
        uint32_t lo = HF_MINMATCH;
        for (uint32_t k = 0; k < nm; k++) {
            const uint32_t d = mm[k].dist, hi = mm[k].len;
            if (d == n->rep[0] || d == n->rep[1] || d == n->rep[2]) { lo = hi + 1; continue; }
            if (hi >= lo) relax(nd, i, base, pr, mt, mlp, llnz, d + 2, l0, lo, hi, d);
            lo = hi + 1;
        }
        i++;
    }
}

/* Turn the chosen path into sequences and the literal stream; returns the sequence count. */
static uint32_t extract(const enc_t *e, size_t bs, uint32_t L, const uint32_t rep0[HF_NREP], hf_seq *seqs,
                        uint8_t *lits, uint32_t *nlits, uint32_t repout[HF_NREP]) {
    const node_t *nd = e->nd;
    const uint8_t *src = e->in + bs;
    uint32_t k = 0, nseq = 0, nl = 0, anchor = 0;
    for (uint32_t i = L; i > 0; i -= nd[i].len) e->stk[k++] = i;
    memcpy(repout, rep0, sizeof(uint32_t) * HF_NREP);
    while (k--) {
        uint32_t i = e->stk[k], len = nd[i].len, d = nd[i].dist;
        if (!d) continue;
        uint32_t ll = i - len - anchor, ofv = d + 2;
        for (uint32_t r = 0; r < HF_NREP; r++) if (d == repout[r]) { ofv = r; break; }
        rep_apply(repout, ofv);
        memcpy(lits + nl, src + anchor, ll); nl += ll;
        seqs[nseq].ll = ll; seqs[nseq].ml = len - HF_MINMATCH; seqs[nseq].ofv = ofv; nseq++;
        anchor = i;
    }
    memcpy(lits + nl, src + anchor, L - anchor); nl += L - anchor;
    *nlits = nl;
    return nseq;
}

static void collect_lits(uint32_t *lit, const uint8_t *lits, uint32_t nlits) {
    memset(lit, 0, HF_LIT_ALPHA * sizeof *lit);
    for (uint32_t i = 0; i < nlits; i++) lit[lits[i]]++;
}

static int emit_block(buf_t *ob, lc_plan_t *last, const uint8_t *blk, size_t bpos, const uint8_t *lits, uint32_t nlits, const hf_seq *seqs, uint32_t nseq, const lc_plan_t *hint, int level, lc_plan_t *used) {
    size_t h = ob->n;
    unsigned lm, sm = 0;
    if (buf_byte(ob, 0) || buf_varint(ob, nlits) || lits_encode(ob, lits, nlits, &lm, blk, bpos, seqs, nseq, last, hint, level, used)) return -1;
    if (buf_varint(ob, nseq)) return -1;
    if (nseq && seqs_encode(ob, seqs, nseq, &sm)) return -1;
    ob->p[h] = (uint8_t)(lm | sm << 2);
    return 0;
}

/* A run of stored blocks: header byte HF_BLOCK_RAW, varint byte count, the bytes. */
static int flush_raw(buf_t *ob, const uint8_t *in, size_t at, size_t len) {
    if (!len) return 0;
    if (buf_byte(ob, HF_BLOCK_RAW) || buf_varint(ob, (uint32_t)len)) return -1;
    return buf_put(ob, in + at, len);
}

int hf_compress(const uint8_t *in, size_t n, const hf_params *p, uint8_t **out, size_t *out_n) {
    buf_t ob = { 0, 0, 0 }, trial = { 0, 0, 0 }, best = { 0, 0, 0 };
    lc_plan_t lastplan, plan0, plan1, used; /* literal table plan carried between blocks */
    memset(&lastplan, 0, sizeof lastplan);
    memset(&used, 0, sizeof used);
    *out = NULL; *out_n = 0;
    if (n == 0) { *out = (uint8_t *)malloc(1); *out_n = 0; return *out ? 0 : -1; }
    if (n > 0xFFFFFFF0u) return -1;
    enc_t e = { in, NULL, { 1, 4, 8 }, (uint32_t)p->nice_len, NULL, NULL, NULL, NULL, 0 };
    e.m = mf_new(in, n, p);
    e.nd = (node_t *)malloc((HF_BLOCK + 1) * sizeof(node_t));
    e.stk = (uint32_t *)malloc((HF_BLOCK + 1) * sizeof(uint32_t));
    e.ms = (uint32_t *)malloc((HF_BLOCK + 1) * sizeof(uint32_t));
    e.mc_cap = (size_t)HF_BLOCK * 4;
    e.mc = (mf_match *)malloc(e.mc_cap * sizeof(mf_match));
    seqs_reset();
    hf_seq *seqs = (hf_seq *)malloc(sizeof(hf_seq) * (HF_BLOCK / HF_MINMATCH + 2));
    uint8_t *lits = (uint8_t *)malloc(HF_BLOCK);
    prices_t *pr = (prices_t *)malloc(sizeof *pr);
    uint32_t *st = (uint32_t *)malloc(HF_LIT_ALPHA * sizeof *st);
    void *sst0 = malloc(seqs_state_size()), *sst1 = malloc(seqs_state_size());
    if (!sst0 || !sst1 || !e.m || !e.nd || !e.stk || !e.ms || !e.mc || !seqs || !lits || !pr || !st) goto fail;
    int have_seq_prices = 0;
    const int npass = p->passes > 0 ? p->passes : F_PASSES;
    unsigned bno = 0;
    size_t raw_at = 0, raw_n = 0; /* pending run of stored blocks: [raw_at, raw_at + raw_n) */
    for (size_t bs = 0; bs < n;) {
        size_t be = n - bs > F_SPAN ? bs + F_SPAN : n;
        uint32_t L = (uint32_t)(be - bs), best_rep[HF_NREP], rep_try[HF_NREP];
        int fc; TM(0, fc = fill_cache(&e, bs, L)); if (fc) goto fail;
        /* first prices: literal histogram of the block, sequence prices of the previous block */
        collect_lits(st, in + bs, L);
        set_lit_table(pr->lit, st);
        set_ctx_lit_prices(pr, &lastplan); /* the previous block's context tables, when it had any */
        if (!have_seq_prices) flat_seq_prices(pr);
        best.n = 0;
        seqs_state_get(sst0); plan0 = lastplan; /* every trial starts from the tables the previous block left */
        const int search_now = bno % F_SEARCH == 0 || (plan0.K < 2 && (bno & F_KMASK) == 0);
        bno++;
        for (int pass = 0; pass < npass; pass++) {
            TM(1, (build_mlp(pr), run_dp(&e, bs, L, pr, e.rep)));
            uint32_t nlits, nseq; TM(2, nseq = extract(&e, bs, L, e.rep, seqs, lits, &nlits, rep_try));
            trial.n = 0;
            seqs_state_set(sst0); lastplan = plan0;
            /* a pass that is going to be the last one gets the full literal-plan search; the earlier ones refit the previous plan */
            int eb; TM(3+(pass>0), eb = emit_block(&trial, &lastplan, in + bs, bs, lits, nlits, seqs, nseq, pass == 0 ? &plan0 : &used, pass == npass - 1 && search_now, &used)); if (eb) goto fail;
            /* the DP priced this parse with the tables of the previous pass (or block); when the real tables code it at about that
             * price, a second pass would find next to nothing: this was the last pass */
            /* the decode-cost penalties (F_LAMBDA per sequence, F_LITPEN per literal) are not coded bits: take them out of the DP price */
            int64_t dp_bits = (int64_t)e.nd[L].price - (int64_t)nseq * F_LAMBDA - (int64_t)nlits * F_LITPEN;
            int last = pass == npass - 1 || (nseq && (dp_bits / (PS * 8) - (int64_t)trial.n) * 1000 < (int64_t)F_GAP * (int64_t)trial.n);
            if (last && pass < npass - 1 && search_now) { /* the full literal-plan search the skipped pass would have done, on this parse */
                trial.n = 0; seqs_state_set(sst0); lastplan = plan0;
                TM(4, eb = emit_block(&trial, &lastplan, in + bs, bs, lits, nlits, seqs, nseq, &plan0, 1, &used)); if (eb) goto fail;
            }
            if (best.n == 0 || trial.n < best.n) {
                buf_t t = best; best = trial; trial = t;
                seqs_state_get(sst1); plan1 = lastplan;
                memcpy(best_rep, rep_try, sizeof best_rep);
            }
            collect_lits(st, lits, nlits);
            set_lit_table(pr->lit, st);
            set_ctx_lit_prices(pr, &used);
            if (nseq && !seqs_export_costs(&pr->t[0][0], PS)) have_seq_prices = 1;
            if (last) break;
        }
        if (best.n + 32 >= L) { /* coding saves next to nothing: store the block raw, tables and repeat offsets stay as they were */
            seqs_state_set(sst0); lastplan = plan0;
            if (!raw_n) raw_at = bs;
            raw_n += L;
        } else {
            if (flush_raw(&ob, in, raw_at, raw_n)) goto fail;
            raw_n = 0;
            if (buf_put(&ob, best.p, best.n)) goto fail;
            seqs_state_set(sst1); lastplan = plan1;
            memcpy(e.rep, best_rep, sizeof e.rep);
        }
        bs = be;
    }
    if (flush_raw(&ob, in, raw_at, raw_n)) goto fail;
    mf_free(e.m); free(e.nd); free(e.stk); free(e.ms); free(e.mc); free(seqs); free(lits); free(pr); free(st); free(sst0); free(sst1);
    free(trial.p); free(best.p);
#ifdef F_PROF
    fprintf(stderr, "mf %.2f dp %.2f extract %.2f emit0 %.2f emit12 %.2f", tt[0], tt[1], tt[2], tt[3], tt[4]); fputc(10, stderr);
#endif
    *out = ob.p; *out_n = ob.n;
    return 0;
fail:
    mf_free(e.m); free(e.nd); free(e.stk); free(e.ms); free(e.mc); free(seqs); free(lits); free(pr); free(st); free(sst0); free(sst1);
    free(trial.p); free(best.p); free(ob.p);
    return -1;
}
