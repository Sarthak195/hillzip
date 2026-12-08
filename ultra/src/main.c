/* main.c: CLI ("hz c" / "hz d", stdin to stdout), stream header (magic "HU" for the ultra track, version, u64 size, u32 CRC32C) and I/O.
 * After the filter side bytes come a u32 LE word-transform side length and its bytes (0: no transform; the encoder
 * uses the transform only when no block is BWT, since BWT codes the raw text better);
 * the body then codes the transformed data (the input itself without a transform), nothing for an empty input: a mode byte, then
 *   0: one LZ stream of the whole input;
 *   1: blocks of BWT_MAX_BLOCK bytes (the last one shorter), each a type byte (0 LZ, 1 BWT), a u32 LE
 *      payload length and the payload;
 *   4: numeric array (num.h): as mode 2, with the payload of a region of 16-bit image samples;
 *   2: typed records (rec.h), only with empty side descriptions: a u32 LE payload length, the payload (the region of
 *      fixed-length records, coded field by field with the static back end sbe.h), then the container of the rest buffer
 *      (the bytes around the region and the pass-through fields), coded by the generic path.
 * Everything after the 15-byte header is one "container" (compress_container, decode_container). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "hz.h"
#include "filter.h"
#include "wrt.h"
#include "crc.h"
#include "bwt.h"
#include "rec.h"
#include "num.h"

/* Block choice. Each block is coded as LZ or as BWT, whichever costs less in bytes plus decode time:
 *   cost = bytes + lambda * modelled decode seconds
 * (lambda: bytes that one second of decode time is worth; lower for text, the inputs the word transform applies
 * to, since BWT's lead there is the one that carries over to other data). The decode times are modelled from the
 * raw size, the coded size and, for LZ, the token counts of the trial (seconds per byte or token, fitted on Silesia,
 * the c6 sample and the t6 set on the bench core). The LZ side of a single-block input is the word-transformed data
 * when the transform applies (it is global, so it only competes for the one block), else the block itself.
 * Sizes: a trial of both coders on a sample, then the whole block through BWT (cheap) when it can pay, and the
 * whole block through LZ only when the estimate is close. A file of several blocks must also keep its modelled
 * decode speed above BWT_FLOOR: the BWT blocks that save the fewest bytes per second of extra decode time go
 * back to LZ until it does. */
#ifndef BWT_LAMBDA
#define BWT_LAMBDA 1.2e6 /* bytes per second of decode time, data the word transform does not apply to */
#endif
#ifndef BWT_LAMBDA_TEXT
#define BWT_LAMBDA_TEXT 3.7e5 /* the same for text, where BWT's lead holds up on other data and a few % are worth the time */
#endif
#ifndef BWT_FLOOR
#define BWT_FLOOR 45e6 /* bytes per second of output, files of several blocks */
#endif
#define T_LZ_LIT 16.6e-9 /* LZ: per literal */
#define T_LZ_MAT 46.5e-9 /* LZ: per match (repeats included) */
#define T_LZ_N 0.74e-9   /* LZ: per raw byte */
#define T_LZ_OUT 12.8e-9 /* LZ: per coded byte */
#define T_LZ_WRT 2.04e-9 /* LZ: more per raw byte when the word transform is undone */
#define T_BWT_N 6.12e-9  /* BWT: per raw byte */
#define T_BWT_BIG 3.04e-9 /* BWT: more per raw byte in blocks of BWT_BIG bytes and more (64-bit tables) */
#define T_BWT_OUT 53.6e-9 /* BWT: per coded byte */
#define BWT_BIG ((size_t)1 << 24)
#define BWT_SAMPLE ((size_t)1 << 20)
#define BWT_GROW_B 0.055 /* sample to block: BWT output grows as size^(1 - g), g = BWT_GROW_B for text, BWT_GROW_N for other data (more data, better models) */
#ifndef BWT_GROW_N
#define BWT_GROW_N 0.02
#endif
#define BWT_GROW_L 0.03 /* LZ output grows as size^(1 - BWT_GROW_L) */
#ifndef BWT_SCREEN
#define BWT_SCREEN 0.03 /* sample estimate: LZ when BWT costs this fraction of the LZ size more */
#endif
#ifndef BWT_BAND
#define BWT_BAND 0.12   /* whole-block estimate: code LZ in full when the costs are this fraction apart (blocks up to BWT_BAND_MAX) */
#endif
#define BWT_BAND_MAX ((size_t)16 << 20)
#define BWT_BAND_BIG 0.03 /* the same for larger blocks, where the full LZ costs more */
#ifndef BWT_BAND_BWT
#define BWT_BAND_BWT 0.04 /* the band on BWT's side: a full LZ there is lost work */
#endif
#define LZ_QUICK_SCALE 0.985 /* quick LZ pass on a sample: its size times this estimates the full encoder's */
/* typed records are tried in full when their estimated size is below this multiple of the generic coder's on a slice */
#ifndef REC_TRIAL_RATIO
#define REC_TRIAL_RATIO 1.05
#endif
#ifndef REC_SURE_RATIO
#define REC_SURE_RATIO 0.9
#endif

/* a numeric region is tried in full when its coding of a slice is below this multiple of the generic coder's on the same slice */
#ifndef NUM_TRIAL_RATIO
#define NUM_TRIAL_RATIO 1.05
#endif
#ifndef NUM_REPR_RATIO
#define NUM_REPR_RATIO 1.10 /* the numeric coding of the whole region may cost this much more per byte than of the slice */
#endif
#ifndef NUM_SURE_RATIO
#define NUM_SURE_RATIO 0.95
#endif

/* An LZ coding of a block: coded bytes and token counts (scaled from the sample when estimated). */
typedef struct { double out, lit, mat; } lz_est;

#ifdef BWT_TRACE
#ifdef BWT_DECIDE
#define TRACE(...) (fprintf(stderr, __VA_ARGS__), exit(0))
#else
#define TRACE(...) fprintf(stderr, __VA_ARGS__)
#endif
#else
#define TRACE(...) ((void)0)
#endif
static double t_lz(size_t n, const lz_est *e, int wrt) { return (double)n * (T_LZ_N + (wrt ? T_LZ_WRT : 0.0)) + T_LZ_OUT * e->out + T_LZ_LIT * e->lit + T_LZ_MAT * e->mat; }
static double t_bwt(size_t n, double out) { return (double)n * (T_BWT_N + (n >= BWT_BIG ? T_BWT_BIG : 0.0)) + T_BWT_OUT * out; }
static double cost(double bytes, double secs, double lam) { return bytes + lam * secs; }

/* A block's coding: type 0 LZ (buf NULL: not coded yet) or 1 BWT; tl, tb: modelled decode seconds as LZ and as
 * BWT; save: bytes BWT saves over LZ (estimated unless LZ was coded). */
typedef struct { int type; uint8_t *buf; size_t len; double tl, tb, save; } blk_out;

/* Choose LZ or BWT for the block in[0..n). lin[0..ln) is the data LZ would code (in itself, or the transformed
 * data when wrt is set); text: the word transform applies to the input. Fills o. Returns -1 when out of memory. */
static int choose_block(const uint8_t *in, size_t n, const uint8_t *lin, size_t ln, int wrt, int text, const hz_params *p, blk_out *o) {
    memset(o, 0, sizeof *o);
    const double lam = text ? BWT_LAMBDA_TEXT : BWT_LAMBDA;
    if (n < 4096) return 0;
    size_t sn = n < 2 * BWT_SAMPLE ? n : BWT_SAMPLE, so = (n - sn) / 2; /* a sample from the middle */
    size_t lsn = ln < 2 * BWT_SAMPLE ? ln : BWT_SAMPLE, lso = (ln - lsn) / 2;
    uint8_t *lb = NULL, *bb = NULL; size_t ls, bs, lits, mats;
    /* a sample smaller than the block (its LZ stream is never kept) is priced with a quick pass (no per-file tune or
     * literal menu, tree depth 32), scaled by the average shortfall of that pass against the full encoder */
    hz_params q = *p;
    if (lsn < ln) { q.tune = 0; q.chain_depth = 32; q.no_litctx = 1; }
    if (lz_compress(lin + lso, lsn, &q, &lb, &ls) < 0) return -1;
    lz_last_counts(&lits, &mats);
    if (lsn < ln) ls = (size_t)((double)ls * LZ_QUICK_SCALE);
    if (bwt_encode_block(in + so, sn, &bb, &bs) < 0) { free(lb); return -1; }
    int lexact = lsn == ln;
    double f = pow((double)ln / (double)lsn, 1.0 - BWT_GROW_L);
    lz_est le = { (double)ls * f, (double)lits * f, (double)mats * f };
    size_t bn = bs; int act = 0; /* trace: 1 whole block through BWT, 2 through LZ */
    double best = (double)bs * pow((double)n / (double)sn, 1.0 - (text ? BWT_GROW_B : BWT_GROW_N)), bfin = best; /* BWT size: estimated until the whole block is coded */
    if (sn < n) {
        if (cost(best, t_bwt(n, best), lam) > cost(le.out, t_lz(n, &le, wrt), lam) + BWT_SCREEN * le.out) goto lz; /* clearly LZ on the sample */
        free(bb); bb = NULL; act |= 1;
        if (bwt_encode_block(in, n, &bb, &bn) < 0) { free(lb); return -1; }
        bfin = (double)bn;
        if (!lexact) { /* the sample's bias, as BWT saw it, applies to LZ too */
            double g = bfin / best;
            le.out *= g; le.lit *= g; le.mat *= g;
        }
    }
    if (!lexact) { /* close: code LZ in full and compare exactly (it is the output when it wins, so the band is wider on its side) */
        double d = cost(bfin, t_bwt(n, bfin), lam) - cost(le.out, t_lz(n, &le, wrt), lam); /* > 0: LZ ahead */
        if (d > 0 ? d < (ln > BWT_BAND_MAX ? BWT_BAND_BIG : BWT_BAND) * le.out : -d < BWT_BAND_BWT * le.out) {
            free(lb); lb = NULL;
            if (lz_compress(lin, ln, p, &lb, &ls) < 0) { free(bb); return -1; }
            lz_last_counts(&lits, &mats); act |= 2;
            le.out = (double)ls; le.lit = (double)lits; le.mat = (double)mats; lexact = 1;
        }
    }
    o->tl = t_lz(n, &le, wrt); o->tb = t_bwt(n, bfin); o->save = le.out - bfin;
    if (cost(bfin, o->tb, lam) < cost(le.out, o->tl, lam)) {
        TRACE("BLK n=%zu ln=%zu BWT lest=%.0f%s bn=%zu dt=%.3f act=%d\n", n, ln, le.out, lexact ? "" : "~", bn, o->tb - o->tl, act);
        free(lb);
        o->type = 1; o->buf = bb; o->len = bn;
        return 0;
    }
lz:
    o->tl = t_lz(n, &le, wrt); o->tb = t_bwt(n, bfin); o->save = le.out - bfin;
    TRACE("BLK n=%zu ln=%zu LZ lest=%.0f%s bn=%.0f dt=%.3f act=%d\n", n, ln, le.out, lexact ? "" : "~", bfin, o->tb - o->tl, act);
    free(bb);
    if (lexact) { o->buf = lb; o->len = ls; } else free(lb);
    return 0;
}

static int read_all(FILE *f, uint8_t **buf, size_t *len) {
    size_t cap = (size_t)1 << 20, n = 0;
    uint8_t *b = (uint8_t *)malloc(cap);
    if (!b) return -1;
    for (;;) {
        if (n == cap) {
            if (cap > SIZE_MAX / 2) { free(b); return -1; }
            uint8_t *nb = (uint8_t *)realloc(b, cap * 2);
            if (!nb) { free(b); return -1; }
            b = nb; cap *= 2;
        }
        size_t r = fread(b + n, 1, cap - n, f);
        n += r;
        if (r == 0) {
            if (ferror(f)) { free(b); return -1; }
            break;
        }
    }
    *buf = b; *len = n;
    return 0;
}

static int write_all(const void *p, size_t n) {
    return n == 0 || fwrite(p, 1, n, stdout) == n ? 0 : -1;
}

/* A container is what follows the 15-byte header: u32 LE filter side length and the side, u32 LE word-transform side
 * length and its bytes, then (for a non-empty input) a mode byte and the body. Mode 2 (typed records, rec.h) has empty
 * sides and the body u32 LE payload length, the payload, and the container of the rest buffer (nothing when it is empty;
 * the rest container is never mode 2 itself). Returns 0 and a malloc'ed container, or -1 (out of memory). */
static int compress_container(uint8_t *in, size_t n, int allow_rec, uint8_t **cout, size_t *coutn);

static void put32(uint8_t *p, size_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static int compress_plain(uint8_t *in, size_t n, uint8_t **cout, size_t *coutn) {
    hz_params p = hz_params_default();
    p.tune = 1; /* per-file model tuning (lc/lp/pb and adaptation ladders) */
    uint8_t *side, *body, *tb = NULL, *wside = NULL; size_t sn, bn, tn = 0, wsn = 0;
    /* the word transform runs first: a single block competes against the LZ coding of the transformed data, and the
     * block chooser prices decode time by whether the transform applies (text) */
    if (wrt_encode(in, n, &tb, &tn, &wside, &wsn) < 0) return -1;
    uint8_t *lzin = in; size_t lzn = n; /* the word transform leaves in untouched; the filters rewrite lzin in place */
    if (filter_encode(lzin, lzn, &side, &sn) < 0) return -1;
    /* blocks: LZ or BWT each; when none is BWT, the whole input is one LZ stream (mode 0) */
    size_t nb = lzn ? (lzn + BWT_MAX_BLOCK - 1) / BWT_MAX_BLOCK : 0, anybwt = 0;
    blk_out *bo = (blk_out *)calloc(nb ? nb : 1, sizeof *bo);
    if (!bo) return -1;
    uint8_t *tside = NULL; size_t tsn = 0; /* a single block competes against the LZ coding of the transformed data */
    if (nb == 1 && tb && filter_encode(tb, tn, &tside, &tsn) < 0) return -1;
    for (size_t b = 0; b < nb; b++) {
        size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
        int r = nb == 1 && tb ? choose_block(lzin, m, tb, tn, 1, 1, &p, &bo[b]) : choose_block(lzin + off, m, lzin + off, m, 0, tb != NULL, &p, &bo[b]);
        if (r < 0) return -1;
    }
    for (;;) { /* a file of several blocks keeps its modelled decode speed above BWT_FLOOR */
        double tt = 0; size_t w = nb, bad = 0;
        for (size_t b = 0; nb > 1 && b < nb; b++) tt += bo[b].type ? bo[b].tb : bo[b].tl;
        if (nb < 2 || (double)lzn / tt >= BWT_FLOOR) break;
        for (size_t b = 0; b < nb; b++) /* the BWT block saving the fewest bytes per extra second */
            if (bo[b].type == 1 && bo[b].tb > bo[b].tl && (w == nb || bo[b].save * (bo[w].tb - bo[w].tl) < bo[w].save * (bo[b].tb - bo[b].tl))) w = b;
        if (w == nb) { bad = 1; }
        else { free(bo[w].buf); bo[w].buf = NULL; bo[w].len = 0; bo[w].type = 0; }
        if (bad) break;
    }
    for (size_t b = 0; b < nb; b++) anybwt |= bo[b].type == 1;
    if (tb && nb == 1) {
        if (!anybwt) { free(side); side = tside; lzin = tb; lzn = tn; } /* LZ of the transformed data, filtered */
        else { free(tb); free(wside); free(tside); tb = NULL; wside = NULL; tn = 0; wsn = 0; }
        sn = !anybwt ? tsn : sn;
    } else if (tb && !anybwt) { /* all LZ: code the word-transformed data instead, as one LZ stream */
        for (size_t b = 0; b < nb; b++) { free(bo[b].buf); bo[b].buf = NULL; }
        free(side);
        lzin = tb; lzn = tn; nb = 0;
        if (filter_encode(lzin, lzn, &side, &sn) < 0) return -1;
    } else if (tb) { /* a BWT block: drop the transform */
        free(tb); free(wside); tb = NULL; wside = NULL; tn = 0; wsn = 0;
    }
    uint8_t mode = anybwt ? 1 : 0;
    if (!anybwt) {
        if (nb == 1 && bo[0].buf) { body = bo[0].buf; bn = bo[0].len; bo[0].buf = NULL; }
        else if (lz_compress(lzin, lzn, &p, &body, &bn) < 0) return -1;
        for (size_t b = 0; b < nb; b++) free(bo[b].buf);
    } else {
        bn = 0;
        for (size_t b = 0; b < nb; b++) {
            size_t off = b * BWT_MAX_BLOCK, m = lzn - off < BWT_MAX_BLOCK ? lzn - off : BWT_MAX_BLOCK;
            if (!bo[b].buf && lz_compress(lzin + off, m, &p, &bo[b].buf, &bo[b].len) < 0) return -1;
            if (bo[b].len > 0xFFFFFFFFu) { fprintf(stderr, "hz: block too large\n"); return -1; }
            bn += 5 + bo[b].len;
        }
        body = (uint8_t *)malloc(bn ? bn : 1);
        if (!body) return -1;
        for (size_t b = 0, o = 0; b < nb; b++) {
            body[o] = (uint8_t)bo[b].type;
            put32(body + o + 1, bo[b].len);
            memcpy(body + o + 5, bo[b].buf, bo[b].len);
            o += 5 + bo[b].len;
            free(bo[b].buf);
        }
    }
    free(bo);
    size_t cn = 4 + sn + 4 + wsn + (lzn ? 1 : 0) + bn;
    uint8_t *c = (uint8_t *)malloc(cn);
    if (!c) return -1;
    size_t o = 0;
    put32(c, sn); o = 4; if (sn) memcpy(c + o, side, sn);
    o += sn;
    put32(c + o, wsn); o += 4; if (wsn) memcpy(c + o, wside, wsn); o += wsn;
    if (lzn) c[o++] = mode;
    if (bn) memcpy(c + o, body, bn);
    free(tb); free(wside); free(side); free(body);
    *cout = c; *coutn = cn;
    return 0;
}

/* The numeric-array coding of in[0..n) (num.h) as a mode 4 container, or *nc NULL when there is none or it does not look better than
 * the generic coder on a slice. *sure: so clearly better that the generic coder is not run on the whole input. */
static int try_num(uint8_t *in, size_t n, uint8_t **nc, size_t *ncn, int *sure) {
    num_plan *np = NULL;
    int r = num_plan_make(in, n, &np);
    if (r < 0) return -1;
    if (r == 0) return 0;
    size_t sl = 0, nbytes = 0;
    if (num_plan_wants_trial(np)) {
        size_t so, ls = 0;
        nbytes = num_plan_slice_bytes(np, in);
        num_plan_trial(np, &so, &sl);
        uint8_t *sc = (uint8_t *)malloc(sl), *sb = NULL;
        if (sc) { memcpy(sc, in + so, sl); if (compress_container(sc, sl, 0, &sb, &ls) < 0) ls = 0; free(sb); free(sc); }
        if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: numeric slice %zu bytes, generic on the slice %zu\n", nbytes, ls);
        if (!nbytes || !ls || (double)nbytes > NUM_TRIAL_RATIO * (double)ls) { num_plan_free(np); return 0; }
        *sure = (double)nbytes < NUM_SURE_RATIO * (double)ls;
    }
    uint8_t *pay, *rest; size_t pn, rn;
    int er = num_plan_encode(np, in, n, &pay, &pn, &rest, &rn);
    num_plan_free(np);
    if (er < 0) { *sure = 0; return 0; } /* out of memory for the numeric path: the generic path may still fit */
    /* the slice must stand for the whole region: when the region codes much worse per byte than the slice did, the generic coder runs too */
    if (*sure && (double)pn / (double)(n - rn) > NUM_REPR_RATIO * (double)nbytes / (double)sl) *sure = 0;
    uint8_t *ic = NULL; size_t icn = 0;
    if (rn && compress_container(rest, rn, 0, &ic, &icn) < 0) return -1;
    size_t cn = 4 + 4 + 1 + 4 + pn + icn;
    uint8_t *c = (uint8_t *)malloc(cn);
    if (!c) return -1;
    memset(c, 0, 8); c[8] = 4; put32(c + 9, pn);
    memcpy(c + 13, pay, pn); if (icn) memcpy(c + 13 + pn, ic, icn);
    free(ic); free(pay); free(rest);
    *nc = c; *ncn = cn;
    return 0;
}

static int compress_container(uint8_t *in, size_t n, int allow_rec, uint8_t **cout, size_t *coutn) {
    uint8_t *rc = NULL; size_t rcn = 0; int sure = 0;
    if (allow_rec && n) { /* typed-record trial on the untouched input; the generic path below rewrites it */
        uint8_t *pay, *rest; size_t pn, rn;
        rec_plan *rp = NULL;
        int r = rec_plan_make(in, n, &rp);
        if (r < 0) return -1;
        if (r == 1) { /* does the typed coding look better than the generic coder on a slice of the records? */
            size_t so, sl, ls = 0;
            rec_plan_trial(rp, &so, &sl);
            uint8_t *sc = (uint8_t *)malloc(sl), *sb = NULL; /* the generic coder, filters included, on a copy of the slice */
            if (sc) { memcpy(sc, in + so, sl); if (compress_container(sc, sl, 0, &sb, &ls) < 0) ls = 0; free(sb); free(sc); }
            double lbpb = ls == 0 ? 0 : 8.0 * (double)ls / (double)sl;
            if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: records plan %.3f bpb, generic on a slice %.3f bpb\n", rec_plan_bpb(rp), lbpb);
            if (lbpb == 0 || rec_plan_bpb(rp) > REC_TRIAL_RATIO * lbpb) { rec_plan_free(rp); rp = NULL; r = 0; }
            else sure = rec_plan_bpb(rp) < REC_SURE_RATIO * lbpb; /* so clearly better that the generic coder is not run on the whole input */
        }
        if (r == 1) {
            int er = rec_plan_encode(rp, in, n, &pay, &pn, &rest, &rn);
            rec_plan_free(rp);
            if (er < 0) r = 0; /* out of memory for the typed path: the generic path may still fit */
        }
        if (r == 1) {
            uint8_t *ic = NULL; size_t icn = 0;
            if (rn && compress_container(rest, rn, 0, &ic, &icn) < 0) return -1;
            rcn = 4 + 4 + 1 + 4 + pn + icn;
            rc = (uint8_t *)malloc(rcn);
            if (!rc) return -1;
            memset(rc, 0, 8); rc[8] = 2; put32(rc + 9, pn);
            memcpy(rc + 13, pay, pn); if (icn) memcpy(rc + 13 + pn, ic, icn);
            free(ic); free(pay); free(rest);
        }
    }
    if (allow_rec && n >= 131072 && !(rc && sure)) { /* a numeric array (images, floats), mode 4: kept when smaller than the typed records */
        uint8_t *nc = NULL; size_t ncn = 0; int nsure = 0;
        if (try_num(in, n, &nc, &ncn, &nsure) < 0) { free(rc); return -1; }
        if (nc && (!rc || ncn < rcn)) { free(rc); rc = nc; rcn = ncn; sure = nsure; }
        else free(nc);
    }
    if (rc && sure) { *cout = rc; *coutn = rcn; return 0; }
    uint8_t *pc = NULL; size_t pcn = 0;
#ifdef HZ_REC_DEBUG
    if (getenv("HZ_NOPLAIN")) { *cout = rc ? rc : (uint8_t *)calloc(1, 1); *coutn = rc ? rcn : 0; return 0; }
#endif
    if (compress_plain(in, n, &pc, &pcn) < 0) { free(rc); return -1; }
    if (rc && rcn < pcn) { free(pc); *cout = rc; *coutn = rcn; }
    else { free(rc); *cout = pc; *coutn = pcn; }
    if (getenv("HZ_DEBUG")) fprintf(stderr, "hz: plain %zu, records %zu\n", pcn, rcn);
    return 0;
}

static int do_compress(void) {
    uint8_t *in; size_t n;
    if (read_all(stdin, &in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n >= 0xFFFFFFF0u) { fprintf(stderr, "hz: input too large (limit is just under 4 GiB)\n"); return 1; } /* lz_compress match positions are 32-bit */
    uint32_t crc = hz_crc32c(in, n); /* of the original data: the transforms rewrite the data */
    uint8_t *c; size_t cn;
    if (compress_container(in, n, 1, &c, &cn) < 0) { fprintf(stderr, "hz: out of memory\n"); return 1; }
    uint8_t hdr[HZ_HEADER_SIZE] = { HZ_MAGIC0, HZ_MAGIC1, HZ_VERSION };
    for (int i = 0; i < 8; i++) hdr[3 + i] = (uint8_t)((uint64_t)n >> (8 * i));
    for (int i = 0; i < 4; i++) hdr[11 + i] = (uint8_t)(crc >> (8 * i));
    if (write_all(hdr, sizeof hdr) < 0 || write_all(c, cn) < 0 || fflush(stdout) != 0) {
        fprintf(stderr, "hz: write error\n"); return 1;
    }
    free(c); free(in);
    return 0;
}

static int decode_container(const uint8_t *in, size_t n, uint8_t *out, size_t size, int depth);

static int decode_body(const uint8_t *in, size_t in_n, unsigned mode, uint8_t *out, size_t n, const hz_params *p) {
    if (mode == 0) return lz_decompress(in, in_n, out, n, p);
    if (mode != 1) return -1;
    size_t ip = 0;
    for (size_t off = 0; off < n; off += BWT_MAX_BLOCK) {
        size_t m = n - off < BWT_MAX_BLOCK ? n - off : BWT_MAX_BLOCK;
        if (in_n - ip < 5) return -1;
        unsigned type = in[ip];
        size_t len = 0;
        for (int i = 0; i < 4; i++) len |= (size_t)in[ip + 1 + i] << (8 * i);
        ip += 5;
        if (len > in_n - ip) return -1;
        if (type == 0) { if (lz_decompress(in + ip, len, out + off, m, p) < 0) return -1; }
        else if (type == 1) { if (bwt_decode_block(in + ip, len, out + off, m) < 0) return -1; }
        else return -1;
        ip += len;
    }
    return ip == in_n ? 0 : -1;
}

/* Modes 2 and 4: u32 LE payload length, the payload, then the container of the rest buffer (none when that is empty). */
static int decode_recs(const uint8_t *in, size_t in_n, uint8_t *out, size_t n, int depth, int numeric) {
    if (depth > 0 || in_n < 4) return -1;
    size_t pn = 0;
    for (int i = 0; i < 4; i++) pn |= (size_t)in[i] << (8 * i);
    if (pn > in_n - 4) return -1;
    const uint8_t *pay = in + 4, *ic = pay + pn;
    size_t icn = in_n - 4 - pn, rn = numeric ? num_rest_size(pay, pn, n) : rec_rest_size(pay, pn, n);
    if (rn == (size_t)-1 || rn > n || (rn == 0) != (icn == 0)) return -1;
    uint8_t *rest = (uint8_t *)malloc(rn ? rn : 1);
    if (!rest) return -1;
    int rc = -1;
    if (rn == 0 || decode_container(ic, icn, rest, rn, depth + 1) == 0) rc = numeric ? num_decode(pay, pn, rest, rn, out, n) : rec_decode(pay, pn, rest, rn, out, n);
    free(rest);
    return rc;
}

/* Decodes a container (see compress_container) of an input of `size` bytes (size >= 1) into out. */
static int decode_container(const uint8_t *in, size_t n, uint8_t *out, size_t size, int depth) {
    hz_params p = hz_params_default();
    if (n < 4) return -1;
    size_t sn = 0;
    for (int i = 0; i < 4; i++) sn |= (size_t)in[i] << (8 * i);
    size_t used = 4;
    if (sn > n - used) return -1;
    const uint8_t *side = in + used;
    used += sn;
    if (n - used < 4) return -1;
    size_t wsn = 0;
    for (int i = 0; i < 4; i++) wsn |= (size_t)in[used + i] << (8 * i);
    used += 4;
    if (wsn > n - used) return -1;
    const uint8_t *wside = in + used;
    used += wsn;
    if (used >= n) return -1;
    if (in[used] == 2 || in[used] == 4) { /* typed records, numeric array: no filters, no word transform */
        if (sn || wsn) return -1;
        return decode_recs(in + used + 1, n - used - 1, out, size, depth, in[used] == 4);
    }
    if (wsn == 0) return decode_body(in + used + 1, n - used - 1, in[used], out, size, &p) < 0 || filter_decode(out, size, side, sn) < 0 ? -1 : 0;
    size_t tn = wrt_side_tlen(wside, wsn);
    uint8_t *tb = tn >= 1 && tn <= size + size / 4 + 4096 ? (uint8_t *)malloc(tn) : NULL; /* the encoder never expands by more */
    if (!tb) return -1;
    int rc = decode_body(in + used + 1, n - used - 1, in[used], tb, tn, &p) < 0 || filter_decode(tb, tn, side, sn) < 0 || wrt_decode(tb, tn, wside, wsn, out, size) < 0 ? -1 : 0;
    free(tb);
    return rc;
}

static int do_decompress(void) {
    uint8_t *in; size_t n;
    if (read_all(stdin, &in, &n) < 0) { fprintf(stderr, "hz: failed to read input\n"); return 1; }
    if (n < HZ_HEADER_SIZE || in[0] != HZ_MAGIC0 || in[1] != HZ_MAGIC1) {
        fprintf(stderr, "hz: not a hz stream (bad magic or truncated header)\n"); return 1;
    }
    if (in[2] != HZ_VERSION) { fprintf(stderr, "hz: unsupported version %u\n", in[2]); return 1; }
    uint32_t want = 0;
    for (int i = 0; i < 4; i++) want |= (uint32_t)in[11 + i] << (8 * i);
    uint64_t size = 0;
    for (int i = 0; i < 8; i++) size |= (uint64_t)in[3 + i] << (8 * i);
    if (size > (uint64_t)SIZE_MAX / 2) { fprintf(stderr, "hz: declared size too large\n"); return 1; }
    if (size == 0) {
        if (n != HZ_HEADER_SIZE + 8) { fprintf(stderr, "hz: trailing data after empty stream\n"); return 1; }
        if (in[HZ_HEADER_SIZE] | in[HZ_HEADER_SIZE + 1] | in[HZ_HEADER_SIZE + 2] | in[HZ_HEADER_SIZE + 3] | in[HZ_HEADER_SIZE + 4] | in[HZ_HEADER_SIZE + 5] | in[HZ_HEADER_SIZE + 6] | in[HZ_HEADER_SIZE + 7]) { fprintf(stderr, "hz: corrupt empty stream\n"); return 1; }
        if (want != hz_crc32c(NULL, 0)) { fprintf(stderr, "hz: checksum mismatch\n"); return 1; }
        free(in);
        return fflush(stdout) != 0;
    }
    uint8_t *out = (uint8_t *)malloc((size_t)size);
    if (!out) { fprintf(stderr, "hz: cannot allocate %llu bytes\n", (unsigned long long)size); return 1; }
    if (decode_container(in + HZ_HEADER_SIZE, n - HZ_HEADER_SIZE, out, (size_t)size, 0) < 0) {
        fprintf(stderr, "hz: corrupt or truncated stream\n"); return 1;
    }
    if (hz_crc32c(out, (size_t)size) != want) { fprintf(stderr, "hz: checksum mismatch (data corrupt)\n"); return 1; }
    if (write_all(out, (size_t)size) < 0 || fflush(stdout) != 0) { fprintf(stderr, "hz: write error\n"); return 1; }
    free(out); free(in);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "c") == 0) return do_compress();
    if (argc == 2 && strcmp(argv[1], "d") == 0) return do_decompress();
    fprintf(stderr, "usage: hz c|d  (stdin -> stdout)\n");
    return 2;
}
