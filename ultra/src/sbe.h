/* sbe.h: static planar back end. Codes one stream of symbols (an alphabet of up to SBE_MAXSYM) with a per-stream
 * static frequency table and two interleaved 64-bit rANS states (12-bit probabilities). No LZ, no adaptation: the
 * decoder is one table lookup and one multiply per symbol. A stream is self-delimiting for the decoder (it reports how
 * many bytes it used). A constant stream costs 3 bytes, and a stream whose table would not pay is stored as plain bytes
 * (alphabets of up to 256 symbols).
 *
 * Stream layout: a mode byte, then
 *   0: const    u16 LE symbol
 *   1: stored   n bytes (nsym <= 256)
 *   2: rANS     frequency table (bit-packed, byte aligned), two u64 LE states, then u32 LE words, read forward. */
#ifndef HZ_SBE_H
#define HZ_SBE_H
#include <stddef.h>
#include <stdint.h>

#define SBE_RBITS 12
#define SBE_MAXSYM 4096

/* Largest output of sbe_encode for n symbols. */
size_t sbe_bound(size_t n);

/* Encode sym[0..n), every symbol < nsym (1 <= nsym <= SBE_MAXSYM), into out (cap bytes, at least sbe_bound(n)).
 * Returns 0 and the byte count in *outn, or -1 (a symbol out of range, cap too small, out of memory). */
int sbe_encode(const uint16_t *sym, size_t n, unsigned nsym, uint8_t *out, size_t cap, size_t *outn);

/* Decode n symbols (each < nsym) from in[0..in_n) into sym; *used receives the bytes consumed. Returns 0, or -1 on
 * malformed or truncated input. Never reads or writes out of bounds. */
int sbe_decode(const uint8_t *in, size_t in_n, uint16_t *sym, size_t n, unsigned nsym, size_t *used);

/* Estimated coded size in bits of a stream of n * scale symbols whose histogram, over a sample of n symbols, is h[0..nsym)
 * (table and states included; scale 1 when h is the whole stream). */
double sbe_cost_bits(const uint32_t *h, unsigned nsym, size_t n, double scale);


/* ---- context-coded stream (sbe_mc): one stream of symbols (< nsym) whose static frequency table is chosen per symbol
 * by a context (< nctx, at most SBE_MC_MAXCTX) that the decoder derives from what it has already decoded. One 64-bit
 * rANS state, probabilities of r bits (r the same for every context, chosen by the encoder). Layout: the bit-packed
 * tables (byte aligned), a u64 LE state, then u32 LE words read forward. */
#define SBE_MC_MAXCTX 256
typedef struct { uint16_t sym, f, bias, pad; } sbe_de;
size_t sbe_mc_bound(size_t n, unsigned nsym, unsigned nctx);
int sbe_mc_encode(const uint16_t *sym, const uint8_t *ctx, size_t n, unsigned nsym, unsigned nctx, uint8_t *out, size_t cap, size_t *outn);
/* The decode table holds 4 byte entries (sym 6 bits | f 13 | bias 13) when nsym <= 64 (pk 1), else sbe_de entries (pk 0). */
typedef struct { void *de; unsigned r, pk; uint64_t x; const uint8_t *p, *end; int err; } sbe_mc;
/* Parses the tables and the initial state; returns 0 or -1 (malformed, out of memory). sbe_mc_close frees the tables. */
int sbe_mc_open(sbe_mc *d, const uint8_t *in, size_t in_n, unsigned nsym, unsigned nctx);
void sbe_mc_close(sbe_mc *d);
/* After the last symbol: 0 when the stream was consumed exactly (and nothing was read past its end), else -1; *used = bytes used. */
int sbe_mc_finish(const sbe_mc *d, const uint8_t *in, size_t *used);
static inline unsigned sbe_mc_get(sbe_mc *d, unsigned ctx) {
    size_t ix = ((size_t)ctx << d->r) + (d->x & ((1u << d->r) - 1));
    unsigned sym;
    if (d->pk) {
        uint32_t e = ((const uint32_t *)d->de)[ix];
        d->x = (uint64_t)((e >> 13) & 0x1FFF) * (d->x >> d->r) + (e & 0x1FFF);
        sym = e >> 26;
    } else {
        sbe_de e = ((const sbe_de *)d->de)[ix];
        d->x = (uint64_t)e.f * (d->x >> d->r) + e.bias;
        sym = e.sym;
    }
    if (d->x < (1ull << 31)) {
        if (d->end - d->p < 4) { d->err = 1; d->x |= 1ull << 31; }
        else { d->x = d->x << 32 | (uint32_t)d->p[0] | (uint32_t)d->p[1] << 8 | (uint32_t)d->p[2] << 16 | (uint32_t)d->p[3] << 24; d->p += 4; }
    }
    return sym;
}

#endif
