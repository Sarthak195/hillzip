/* rec.h: typed record coder. A region of fixed-length records inside the input is split into fields (byte ranges of the
 * record); each field gets a typed operation chosen by a small DP over the columns (planes of the raw bytes, planes of the
 * delta to the previous record, a log-bucket symbol of the zigzagged delta plus raw extra bits, a dictionary of the
 * field's distinct values) and its symbol streams are coded with the static back end (sbe.h). Bytes that no typed
 * operation pays for (the prefix before the region, the tail after it, the pass-through fields of every record) are
 * returned as a separate "rest" buffer for the generic coder.
 *
 * Payload layout: varint stride L, varint phase (offset of the first record), varint M (records), varint nfields, then per
 * field a byte (op | log2(width) << 4 | big-endian << 6; ops: 0 pass-through, 1 byte planes, 2 delta planes, 3 log bucket, 4
 * dictionary), a pass-through field followed by a varint run of bytes; then the streams of the typed fields in order. rest = prefix (phase bytes), tail, then the pass-through bytes of record 0, 1, ... */
#ifndef HZ_REC_H
#define HZ_REC_H
#include <stddef.h>
#include <stdint.h>

/* Planning and coding are separate so the caller can judge the plan first. rec_plan_make looks for a region of
 * fixed-length records in in[0..n) and plans its fields: returns 1 with a plan in *out (free it with rec_plan_free), 0 when
 * the input has no usable record structure, -1 when out of memory. */
typedef struct rec_plan rec_plan;
int rec_plan_make(const uint8_t *in, size_t n, rec_plan **out);
void rec_plan_free(rec_plan *rp);

/* The planner's estimate of the coded size of the region, in bits per byte, and a slice of whole records (offset and
 * length in the input) on which the caller can try its generic coder for comparison. */
double rec_plan_bpb(const rec_plan *rp);
void rec_plan_trial(const rec_plan *rp, size_t *off, size_t *len);

/* Codes the planned region: *pay (malloc'ed, *payn bytes) and *rest (malloc'ed, *restn bytes). Returns 0, or -1 when out of memory. */
int rec_plan_encode(const rec_plan *rp, const uint8_t *in, size_t n, uint8_t **pay, size_t *payn, uint8_t **rest, size_t *restn);

/* Length of the rest buffer a payload expects for an input of n bytes ((size_t)-1 when the payload is malformed). */
size_t rec_rest_size(const uint8_t *pay, size_t payn, size_t n);

/* Rebuilds out[0..n) from the payload and the rest buffer. Returns 0, or -1 on any malformed input (never reads or writes
 * out of bounds). */
int rec_decode(const uint8_t *pay, size_t payn, const uint8_t *rest, size_t restn, uint8_t *out, size_t n);

#endif
