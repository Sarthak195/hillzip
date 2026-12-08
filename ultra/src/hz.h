/* hz.h: shared constants, tunable parameters and the codec entry points. */
#ifndef HZ_H
#define HZ_H
#include <stddef.h>
#include <stdint.h>

#define HZ_MAGIC0 'H'
#define HZ_MAGIC1 'U'
#define HZ_VERSION 9
#define HZ_HEADER_SIZE 15 /* "HU" + version byte + u64 LE original size + u32 LE CRC32C of the original data; a u32 LE filter side length and the side bytes, then a u32 LE word-transform side length and its bytes (0: none), follow */

/* Tunables. Fields marked FORMAT change the bitstream: the decoder uses the
 * same defaults, so they must be changed together (and HZ_VERSION bumped).
 * The rest are encoder-only search settings. */
typedef struct {
    int lc;          /* FORMAT: literal context = top lc bits of previous byte (0..8) */
    int lp;          /* FORMAT: low position bits in the literal context (0..4, lc + lp <= 8) */
    int lit_mode;    /* FORMAT: literal context function, LC_MODE_* in litctx.h (lc/lp apply to its tables) */
    int pb;          /* FORMAT: low position bits in is-match / short-len context (0..4) */
    uint8_t sh[4];   /* FORMAT: adaptation ladder (rc_shcand index) for literals, flags, lengths, distances */
    int tune;        /* encoder: choose lc/lp/pb and the ladders per file from a sample */
    int chain_depth; /* max binary-tree nodes visited per position */
    int nice_len;    /* stop searching, and stop optimising, at a match this long */
    int hash_bits;   /* log2 of hash head table size (upper bound; shrunk for small inputs) */
    int window_log;  /* log2 of max match distance window (<= 26 for 64 MiB) */
    int no_litctx;   /* encoder: skip the literal context menu (quick trial passes) */
} hz_params;

hz_params hz_params_default(void);

/* Compress n bytes (n may be 0) into a freshly malloc'ed raw stream (no header).
 * Returns 0 on success, -1 on failure (out of memory). */
int lz_compress(const uint8_t *in, size_t n, const hz_params *p, uint8_t **out, size_t *out_n);

/* Token counts (literals, matches including repeats) of the last lz_compress, for decode-time models. */
void lz_last_counts(size_t *lits, size_t *matches);

/* Decode a raw stream into out[0..out_n). Returns 0 on success, -1 on any
 * malformed/truncated input. Never reads or writes outside its buffers. */
int lz_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n, const hz_params *p);

#endif
