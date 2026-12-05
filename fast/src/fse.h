/* fse.h: shared FSE (tANS) code for the sequences section: offset codes, contexts, decode/encode tables. */
#ifndef FSE_H
#define FSE_H
#include <stdint.h>

#define FSE_MINLOG 5
#define FSE_MAXLOG 11

/* Offset value code: v < 16 is its own code; larger v keeps OF_MB mantissa bits in the symbol. */
#ifndef OF_MB
#define OF_MB 1
#endif
#define OF_ALPHA (16 + (23 << OF_MB))
#define FSE_MAXALPHA OF_ALPHA
#define NS 4 /* streams: literal length, match length, offset, offset low bits */
#ifndef LOWB
#define LOWB 3
#endif
#define LO_ALPHA (1 << LOWB)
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

/* Tables: 0 literal length, 1 match length, 2.. offsets, one per context of the match length code base. */
#ifndef CTXMODE
#define CTXMODE 2
#endif
#if CTXMODE == 0
#define NOC 1
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)llb; (void)mlb; (void)pob; return 0; }
#elif CTXMODE == 1
#define NOC 4
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)llb; (void)pob; return mlb < 2 ? mlb : mlb < 4 ? 2u : 3u; }
#elif CTXMODE == 2
#define NOC 8
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)pob; return (mlb < 2 ? mlb : mlb < 4 ? 2u : 3u) + (llb ? 4u : 0u); }
#elif CTXMODE == 3
#define NOC 6
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)llb; (void)pob; return mlb < 4 ? mlb : mlb < 8 ? 4u : 5u; }
#elif CTXMODE == 4
#define NOC 3
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)llb; (void)pob; return mlb < 1 ? 0u : mlb < 4 ? 1u : 2u; }
#elif CTXMODE == 5
#define NOC 12
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { (void)llb; return (mlb < 2 ? mlb : mlb < 4 ? 2u : 3u) + 4u * (pob < 3 ? 0u : pob < 1024 ? 1u : 2u); }
#elif CTXMODE == 6
#define NOC 24
static inline uint32_t of_ctx(uint32_t llb, uint32_t mlb, uint32_t pob) { return (mlb < 2 ? mlb : mlb < 4 ? 2u : 3u) + (llb ? 4u : 0u) + 8u * (pob < 3 ? 0u : pob < 1024 ? 1u : 2u); }
#endif
#ifndef LOCTX
#define LOCTX 0
#endif
#if LOCTX == 0
#define NLO 1
static inline uint32_t lo_ctx(uint32_t llb, uint32_t mlb, uint32_t hib) { (void)llb; (void)mlb; (void)hib; return 0; }
#elif LOCTX == 1
#define NLO 4
static inline uint32_t lo_ctx(uint32_t llb, uint32_t mlb, uint32_t hib) { (void)llb; (void)hib; return mlb < 2 ? mlb : mlb < 4 ? 2u : 3u; }
#elif LOCTX == 2
#define NLO 3
static inline uint32_t lo_ctx(uint32_t llb, uint32_t mlb, uint32_t hib) { (void)llb; (void)mlb; return hib < 64 ? 0u : hib < 2048 ? 1u : 2u; }
#elif LOCTX == 3
#define NLO 6
static inline uint32_t lo_ctx(uint32_t llb, uint32_t mlb, uint32_t hib) { (void)llb; return (mlb < 3 ? 0u : 1u) + 2u * (hib < 64 ? 0u : hib < 2048 ? 1u : 2u); }
#endif
#define NTAB (2 + NOC + NLO)
static inline int fse_stream(int t) { return t < 2 ? t : t < 2 + NOC ? 2 : 3; }
static inline int fse_first(int k) { return k < 2 ? k : k == 2 ? 2 : 2 + NOC; }
static inline int fse_end(int k) { return k < 2 ? k + 1 : k == 2 ? 2 + NOC : NTAB; }
/* Offsets >= 16 split into a coded high part (>= 16) and LOWB low bits that get their own FSE stream. */
static inline uint32_t of_hi(uint32_t ofv, uint32_t *low) {
    if (ofv < 16) { *low = 0; return ofv; }
    uint32_t z = ofv - 16;
    *low = z & (LO_ALPHA - 1);
    return 16 + (z >> LOWB);
}
static inline uint32_t of_join(uint32_t hi, uint32_t low) { return hi < 16 ? hi : 16 + (((hi - 16) << LOWB) | low); }

/* Decode entry: the symbol's value base and extra bit count are folded in, so a lookup yields the field directly. */
typedef struct { uint32_t vbase; uint8_t xbits, nb; uint16_t nstate; } fd_t;
/* Encode tables (tlog >= 1). */
typedef struct { uint16_t st[1 << FSE_MAXLOG]; int32_t dnb[FSE_MAXALPHA], dfs[FSE_MAXALPHA]; } fct_t;

/* norm[] sums to 1 << tlog; every used symbol has norm >= 1. isof selects the offset code mapping. */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int map, fd_t *dt); /* map: 0 length code, 1 offset code, 2 plain value */
void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct);

/* Resets the cross-block table state of the sequences encoder (call once per stream). */
void seqs_reset(void);
#endif
