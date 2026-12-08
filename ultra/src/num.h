/* num.h: numeric array coder. A region of the input that is an array of numbers is coded with predictors and
 * context-coded static tables (sbe.h) instead of the generic LZ coder:
 *   - kind 1, 16-bit images: samples (either byte order, a byte phase, signed or unsigned, constant low bits removed) in
 *     rows of w samples, predicted by the median edge detector or by a normalised-LMS predictor over the neighbours in the
 *     rows above, each residual coded as a log bucket (context: the magnitude of the neighbours' residuals, static
 *     table) plus raw bits.
 * The bytes around the region (prefix and tail) are returned as a separate "rest" buffer for the generic coder.
 *
 * Payload layout: a kind byte, then the kind's fields (see num.c). */
#ifndef HZ_NUM_H
#define HZ_NUM_H
#include <stddef.h>
#include <stdint.h>

typedef struct num_plan num_plan;

/* Looks for a numeric array in in[0..n): returns 1 with a plan in *out (free it with num_plan_free), 0 when there is none, -1
 * when out of memory. */
int num_plan_make(const uint8_t *in, size_t n, num_plan **out);
void num_plan_free(num_plan *p);

/* 1 when the caller should try its generic coder on a slice first (images: the numeric coder often wins by so much that the
 * generic coder need not run on the whole input); 0 for float arrays, where the two are close and both run on the whole. */
int num_plan_wants_trial(const num_plan *p);

/* A slice of the region (offset and length in the input) for the caller's trial of its generic coder, and the size in
 * bytes of the numeric coding of that same slice (0 on failure). */
void num_plan_trial(const num_plan *p, size_t *off, size_t *len);
size_t num_plan_slice_bytes(const num_plan *p, const uint8_t *in);

/* Codes the region: *pay (malloc'ed) and *rest (malloc'ed, prefix then tail). Returns 0, or -1 when out of memory. */
int num_plan_encode(const num_plan *p, const uint8_t *in, size_t n, uint8_t **pay, size_t *payn, uint8_t **rest, size_t *restn);

/* Length of the rest buffer a payload expects for an input of n bytes ((size_t)-1 when malformed). */
size_t num_rest_size(const uint8_t *pay, size_t payn, size_t n);

/* Rebuilds out[0..n). Returns 0, or -1 on malformed input (never reads or writes out of bounds). */
int num_decode(const uint8_t *pay, size_t payn, const uint8_t *rest, size_t restn, uint8_t *out, size_t n);

#endif
