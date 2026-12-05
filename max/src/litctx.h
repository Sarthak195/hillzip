/* litctx.h: literal context functions. A context is a[prev1] + b[prev2] + (pos & lmask) << lshift,
 * so every menu entry costs two table lookups and a shift in the decoder. The tables are built
 * from a one-byte mode number, so only that byte (plus lc/lp) travels in the stream. */
#ifndef HZ_LITCTX_H
#define HZ_LITCTX_H
#include <stdint.h>

#define LC_MODE_PLAIN 0   /* top lc bits of the previous byte (LZMA style) */
#define LC_MODE_UTF8 1    /* 48 text classes of byte -1 x bits 5-6 of byte -2 */
#define LC_MODE_HI2 2     /* top 6 bits of byte -1 x top 2 bits of byte -2 */
#define LC_MODE_MIX 3     /* top 5 bits of byte -1 x bits 5-6 of byte -2 */
#define LC_NMODES 4

typedef struct {
    uint16_t a[256];
    unsigned lmask, lshift, mode, bsh, bmask;
} litctx;

/* text class of a byte, 0..47 (a) and 0..3 (b) */
static inline unsigned lc_cls_a(unsigned c) {
    if (c < 32 || c == 127) return c == 9 ? 1 : c == 10 ? 2 : c == 13 ? 3 : 0;
    if (c == 32) return 4;
    if (c >= '0' && c <= '9') return 5;
    if (c < 127) {
        if (c >= 'a' && c <= 'z') return (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') ? 6 : 7;
        if (c >= 'A' && c <= 'Z') return (c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U') ? 8 : 9;
        /* punctuation: one class each (32 of them, 10..41) */
        return c < 48 ? c - 23 : c < 65 ? c - 33 : c < 97 ? c - 59 : c - 85;
    }
    return c < 192 ? 42 + ((c >> 5) & 1) : 44 + ((c >> 5) & 1);
}
/* Returns 0 and fills t, or -1 for an invalid mode / lc / lp. Context = a[byte -1] + ((byte -2 >> bsh) & bmask)
 * + (pos & lmask) << lshift. */
static inline int litctx_build(litctx *t, unsigned mode, unsigned lc, unsigned lp) {
    unsigned na, nb;
    if (mode >= LC_NMODES || lp > 4) return -1;
    t->bsh = 0; t->bmask = 0;
    switch (mode) {
    case LC_MODE_PLAIN: if (lc > 8) return -1; na = 1u << lc; nb = 1; break;
    case LC_MODE_UTF8: na = 48; nb = 4; t->bsh = 5; t->bmask = 3; break;
    case LC_MODE_HI2: na = 64; nb = 4; t->bsh = 6; t->bmask = 3; break;
    default: na = 32; nb = 4; t->bsh = 5; t->bmask = 3; break;
    }
    unsigned bits = 0;
    while ((1u << bits) < na * nb) bits++;
    if (bits + lp > 8) return -1;
    for (unsigned c = 0; c < 256; c++) {
        switch (mode) {
        case LC_MODE_PLAIN: t->a[c] = (uint16_t)(c >> (8 - lc)); break;
        case LC_MODE_UTF8: t->a[c] = (uint16_t)(lc_cls_a(c) * nb); break;
        case LC_MODE_HI2: t->a[c] = (uint16_t)((c >> 2) * nb); break;
        default: t->a[c] = (uint16_t)((c >> 3) * nb); break;
        }
    }
    t->lmask = (1u << lp) - 1;
    t->lshift = bits;
    t->mode = mode;
    return 0;
}

static inline unsigned litctx_get(const litctx *t, size_t pos, unsigned p1, unsigned p2) {
    return (((unsigned)pos & t->lmask) << t->lshift) + t->a[p1] + ((p2 >> t->bsh) & t->bmask);
}
#endif
