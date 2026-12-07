/* wrt.h: reversible word-level transform for text (XWRT style), applied before the filters and the LZ coder. */
#ifndef HZ_WRT_H
#define HZ_WRT_H
#include <stddef.h>
#include <stdint.h>

/* Try the transform on in[0..n). On success with a gain, *out receives a malloc'ed buffer (dictionary text
 * followed by the transformed data, *out_n bytes) and *side a malloc'ed description. When the transform does
 * not pay (or cannot be used: the input uses too many byte values), *out and *side are NULL and 0 is returned.
 * Returns -1 only when out of memory. */
int wrt_encode(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n, uint8_t **side, size_t *side_n);

/* Cheap test (one byte histogram): 0 when wrt_encode would certainly return no transform, so callers can skip keeping a copy of the input. */
int wrt_possible(const uint8_t *in, size_t n);

/* Undo: t[0..tn) is the buffer wrt_encode produced; the original on bytes are written to out.
 * Returns 0, or -1 on any malformed description or data (never reads or writes out of bounds). */
int wrt_decode(const uint8_t *t, size_t tn, const uint8_t *side, size_t side_n, uint8_t *out, size_t on);

/* Transformed length stored in a side description (0 when the description is too short). */
size_t wrt_side_tlen(const uint8_t *side, size_t side_n);

#endif
