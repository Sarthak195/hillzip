/* fse.h: shared FSE (tANS) code for the sequences section: value codes, table contexts, decode/encode tables.
 *
 * Four FSE streams share one backward bitstream: literal length (ll), match length (ml), offset (of) and the
 * low LOWB bits of far offsets (lo). Each stream has several tables chosen by a context known to the decoder
 * before it decodes that symbol; all tables of a stream share one table log, so a state stays valid across
 * table switches. */
#ifndef FSE_H
#define FSE_H
#include <stdint.h>

#define FSE_MINLOG 5
#ifndef FSE_MAXLOG
#define FSE_MAXLOG 8 /* smaller tables build and look up faster; the size cost over 11 is about 0.03% */
#endif
#define FSE_MAXSTATE ((1u << FSE_MAXLOG) - 1)
#ifndef CAP_LL
#define CAP_LL 7 /* ll and ml tables are the cheapest to shrink: +13 KB on Silesia for 7 instead of 8 */
#endif
#ifndef CAP_ML
#define CAP_ML 7
#endif
#ifndef CAP_OF
#define CAP_OF FSE_MAXLOG
#endif
#ifndef CAP_LO
#define CAP_LO FSE_MAXLOG
#endif
/* largest table log of stream k (ll, ml, of, lo) */
static inline int fse_cap(int k) { return k == 0 ? CAP_LL : k == 1 ? CAP_ML : k == 2 ? CAP_OF : CAP_LO; }

/* Offset value code: v < 16 is its own code; larger v keeps OF_MB mantissa bits in the symbol. */
#define OF_MB 1
#define OF_ALPHA (16 + (23 << OF_MB))
#define LOWB 3
#define LO_ALPHA (1 << LOWB)
#define FSE_MAXALPHA OF_ALPHA
#define NS 4 /* streams */
static inline uint32_t of_code(uint32_t v) {
    if (v < 16) return v;
    uint32_t e = 31u - (uint32_t)__builtin_clz(v);
    return 16u + ((e - 4u) << OF_MB) + ((v >> (e - OF_MB)) & ((1u << OF_MB) - 1u));
}
static inline uint32_t of_xbits(uint32_t c) { return c < 16 ? 0 : ((c - 16u) >> OF_MB) + 4u - OF_MB; }
static inline uint32_t of_base(uint32_t c) {
    if (c < 16) return c;
    uint32_t e = ((c - 16u) >> OF_MB) + 4u, m = (c - 16u) & ((1u << OF_MB) - 1u);
    return (1u << e) + (m << (e - OF_MB));
}
/* Offsets >= 16 split into a coded high part (>= 16) and LOWB low bits. Aligned or strided data makes the low
 * bits skewed; for other data they are uniform and cost the same as raw bits. */
static inline uint32_t of_hi(uint32_t ofv, uint32_t *low) {
    if (ofv < 16) { *low = 0; return ofv; }
    uint32_t z = ofv - 16;
    *low = z & (LO_ALPHA - 1);
    return 16 + (z >> LOWB);
}
static inline uint32_t of_join(uint32_t hi, uint32_t low) { return hi < 16 ? hi : 16 + (((hi - 16) << LOWB) | low); }

/* Contexts. Arguments are the value-code bases (the decoder has them before reading any bit of the field).
 * plb/pmb: previous sequence's literal / match length base. llb/mlb: this sequence's. */
#define NLC 4
#define NMC 6
#define NOC 8
#define NLO 1
static inline uint32_t ll_ctx(uint32_t plb, uint32_t pmb) { return (plb ? 1u : 0u) + (pmb < 8 ? 0u : 2u); }
static inline uint32_t ml_ctx(uint32_t llb) { return llb < 3 ? llb : llb < 6 ? 3u : llb < 16 ? 4u : 5u; }
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb) { return (mlb < 2 ? mlb : mlb < 4 ? 2u : 3u) + (llb ? 4u : 0u); }
#define T_ML NLC
#define T_OF (NLC + NMC)
#define T_LO (T_OF + NOC)
#define NTAB (T_LO + NLO)
static inline int fse_stream(int t) { return t < T_ML ? 0 : t < T_OF ? 1 : t < T_LO ? 2 : 3; }
static inline int fse_first(int k) { return k == 0 ? 0 : k == 1 ? T_ML : k == 2 ? T_OF : T_LO; }
static inline int fse_end(int k) { return k == 0 ? T_ML : k == 1 ? T_OF : k == 2 ? T_LO : NTAB; }

/* Decode entry: the symbol's value base and extra bit count are folded in, so a lookup yields the field directly. */
typedef struct { uint32_t vbase; uint8_t xbits, nb; uint16_t nstate; } fd_t;
/* Encode tables (tlog >= 1). */
typedef struct { uint16_t st[1 << FSE_MAXLOG]; int32_t dnb[FSE_MAXALPHA], dfs[FSE_MAXALPHA]; } fct_t;

/* norm[] sums to 1 << tlog; every used symbol has norm >= 1. map: 0 length code, 1 offset code, 2 plain value. */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int map, fd_t *dt);
void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct);

/* Resets the cross-block table state of the sequences encoder (call once per stream). */
void seqs_reset(void);
#endif
