/* bwt.h: Burrows-Wheeler block coder for text-like data (SA-IS suffix sorting, direct adaptive coding of the BWT output). */
#ifndef HZ_BWT_H
#define HZ_BWT_H
#include <stddef.h>
#include <stdint.h>

#define BWT_MAX_BLOCK ((size_t)1 << 26) /* largest block, 64 MiB */

/* Encode in[0..n) (1 <= n <= BWT_MAX_BLOCK) as one self-contained block payload in a freshly
 * malloc'ed buffer. Returns 0, or -1 when out of memory. */
int bwt_encode_block(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n);

/* The same, coding the transform once and its output with up to two coders: out with the base coder, out2 with the
 * strong one (slower to decode, smaller); either pointer pair may be NULL to skip that coder, and when both are given
 * and want2 is not NULL, the strong coder runs only if want2(base coding's size, ctx) says so (else *out2 stays NULL).
 * Returns 0, or -1 when out of memory (then neither output is set). */
int bwt_encode_block2(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **out2, size_t *out2_n,
                      int (*want2)(size_t base_n, void *ctx), void *ctx);

/* Decode a block payload of in_n bytes into out[0..n). Returns 0, or -1 on malformed input.
 * Never reads or writes outside its buffers, whatever the payload holds. */
int bwt_decode_block(const uint8_t *in, size_t in_n, uint8_t *out, size_t n);

#endif
