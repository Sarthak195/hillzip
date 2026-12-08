/* th.h: turbo format constants, shared helpers (value codes, repeat offsets, bit reader, FSE/Huffman interfaces).
 *
 * Stream: "HT", version byte, u64 LE original size, u32 CRC32C of the original data, then blocks until the output is full.
 * Block: header byte; TH_BLOCK_RAW (8) = stored run (varint byte count, then the bytes). Otherwise bits 0-1 literals mode
 *   (0 raw, 1 one Huffman table with 4 interleaved streams, 2 one repeated byte, 3 Huffman with the previous block's table),
 *   bit 2 sequences mode (0 raw varints, 1 FSE). Then varint nlits, literals payload, varint nseq, sequences payload (absent when
 *   nseq == 0). Literals left after the last sequence are the block's tail. Repeat offsets persist across blocks. */
#ifndef TH_H
#define TH_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if !defined(__BYTE_ORDER__) || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "little-endian target required"
#endif
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

#ifdef T_PROF
extern double tp[16], tp_t;
double tnow(void);
#define TPS() (tp_t = tnow())
#define TPE(k) do { double t_ = tnow(); tp[k] += t_ - tp_t; tp_t = t_; } while (0)
#else
#define TPS() ((void)0)
#define TPE(k) ((void)0)
#endif

#define TH_MAGIC0 'H'
#define TH_MAGIC1 'T'
#define TH_VERSION 1
#define TH_HEADER_SIZE 15

#ifndef TH_BLOCK_LOG
#define TH_BLOCK_LOG 17
#endif
#define TH_BLOCK (1u << TH_BLOCK_LOG) /* input bytes per block; also bounds every literal/match length */
#define TH_MINMATCH 3                 /* shortest match the format can express */
#define TH_NREP 3
#define TH_WINDOW_LOG 26              /* max offset < 2^26 (64 MiB window) */
#define TH_SLACK 64                   /* bytes readable past the input and writable past the output */

#define TH_LIT_MAXLEN 11
#define TH_LIT_ALPHA 256
#define TH_LL_ALPHA 30                /* value codes for literal length (<= 2^17) */
#define TH_ML_ALPHA 30                /* ... match length - 3 */

#define TH_BLOCK_RAW 8

enum { LM_RAW = 0, LM_HUFF = 1, LM_RLE = 2, LM_REUSE = 3 };

/* Value code: v < 16 is its own code; larger v has code 12 + floor(log2 v) and floor(log2 v) raw extra bits. */
static inline uint32_t vcode(uint32_t v) { return v < 16 ? v : 12u + (31u - (uint32_t)__builtin_clz(v)); }
static inline uint32_t vcode_xbits(uint32_t code) { return code < 16 ? 0 : code - 12; }
static inline uint32_t vcode_base(uint32_t code) { return code < 16 ? code : 1u << (code - 12); }

/* Offset value: 0..2 select a repeat offset, otherwise distance + 2. Returns the distance and updates rep. */
static inline uint32_t rep_apply(uint32_t rep[TH_NREP], uint32_t ofv) {
    uint32_t d;
    if (ofv >= TH_NREP) { d = ofv - 2; rep[2] = rep[1]; rep[1] = rep[0]; rep[0] = d; }
    else {
        d = rep[ofv];
        if (ofv >= 2) rep[2] = rep[1];
        if (ofv >= 1) { rep[1] = rep[0]; rep[0] = d; }
    }
    return d;
}

/* Offset value code: v < 16 is its own code; larger v keeps OF_MB mantissa bits in the symbol. */
#define OF_MB 1
#define OF_ALPHA (16 + (23 << OF_MB))
static inline uint32_t of_code(uint32_t v) {
    if (v < 16) return v;
    uint32_t e = 31u - (uint32_t)__builtin_clz(v);
    return 16u + ((e - 4u) << OF_MB) + ((v >> (e - OF_MB)) & ((1u << OF_MB) - 1u));
}
static inline uint32_t of_xbits(uint32_t c) { return c < 16 ? 0 : ((c - 16u) >> OF_MB) + 4u - OF_MB; }
static inline uint32_t of_base(uint32_t c) {
    if (c < 16) return c;
    uint32_t e = ((c - 16u) >> OF_MB) + 4u, m = (c - 16u) & ((1u << OF_MB) - 1u);
    return (1u << e) + (m << (e - OF_MB));
}

/* ---- FSE ---- */
#define FSE_MINLOG 5
#ifndef FSE_MAXLOG
#define FSE_MAXLOG 8
#endif
#define FSE_MAXSTATE ((1u << FSE_MAXLOG) - 1)
#define FSE_MAXALPHA OF_ALPHA
#define NS 3 /* streams: ll, ml, of */
static inline int fse_alpha(int k) { return k == 0 ? TH_LL_ALPHA : k == 1 ? TH_ML_ALPHA : OF_ALPHA; }
/* Decode entry: the symbol's value base and extra bit count are folded in, so a lookup yields the field directly. */
typedef struct { uint32_t vbase; uint8_t xbits, nb; uint16_t nstate; } fd_t;
typedef struct { int32_t dnb, dfs; } fsy_t; /* per symbol, side by side: one load pair per lookup */
typedef struct { uint16_t st[1 << FSE_MAXLOG]; fsy_t sy[FSE_MAXALPHA]; } fct_t;
void fse_build_dt(const uint16_t *norm, int alpha, int tlog, int k, fd_t *dt);
void fse_build_ct(const uint16_t *norm, int alpha, int tlog, fct_t *ct);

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

/* ---- util.c: growable buffer, Huffman code construction and table headers ---- */
typedef struct { uint8_t *p; size_t n, cap; } buf_t;
int buf_put(buf_t *b, const void *src, size_t n);
int buf_byte(buf_t *b, unsigned v);
int buf_varint(buf_t *b, uint32_t v);
int buf_reserve(buf_t *b, size_t extra); /* room for extra more bytes */

/* Code lengths for freq[0..nsym); returns number of used symbols. One used symbol gets length 1. */
int huff_build(const uint32_t *freq, int nsym, int maxlen, uint8_t *lens);
int huff_write_lens(buf_t *b, const uint8_t *lens, int nsym);
/* Parse a header at *pp; fills lens (single-symbol tables set *single = symbol, else -1). */
int huff_read_lens(const uint8_t **pp, const uint8_t *end, uint8_t *lens, int nsym, int maxlen, int *single, int *tlog);
/* Encoder codes (bit-reversed canonical). */
void huff_codes(const uint8_t *lens, int nsym, uint16_t *codes);

/* ---- lits.c ---- */
typedef struct { uint16_t e[1 << TH_LIT_MAXLEN]; int valid, tlog; } htab_t; /* decode table: entry = symbol | length << 8 */
/* Decodes a literals payload of the given mode. The result is in dst, or inside the input for raw mode. */
int lits_decode(const uint8_t **pp, const uint8_t *end, unsigned mode, uint32_t n, uint8_t *dst, const uint8_t **litp, htab_t *ht);

/* ---- seq.c ---- */
typedef struct { uint32_t ll, ml, ofv; uint8_t cl, cm, co, pad; } th_seq; /* ml is length - TH_MINMATCH; cl, cm, co: their value codes */
/* decoder: reads the FSE tables of a block (header at *pp, advances it) */
typedef struct { int valid[NS], tlog[NS]; fd_t dt[NS][1 << FSE_MAXLOG]; } dtab_t;
int seqs_read_tables(const uint8_t **pp, const uint8_t *end, dtab_t *tabs, int slog[NS]);
/* encoder */
typedef struct enc_state enc_state_t;
/* freq: the code counts of s (the parser makes them) */
int seqs_encode(buf_t *out, const th_seq *s, uint32_t n, const uint32_t freq[NS][FSE_MAXALPHA], unsigned *mode);
void seqs_reset(void);
int lits_encode(buf_t *out, const uint8_t *lit, uint32_t n, unsigned *mode);
void lits_reset(void);
size_t lits_state_size(void);
void lits_state_get(void *d);
void lits_state_set(const void *s);
size_t seqs_state_size(void);
void seqs_state_get(void *d);
void seqs_state_set(const void *s);

/* Writes the compressed blocks through put (returns 0 on success). */
int th_compress(const uint8_t *in, size_t n, int (*put)(const void *, size_t));
/* in must have TH_SLACK readable bytes after in_n, out TH_SLACK writable bytes after out_n. */
int th_decompress(const uint8_t *in, size_t in_n, uint8_t *out, size_t out_n);

#endif
