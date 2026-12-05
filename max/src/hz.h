/* hz.h: shared constants, tunable parameters and the codec entry points. */
#ifndef HZ_H
#define HZ_H
#include <stddef.h>
#include <stdint.h>

#define HZ_MAGIC0 'H'
#define HZ_MAGIC1 'Z'
#define HZ_VERSION 1
#define HZ_HEADER_SIZE 11 /* "HZ" + version byte + u64 LE original size */

/* Tunables. Fields marked FORMAT change the bitstream: the decoder uses the
 * same defaults, so they must be changed together (and HZ_VERSION bumped).
 * The rest are encoder-only search settings. */
typedef struct {
    int lc;          /* FORMAT: literal context = top lc bits of previous byte (0..8) */
    int lp;          /* FORMAT: low position bits in the literal context (0..4, lc + lp <= 8) */
    int pb;          /* FORMAT: low position bits in is-match / short-len context (0..4) */
    int chain_depth; /* max hash-chain candidates examined per position */
    int nice_len;    /* stop searching once a match this long is found */
    int lazy_max;    /* skip lazy lookahead when current match is at least this long */
    int hash_bits;   /* log2 of hash head table size (upper bound; shrunk for small inputs) */
    int window_log;  /* log2 of max match distance window (<= 26 for 64 MiB) */
} hz_params;

hz_params hz_params_default(void);

/* Compress n bytes (n may be 0) into a freshly malloc'ed raw stream (no header).
 * Returns 0 on success, -1 on failure (out of memory). */
int lz_compress(const uint8_t *in, size_t n, const hz_params *p, uint8_t **out, size_t *out_n);

/* Decode a raw stream into out[0..out_n). Returns 0 on success, -1 on any
 * malformed/truncated input. Never reads or writes outside its buffers. */
int lz_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n, const hz_params *p);

#endif
