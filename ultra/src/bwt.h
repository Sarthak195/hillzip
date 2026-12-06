/* bwt.h: Burrows-Wheeler block coder for text-like data (SA-IS suffix sorting, direct adaptive coding of the BWT output). */
#ifndef HZ_BWT_H
#define HZ_BWT_H
#include <stddef.h>
#include <stdint.h>

#define BWT_MAX_BLOCK ((size_t)1 << 26) /* largest block, 64 MiB */

/* Encode in[0..n) (1 <= n <= BWT_MAX_BLOCK) as one self-contained block payload in a freshly
 * malloc'ed buffer. Returns 0, or -1 when out of memory. */
int bwt_encode_block(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n);

/* Decode a block payload of in_n bytes into out[0..n). Returns 0, or -1 on malformed input.
 * Never reads or writes outside its buffers, whatever the payload holds. */
int bwt_decode_block(const uint8_t *in, size_t in_n, uint8_t *out, size_t n);

#endif
