/* seqenc.c: sequences section writer: three Huffman-coded value-code streams (literal length, match length, offset value) in one bitstream, or raw varints. */
#include <stdlib.h>
#include "hf.h"

typedef struct { uint64_t bits; int nb; buf_t *b; } bw_t;
static inline int bw_put(bw_t *w, uint32_t v, int n) {
    w->bits |= (uint64_t)v << w->nb; w->nb += n;
    if (w->nb >= 32) {
        uint32_t x = (uint32_t)w->bits;
        if (buf_put(w->b, &x, 4)) return -1;
        w->bits >>= 32; w->nb -= 32;
    }
    return 0;
}

int seqs_encode(buf_t *out, const hf_seq *s, uint32_t n, unsigned *mode) {
    static const int alpha[3] = { HF_LL_ALPHA, HF_ML_ALPHA, HF_OF_ALPHA };
    uint32_t freq[3][HF_OF_ALPHA] = { { 0 } };
    uint8_t lens[3][HF_OF_ALPHA];
    uint16_t codes[3][HF_OF_ALPHA];
    int single[3];
    for (uint32_t i = 0; i < n; i++) { freq[0][vcode(s[i].ll)]++; freq[1][vcode(s[i].ml)]++; freq[2][vcode(s[i].ofv)]++; }
    buf_t hdr = { 0, 0, 0 }, str = { 0, 0, 0 };
    int rc = 0;
    for (int k = 0; k < 3 && !rc; k++) {
        single[k] = huff_build(freq[k], alpha[k], HF_SEQ_MAXLEN, lens[k]) == 1;
        huff_codes(lens[k], alpha[k], codes[k]);
        rc = huff_write_lens(&hdr, lens[k], alpha[k]);
    }
    bw_t w = { 0, 0, &str };
    for (uint32_t i = 0; i < n && !rc; i++) {
        const uint32_t f[3] = { s[i].ll, s[i].ml, s[i].ofv };
        for (int k = 0; k < 3 && !rc; k++) {
            uint32_t c = vcode(f[k]), xb = vcode_xbits(c);
            if (!single[k]) rc = bw_put(&w, codes[k][c], lens[k][c]);
            if (!rc && xb) rc = bw_put(&w, f[k] - vcode_base(c), (int)xb);
        }
        /* a refill guarantees 56 bits: the decoder reads ll+ml then of, see dec.c */
    }
    while (!rc && w.nb > 0) { rc = buf_byte(&str, (unsigned)(w.bits & 255)); w.bits >>= 8; w.nb -= 8; }
    if (rc) { free(hdr.p); free(str.p); return -1; }
    size_t hsize = hdr.n + 5 + str.n;
    buf_t raw = { 0, 0, 0 };
    if (n <= 512) {
        for (uint32_t i = 0; i < n && !rc; i++) {
            rc = buf_varint(&raw, s[i].ll); if (!rc) rc = buf_varint(&raw, s[i].ml); if (!rc) rc = buf_varint(&raw, s[i].ofv);
        }
    }
    if (!rc && raw.n && raw.n <= hsize) { *mode = SM_RAW; rc = buf_put(out, raw.p, raw.n); }
    else if (!rc) {
        *mode = SM_HUFF;
        rc = buf_put(out, hdr.p, hdr.n);
        if (!rc) rc = buf_varint(out, (uint32_t)str.n);
        if (!rc) rc = buf_put(out, str.p, str.n);
    }
    free(hdr.p); free(str.p); free(raw.p);
    return rc ? -1 : 0;
}
