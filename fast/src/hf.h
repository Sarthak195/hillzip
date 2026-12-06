/* hf.h: hf format constants, shared helpers (value codes, repeat offsets, bit reader) and module entry points. */
#ifndef HF_H
#define HF_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "little-endian target required"
#endif
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

/* Literals modes: 0 raw, 1 one Huffman table (4 interleaved streams), 2 one repeated byte, 3 context tables
 * (2..8 Huffman tables picked by the previous output byte, one bitstream, decoded inside the sequence loop).
 * Header bit 3 with mode 3: reuse the tables of the previous mode 3 block (only the stream is stored).
 * Stream: "HF", version byte, u64 LE original size, u32 CRC32C, varint side length + filter side description
 *         (filter.c), then blocks until the output is full.
 * Block: header byte (bits 0-1 literals mode, bit 2 sequences mode), varint nlits, literals payload,
 *        varint nseq, sequences payload (absent when nseq == 0). Literals left after the last
 *        sequence are the block's tail. Repeat offsets persist across blocks. */
#define HF_MAGIC0 'H'
#define HF_MAGIC1 'F'
#define HF_VERSION 3 /* 3: 2D 16-bit filter rows start from the pixel above, FSE table logs <= 8 */
#define HF_HEADER_SIZE 15

#define HF_BLOCK_LOG 17
#define HF_BLOCK (1u << HF_BLOCK_LOG) /* input bytes per block; also bounds every literal/match length */
#define HF_MINMATCH 3                 /* shortest match the format can express */
#define HF_NREP 3
#define HF_WINDOW_LOG 26              /* max offset < 2^26 (64 MiB window) */
#define HF_SLACK 64                   /* bytes readable past the input and writable past the output */

#define HF_LIT_MAXLEN 11
#define HF_SEQ_MAXLEN 11
#define HF_LIT_ALPHA 256
#define HF_LL_ALPHA 30                /* value codes for literal length (<= 2^17) */
#define HF_ML_ALPHA 30                /* ... match length - 3 */
#define HF_OF_ALPHA 39                /* ... offset value (<= 2^26 + 2) */

#define HF_BLOCK_RAW 8 /* block header byte of a stored run: varint byte count, then that many raw bytes (no model state changes) */

enum { LM_RAW = 0, LM_HUFF = 1, LM_RLE = 2, LM_CTX = 3 };
enum { SM_RAW = 0, SM_HUFF = 1 };

typedef struct {
    int chain_depth; /* max hash-chain candidates examined per position */
    int nice_len;    /* stop searching once a match this long is found */
    int hash_bits;   /* log2 of hash head table size */
    int window_log;  /* log2 of max match distance window (<= HF_WINDOW_LOG) */
    int lazy;        /* lazy lookahead steps per match */
} hf_params;

hf_params hf_params_default(void);

/* Value code: v < 16 is its own code; larger v has code 12 + floor(log2 v) and floor(log2 v) raw extra bits. */
static inline uint32_t vcode(uint32_t v) { return v < 16 ? v : 12u + (31u - (uint32_t)__builtin_clz(v)); }
static inline uint32_t vcode_xbits(uint32_t code) { return code < 16 ? 0 : code - 12; }
static inline uint32_t vcode_base(uint32_t code) { return code < 16 ? code : 1u << (code - 12); }

/* Offset value: 0..2 select a repeat offset, otherwise distance + 2. Returns the distance and updates rep. */
static inline uint32_t rep_apply(uint32_t rep[HF_NREP], uint32_t ofv) {
    uint32_t d;
    if (ofv >= HF_NREP) { d = ofv - 2; rep[2] = rep[1]; rep[1] = rep[0]; rep[0] = d; }
    else {
        d = rep[ofv];
        if (ofv >= 2) rep[2] = rep[1];
        if (ofv >= 1) { rep[1] = rep[0]; rep[0] = d; }
    }
    return d;
}

/* LSB-first bit reader. Fast refill needs 8 readable bytes; past the end it feeds zero bits and
 * counts them in fake, so overrun is detected afterwards with br_overrun(). */
typedef struct {
    uint64_t bits;
    int nb;
    const uint8_t *p, *start, *end;
    uint64_t fake;
} br_t;

static inline void br_init(br_t *b, const uint8_t *p, size_t n) {
    b->bits = 0; b->nb = 0; b->p = b->start = p; b->end = p + n; b->fake = 0;
}
static inline void br_slow(br_t *b) {
    while (b->nb <= 56) {
        if (b->p < b->end) b->bits |= (uint64_t)*b->p++ << b->nb; else b->fake += 8;
        b->nb += 8;
    }
}
/* Afterwards at least 56 bits are valid. */
static inline void br_refill(br_t *b) {
    if (LIKELY(b->p + 8 <= b->end)) {
        uint64_t v;
        memcpy(&v, b->p, 8);
        b->bits |= v << b->nb;
        b->p += (63 - b->nb) >> 3;
        b->nb |= 56;
    } else br_slow(b);
}
/* Nonzero when more bits were consumed than the stream holds. */
static inline int br_overrun(const br_t *b) {
    return (int64_t)((uint64_t)(b->p - b->start) * 8 + b->fake) - b->nb > (int64_t)(b->end - b->start) * 8;
}

/* varints: LEB128, at most 5 bytes (values < 2^32). Return -1 on overrun / overlong. */
static inline int get_varint(const uint8_t **pp, const uint8_t *end, uint32_t *out) {
    const uint8_t *p = *pp;
    uint64_t v = 0;
    for (int i = 0; i < 5; i++) {
        if (p >= end) return -1;
        uint8_t c = *p++;
        v |= (uint64_t)(c & 127) << (7 * i);
        if (!(c & 128)) {
            if (v > 0xFFFFFFFFull) return -1;
            *pp = p; *out = (uint32_t)v;
            return 0;
        }
    }
    return -1;
}

/* ---- huff.c: canonical length-limited Huffman, nibble table headers, 4-stream literals ---- */
typedef struct { uint8_t *p; size_t n, cap; } buf_t;
int buf_put(buf_t *b, const void *src, size_t n);
int buf_byte(buf_t *b, unsigned v);
int buf_varint(buf_t *b, uint32_t v);

typedef struct { uint8_t sym, len; uint16_t next; } hl_t;       /* literal decode entry; next = offset of the table for the following literal */
typedef struct { uint32_t base; uint8_t clen, xbits; uint16_t pad; } hs_t; /* sequence-field decode entry */

/* Code lengths for freq[0..nsym); returns number of used symbols. One used symbol gets length 1. */
int huff_build(const uint32_t *freq, int nsym, int maxlen, uint8_t *lens);
/* Table header: nibble-coded lengths. Returns -1 on failure. */
int huff_write_lens(buf_t *b, const uint8_t *lens, int nsym);
/* Parse a header at *pp; fills lens (single-symbol tables set *single = symbol, else -1). */
int huff_read_lens(const uint8_t **pp, const uint8_t *end, uint8_t *lens, int nsym, int maxlen, int *single, int *tlog);
/* Decode tables. tlog = max code length (0 for a single-symbol table). */
void huff_fill_seq(const uint8_t *lens, int nsym, int tlog, int single, hs_t *tab);
/* Encoder codes (bit-reversed canonical). */
void huff_codes(const uint8_t *lens, int nsym, uint16_t *codes);

/* Literals section payload (the caller writes the mode and nlits). lits_decode handles the modes whose
 * literals are decoded up front (raw, rle, one table) and returns a pointer to the n literals: inside the
 * input for raw mode, else in dst. */
int lits_decode(const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t n, uint8_t *dst, const uint8_t **litp);

/* LM_CTX: K tables chosen by the previous output byte; literals are decoded while the sequences run. */
#define LC_NCTX 320 /* contexts: 64 classes of the previous byte, then 64 or 256 for the first literal of a run */
#define LC_MAXK 8
typedef struct {
    br_t b;
    int valid;             /* tables below are loaded (a later block may reuse them) */
    uint32_t mask;
    uint16_t first[16][256]; /* [top 4 bits of the byte before the previous][previous output byte] -> offset of the table for a run's first literal */
    hl_t tab[LC_MAXK << HF_LIT_MAXLEN];
} lctx_t;
int lits_ctx_init(lctx_t *lc, const uint8_t **pp, const uint8_t *end, uint32_t n, int reuse);
/* Encoder side plan: context function, table count (K == 0: none yet), cluster of each context, code lengths. */
typedef struct {
    int mode, K;
    uint8_t cmap[LC_NCTX];
    uint8_t lens[LC_MAXK][HF_LIT_ALPHA];
    uint64_t cost;
} lc_plan_t;
/* Decode ll literals to op (prev = op[-1] unless op == obase). The caller bounds ll by the literal count. */
static inline __attribute__((always_inline)) void lc_run(lctx_t *lc, br_t *bp, uint8_t *op, const uint8_t *obase, uint32_t ll) {
    const hl_t *tab = lc->tab;
    const uint32_t mask = lc->mask;
    br_t b = *bp;
    size_t pos = (size_t)(op - obase);
    uint32_t c = lc->first[pos >= 2 ? op[-2] >> 4 : 0][pos >= 1 ? op[-1] : 0];
#define LCSYM() do { hl_t e = tab[c + (b.bits & mask)]; *op++ = e.sym; b.bits >>= e.len; b.nb -= e.len; c = e.next; } while (0)
    br_refill(&b);
    while (UNLIKELY(ll > 5)) { LCSYM(); LCSYM(); LCSYM(); LCSYM(); LCSYM(); ll -= 5; br_refill(&b); }
    switch (ll) {
    case 5: LCSYM(); /* fallthrough */
    case 4: LCSYM(); /* fallthrough */
    case 3: LCSYM(); /* fallthrough */
    case 2: LCSYM(); /* fallthrough */
    case 1: LCSYM(); /* fallthrough */
    default: break;
    }
#undef LCSYM
    *bp = b;
}

/* ---- seqenc.c: sequences section payload (caller writes nseq and the mode) ---- */
typedef struct { uint32_t ll, ml, ofv; } hf_seq; /* ml is length - HF_MINMATCH */
int seqs_encode(buf_t *out, const hf_seq *s, uint32_t n, unsigned *mode);
size_t seqs_state_size(void); /* the table state carried between blocks: save and restore it around trial encodes */
void seqs_state_get(void *dst);
void seqs_state_set(const void *src);
void seqs_reset(void); /* forget the previous block's tables; call at the start of a stream */
/* blk = the block's input bytes, bpos = its offset in the whole input (the byte before it is the first context). */
int lits_encode(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode, const uint8_t *blk, size_t bpos, const hf_seq *seqs, uint32_t nseq, lc_plan_t *last,
                const lc_plan_t *hint, int level, lc_plan_t *used);
/* level 1: full plan search; level 0: refit the code lengths of hint's clustering. *used = the plan coded (mode < 0: one table). */
void lits_ctx_table(const lc_plan_t *pl, uint8_t *tab); /* [first << 12 | (byte before previous) >> 4 << 8 | previous byte] -> table index */

/* ---- parse.c / dec.c ---- */
int hf_compress(const uint8_t *in, size_t n, const hf_params *p, uint8_t **out, size_t *out_n);
/* in must have HF_SLACK readable bytes after in_n, out HF_SLACK writable bytes after out_n. */
int hf_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n);

#endif
