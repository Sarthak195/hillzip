/* filter.h: reversible, length-preserving pre-filters applied per block before the LZ coder. */
#ifndef HZ_FILTER_H
#define HZ_FILTER_H
#include <stddef.h>
#include <stdint.h>

/* Choose a filter for every block from data statistics and apply it to buf in place.
 * *side receives a malloc'ed description (NULL, 0 when no block is filtered).
 * Returns 0, or -1 when out of memory. */
int filter_encode(uint8_t *buf, size_t n, uint8_t **side, size_t *side_n);

/* Undo filter_encode in place. Returns 0, or -1 when the side description is invalid. */
int filter_decode(uint8_t *buf, size_t n, const uint8_t *side, size_t side_n);

#endif
