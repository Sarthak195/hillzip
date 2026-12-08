/* csvt.h: typed delimited text. A text of rows with one delimiter and (almost always) the same number of fields is split
 * into columns, and every column gets its own representation, each coded as separate streams by the generic coder (main.c,
 * container mode 3; the streams of byte planes go through mode 4, the static back end, when it is smaller):
 *   text   the fields, each followed by a newline;
 *   dict   the distinct fields (first appearance order) and a plane of indices (low-cardinality text, numbers too);
 *   num    integers, decimals, dates and times, numbers with a fixed prefix and suffix, as byte planes of the values
 *          (distance from the minimum, delta to the previous number, delta to an earlier column, or the difference from
 *          a product, sum or difference of two earlier columns of the row); fields that are not numbers (empty, other
 *          text) go to a class stream and a strings stream, and the number of decimals a field shows (when it differs
 *          from the column's) to a scale stream;
 *   hex    identifiers of one template of hex digits (UUIDs, hashes), packed to 4 bits a digit;
 *   a column may also be predicted from an earlier one: a field that equals the field the column showed the last time the
 *   earlier column showed the same field costs one flag, the other fields are coded in the forms above.
 * The first line (a header, or the partial first row of a slice), the bytes after the last newline, and the lines that
 * do not split into the column count (stored whole, with their position) go to stream 0 ("misc"). Lines may end with
 * CR LF (every line of the table then does), and the delimiter may be followed by a space (every delimiter then is).
 *
 * Meta layout: varint stream count, a varint raw length per stream; then a byte (delimiter index into , TAB ; |, bit 4: CR LF, bit 5: space after the delimiter), varints columns,
 * rows, exceptions, head length, tail length; then per column varint text length (the column's fields and terminators),
 * a form byte and its parameters (see csvt.c). Streams are numbered in this order: misc, then the streams of column 0, 1, ... */
#ifndef HZ_CSVT_H
#define HZ_CSVT_H
#include <stddef.h>
#include <stdint.h>

#define CSVT_MAXC 256
#define CSVT_MAXST (3 + 4 * CSVT_MAXC)

typedef struct { uint8_t *p; size_t n; int bin; } csvt_stream; /* bin: byte planes (that many, n divisible by it) of a number, index or class stream; 0: text */
typedef struct {
    uint8_t *meta; size_t meta_n; double ratio; /* estimate: typed over plain text, from the columns' samples */
    csvt_stream *st; unsigned nst;
} csvt_out;

/* Look for a typed-column coding of in[0..n). Returns 1 with the meta and the (raw) streams in *o (free with csvt_free),
 * 0 when the text is not tabular enough (or the typed coding did not reproduce it), -1 when out of memory. */
int csvt_encode(const uint8_t *in, size_t n, csvt_out *o);
void csvt_free(csvt_out *o);

/* Stream count and raw stream lengths of a meta block (rawlen has room for CSVT_MAXST). Returns 0, or -1 when malformed. */
int csvt_streams(const uint8_t *meta, size_t meta_n, unsigned *nst, size_t *rawlen);

/* Rebuilds out[0..n) from the meta and the decoded streams. Returns 0, or -1 on any malformed input (never reads or
 * writes out of bounds). */
int csvt_decode(const uint8_t *meta, size_t meta_n, const uint8_t *const *st, const size_t *stn, uint8_t *out, size_t n);

#endif
