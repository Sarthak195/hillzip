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

#endif
