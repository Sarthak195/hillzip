/* fse.h: shared FSE (tANS) code for the sequences section: offset codes, contexts, decode/encode tables. */
#ifndef FSE_H
#define FSE_H
#include <stdint.h>

#define FSE_MINLOG 5
#define FSE_MAXLOG 11

/* Offset value code: v < 16 is its own code; larger v keeps OF_MB mantissa bits in the symbol. */
#define OF_MB 1
#define OF_ALPHA (16 + (23 << OF_MB))
#define FSE_MAXALPHA OF_ALPHA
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
#define NOC 4
#define NTAB (2 + NOC)
static inline uint32_t of_ctx(uint32_t mlbase) { return mlbase < 2 ? mlbase : mlbase < 4 ? 2u : 3u; }

/* Decode entry: the symbol's value base and extra bit count are folded in, so a lookup yields the field directly. */
typedef struct { uint32_t vbase; uint8_t xbits, nb; uint16_t nstate; } fd_t;
/* Encode tables (tlog >= 1). */
typedef struct { uint16_t st[1 << FSE_MAXLOG]; int32_t dnb[FSE_MAXALPHA], dfs[FSE_MAXALPHA]; } fct_t;

/* norm[] sums to 1 << tlog; every used symbol has norm >= 1. isof selects the offset code mapping. */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int isof, fd_t *dt);
void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct);

/* Resets the cross-block table state of the sequences encoder (call once per stream). */
void seqs_reset(void);
#endif
