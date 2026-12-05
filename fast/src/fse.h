/* fse.h: shared FSE (tANS) table code for the sequences section: normalised counts, decode/encode tables. */
#ifndef FSE_H
#define FSE_H
#include <stdint.h>

#define FSE_MINLOG 5
#define FSE_MAXLOG 11
#define FSE_MAXALPHA 40

/* Decode entry: the symbol's value base and extra bit count are folded in, so a lookup yields the field directly. */
typedef struct { uint32_t vbase; uint8_t xbits, nb; uint16_t nstate; } fd_t;
/* Encode tables (tlog >= 1). */
typedef struct { uint16_t st[1 << FSE_MAXLOG]; int32_t dnb[FSE_MAXALPHA], dfs[FSE_MAXALPHA]; int tlog; } fct_t;

/* norm[] sums to 1 << tlog; every used symbol has norm >= 1. Symbol s carries the value code vcode (see hf.h). */
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, fd_t *dt);
void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct);

/* Resets the cross-block table state of the sequences encoder (call once per stream). */
void seqs_reset(void);
#endif
